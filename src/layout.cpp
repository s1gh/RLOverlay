#include "layout.h"
#include "jsonfile.h"
#include "platform.h"
#include <QButtonGroup>
#include <QCloseEvent>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSvgRenderer>
#include <QVBoxLayout>

Placement Placement::fromRect(QRect r, QSize screen, QSize base, bool hidden) {
  // Normalize within the available travel. Opposite edges stay pinned.
  auto fraction = [](int n, int travel) {
    return travel > 0 ? qBound(0., double(n) / travel, 1.) : 0.;
  };
  return {fraction(r.x(), screen.width() - r.width()),
          fraction(r.y(), screen.height() - r.height()),
          double(r.width()) / base.width(), double(r.height()) / base.height(),
          hidden};
}

void Placement::multiplyScale(double factor) {
  factor = qBound(.5 / std::min(scale, scaleY), factor,
                  3. / std::max(scale, scaleY));
  scale *= factor;
  scaleY *= factor;
}

QRect Placement::rect(QSize screen, QSize base) const {
  QSize size(qMax(1, qRound(base.width() * qBound(.5, scale, 3.))),
             qMax(1, qRound(base.height() * qBound(.5, scaleY, 3.))));
  if (size.width() > screen.width() || size.height() > screen.height())
    size = size.scaled(screen, Qt::KeepAspectRatio).expandedTo({1, 1});
  return {{qRound(qBound(0., x, 1.) * (screen.width() - size.width())),
           qRound(qBound(0., y, 1.) * (screen.height() - size.height()))},
          size};
}

LayoutStore::LayoutStore(QString file, QString monitor, QString name)
    : path(file), group(monitor + "/" + name) {
  QFile f(path);
  if (!f.exists())
    return;
  if (!f.open(QIODevice::ReadOnly)) {
    valid = false;
    return;
  }
  auto doc = QJsonDocument::fromJson(f.readAll());
  data = doc.object();
  valid = doc.isObject() && data["version"].toInt() == 1;
}
Placement LayoutStore::get(QString id, QRect original, QSize screen) const {
  auto widgets = data.value(group).toObject();
  if (!widgets.contains(id))
    renameBundledWidgets(widgets);
  auto saved = widgets.value(id).toObject();
  auto p = Placement::fromRect(original, screen, original.size());
  if (saved.isEmpty())
    return p;
  double scale = qBound(.5, saved["scale"].toDouble(1), 3.);
  return {saved["x"].toDouble(p.x), saved["y"].toDouble(p.y), scale,
          qBound(.5, saved["scaleY"].toDouble(scale), 3.),
          saved["hidden"].toBool()};
}
QString LayoutStore::profile() const {
  auto p = data["profile"].toString();
  return p == "competitive" || p == "quality" ? p : "balanced";
}
bool LayoutStore::resetAll() {
  if (!valid || !saveJson(path, {{"version", 1}}))
    return false;
  data = {};
  return true;
}
bool LayoutStore::save(const QList<Item> &items, QString profile) {
  if (!valid)
    return false;
  auto copy = data;
  auto widgets = copy[group].toObject();
  for (const auto &item : items) {
    auto p = item.place;
    widgets[item.id] = QJsonObject{{"x", p.x},
                                   {"y", p.y},
                                   {"scale", p.scale},
                                   {"scaleY", p.scaleY},
                                   {"hidden", p.hidden}};
  }
  copy[group] = widgets;
  copy["version"] = 1;
  copy["profile"] = profile;
  if (!saveJson(path, copy))
    return false;
  data = copy;
  return true;
}
static QList<QPoint> corners(QRect r) {
  return {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()};
}
QRect Editor::box(int i) const {
  return items[i].place.rect(size(), items[i].original.size());
}

static QIcon toolIcon(const QByteArray &path) {
  QSvgRenderer svg(
      "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
      "<path fill='none' stroke='#96efda' stroke-width='2' "
      "stroke-linecap='round' stroke-linejoin='round' d='" +
      path + "'/></svg>");
  QPixmap image(40, 40);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  svg.render(&painter);
  painter.end();
  image.setDevicePixelRatio(2);
  return QIcon(image);
}

Editor::Editor(QSize screen, QList<Item> widgets, QString mode)
    : items(std::move(widgets)), profile(mode) {
  setFixedSize(screen);
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  positionWindow(*this, {0, 0}, true);
  bar = new QWidget(this);
  bar->setObjectName("tools");
  bar->setAttribute(Qt::WA_StyledBackground);
  bar->setStyleSheet(R"(
    #tools { background:#101928; border:1px solid #41526b; border-radius:12px; }
    QPushButton { color:#dfe8fa; font-size:14px; font-weight:600; border:0; padding:9px 12px; border-radius:6px; }
    QPushButton:hover {background:#26344a;}
    QPushButton:checked {background:#21413f;color:#86f5da;}
    #save {background:#7ceacf;color:#0c2124;}
    #save:hover {background:#acffec;}
  )");
  auto *row = new QHBoxLayout(bar);
  row->setContentsMargins(8, 8, 8, 8);
  row->setSpacing(3);
  auto button = [&](QString text, auto fn) {
    auto *b = new QPushButton(text, bar);
    b->setFocusPolicy(Qt::NoFocus);
    b->setCursor(Qt::PointingHandCursor);
    row->addWidget(b);
    connect(b, &QPushButton::clicked, this, fn);
    return b;
  };
  auto *group = new QButtonGroup(bar);
  for (QString title : {"Competitive", "Balanced", "Quality"}) {
    auto *b = button(title, [this, title] {
      profile = title.toLower();
      update();
    });
    group->addButton(b);
    b->setCheckable(true);
    b->setChecked(profile == title.toLower());
  }
  row->addSpacing(12);
  button("Undo", [this] { revert(); });
  button("Reset all", [this] { reset(); });
  button("Cancel", [this] { finish(false); });
  button("Done  ↵", [this] { finish(true); })->setObjectName("save");
  if (bar->sizeHint().width() > screen.width() - 16) {
    row->setSpacing(1);
    for (auto *b : bar->findChildren<QPushButton *>())
      b->setStyleSheet("padding:8px 4px; font-size:11px;");
  }
  bar->adjustSize();
  bar->move((width() - bar->width()) / 2, 20);

  controls = new QWidget(this);
  controls->setObjectName("widgetTools");
  controls->setAttribute(Qt::WA_StyledBackground);
  controls->setFixedSize(qMin(350, width()), 58);
  controls->setStyleSheet(R"(
    #widgetTools { background:#101928; border:1px solid #40566c; border-radius:10px; }
    QLabel { color:#edf4ff; font-size:14px; font-weight:600; }
    #dimensions { color:#afc3db; font-size:12px; font-weight:400; }
    QPushButton { background:transparent; border:0; border-radius:6px; }
    QPushButton:hover { background:#244044; }
    QPushButton:pressed { background:#345859; }
  )");
  auto *tools = new QHBoxLayout(controls);
  tools->setContentsMargins(14, 6, 8, 6);
  tools->setSpacing(3);
  auto *info = new QVBoxLayout;
  info->setSpacing(0);
  title = new QLabel;
  dimensions = new QLabel;
  dimensions->setObjectName("dimensions");
  for (auto *label : {title, dimensions}) {
    label->setTextFormat(Qt::PlainText);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    info->addWidget(label);
  }
  tools->addLayout(info, 1);
  auto action = [&](QString name, QString tip, QIcon icon, auto fn) {
    auto *b = new QPushButton;
    b->setObjectName(name);
    b->setFixedSize(36, 36);
    b->setIconSize({20, 20});
    b->setIcon(icon);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    connect(b, &QPushButton::clicked, this, fn);
    tools->addWidget(b);
    return b;
  };
  action("resetSize", "Reset size (R)",
         toolIcon("M3 4v6h6 M3.5 10a9 9 0 1 1 2 8"),
         [this] { resetSelected(false); });
  action("resetPosition", "Reset size and position (Shift+R)",
         toolIcon("M3 10l9-8 9 8v11h-6v-7H9v7H3Z"),
         [this] { resetSelected(true); });
  visibility = action("visibility", "", {}, [this] { toggleVisibility(); });
  tools->activate();
  positionControls();
}
void Editor::positionControls() {
  const auto &item = items[selected];
  const auto r = box(selected);
  const auto name = item.title.isEmpty() ? item.id : item.title;
  title->setText(
      title->fontMetrics().elidedText(name, Qt::ElideRight, title->width()));
  title->setToolTip(name);
  const int sx = qRound(item.place.scale * 100),
            sy = qRound(item.place.scaleY * 100);
  const QString scale =
      sx == sy ? QString("%1%").arg(sx) : QString("%1% × %2%").arg(sx).arg(sy);
  dimensions->setText(
      QString("%1 × %2 px    %3").arg(r.width()).arg(r.height()).arg(scale));
  dimensions->setToolTip(QString("X %1   Y %2").arg(r.x()).arg(r.y()));
  static const QIcon eye = toolIcon(
      "M2 12Q12 -3 22 12Q12 27 2 12Z M15 12a3 3 0 1 1 -6 0a3 3 0 1 1 6 0");
  static const QIcon hidden =
      toolIcon("M3 3l18 18 M9 5q8-2 13 7l-3 4 M5 8l-3 4q5 9 14 7");
  visibility->setIcon(item.place.hidden ? hidden : eye);
  visibility->setToolTip(item.place.hidden ? "Show widget (H)"
                                           : "Hide widget (H)");
  visibility->setAccessibleName(visibility->toolTip());

  // Prefer above or below, then try the sides for tightly stacked widgets.
  const int w = controls->width(), h = controls->height();
  const int x = qBound(0, r.left(), width() - w);
  const int y = qBound(0, r.top(), qMax(0, height() - h));
  const QList<QPoint> choices{{x, r.top() - h - 18},
                              {x, r.bottom() + 19},
                              {r.right() + 19, y},
                              {r.left() - w - 18, y}};
  QPoint best((width() - w) / 2,
              bar->y() == 20 ? bar->geometry().bottom() + 8 : 20);
  int fewest = items.size() + 2;
  for (auto point : choices) {
    QRect area(point, controls->size());
    if (!rect().contains(area) || area.intersects(bar->geometry()))
      continue;
    int overlaps = area.intersects(
        QRect(0, bar->y() == 20 ? height() - 54 : 20, width(), 32));
    for (int i = 0; i < items.size(); ++i)
      overlaps += area.intersects(box(i));
    if (!overlaps) {
      best = point;
      break;
    }
    if (overlaps < fewest) {
      best = point;
      fewest = overlaps;
    }
  }
  controls->move(best);
}

void Editor::resetSelected(bool position) {
  auto &item = items[selected];
  auto bounds = item.original;
  if (!position)
    bounds.moveTopLeft(box(selected).topLeft());
  auto next = Placement::fromRect(bounds, size(), item.original.size(),
                                  item.place.hidden);
  if (next == item.place)
    return;
  remember();
  item.place = next;
  refreshSizes();
}

void Editor::toggleVisibility() {
  remember();
  auto &place = items[selected].place;
  place.hidden = !place.hidden;
  positionControls();
  update();
}

void Editor::setProfile(QString name) {
  profile = name;
  for (auto *button : bar->findChild<QButtonGroup *>()->buttons())
    button->setChecked(button->text().toLower() == name);
}
void Editor::refreshWidget(const QString &id, const QPixmap &image) {
  for (int i = 0; i < items.size(); ++i) {
    if (items[i].id != id)
      continue;
    items[i].image = image;
    update(box(i));
    break;
  }
}
void Editor::moveBar() {
  bar->move(bar->x(), bar->y() == 20 ? height() - bar->height() - 20 : 20);
  positionControls();
  update();
}
void Editor::suspend() {
  dragging = false;
  guideX = guideY = -1;
  hide();
}
void Editor::finish(bool commit) {
  if (commit && save && !save(items, profile)) {
    warning = "Could not write layout. Check file permissions or cancel.";
    update();
    return;
  }
  hide();
  if (done)
    done();
}
void Editor::closeEvent(QCloseEvent *event) {
  event->accept();
  finish(false);
}
// Stretch the cached preview during a drag, then reflow text at the new size.
void Editor::refreshSizes() {
  for (int i = 0; i < items.size(); ++i) {
    auto &item = items[i];
    if (item.render &&
        item.image.deviceIndependentSize().toSize() != box(i).size())
      item.image = item.render(box(i));
  }
  positionControls();
  update();
}
void Editor::remember() {
  QList<Placement> state;
  for (const auto &item : items)
    state.append(item.place);
  if (undo.isEmpty() || undo.last() != state)
    undo.append(state);
  if (undo.size() > 80)
    undo.removeFirst();
}
void Editor::revert() {
  if (undo.isEmpty())
    return;
  auto state = undo.takeLast();
  for (int i = 0; i < items.size(); ++i)
    items[i].place = state[i];
  refreshSizes();
}
void Editor::reset() {
  remember();
  for (auto &item : items)
    item.place =
        Placement::fromRect(item.original, size(), item.original.size());
  refreshSizes();
}
void Editor::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
  p.fillRect(rect(), QColor(5, 11, 23, 132));
  QColor mint("#7ceacf");
  p.setPen(QColor(180, 211, 243, 55));
  for (int x = width() / 2 % 32; x < width(); x += 32)
    for (int y = height() / 2 % 32; y < height(); y += 32)
      p.drawPoint(x, y);
  p.setPen(QPen(mint, 1, Qt::DashLine));
  if (guideX >= 0)
    p.drawLine(guideX, 0, guideX, height());
  if (guideY >= 0)
    p.drawLine(0, guideY, width(), guideY);
  for (int i = 0; i < items.size(); ++i) {
    auto r = box(i);
    p.setOpacity(items[i].place.hidden ? .36 : 1.);
    p.drawPixmap(r, items[i].image);
    p.setOpacity(1);
    p.setPen(QPen(i == selected ? mint : QColor("#93a6c0"), 1, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r.adjusted(-2, -2, 1, 1), 6, 6);
  }
  auto r = box(selected);
  p.setPen(QPen(mint, 2));
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(r.adjusted(-2, -2, 1, 1), 6, 6);
  for (auto pt : corners(r))
    p.fillRect(QRect(pt - QPoint(4, 4), QSize(9, 9)), mint);
  auto caption = [&](QString text, int y, QColor color) {
    auto type = font();
    type.setPixelSize(14);
    type.setWeight(QFont::Medium);
    p.setFont(type);
    int w = qMin(width() - 12, p.fontMetrics().horizontalAdvance(text) + 32);
    QRect area((width() - w) / 2, y, w, 32);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#101928"));
    p.drawRoundedRect(area, 7, 7);
    p.setPen(color);
    p.drawText(area, Qt::AlignCenter,
               p.fontMetrics().elidedText(text, Qt::ElideRight, w - 16));
  };
  bool top = bar->y() == 20;
  if (!warning.isEmpty()) {
    caption(warning, top ? height() - 54 : 20, QColor("#ff927a"));
    return;
  }
  caption(width() < 900 ? "Drag to move    Drag a corner to resize    Shift to "
                          "stretch    Esc to save"
                        : "Drag to move    Drag a corner to resize    Shift to "
                          "stretch    Tab to select    H to toggle visibility  "
                          "  T to move tools    Esc to save",
          top ? height() - 54 : 20, Qt::white);
}
int Editor::handle(QPoint p) const {
  auto pts = corners(box(selected));
  for (int i = 0; i < 4; ++i)
    if ((pts[i] - p).manhattanLength() <= 16)
      return i;
  return -1;
}
void Editor::mousePressEvent(QMouseEvent *e) {
  if (e->button() != Qt::LeftButton)
    return;
  origin = e->position().toPoint();
  corner = handle(origin);
  if (corner < 0) {
    int i = items.size() - 1;
    while (i >= 0 && !box(i).contains(origin))
      --i;
    if (i < 0)
      return;
    selected = i;
  }
  start = box(selected);
  dragging = true;
  positionControls();
  update();
}
void Editor::adjust(QRect r, bool snap) {
  auto &item = items[selected];
  guideX = guideY = -1;
  if (snap) {
    auto align = [&](bool horizontal, int &guide) {
      auto points = [&](QRect a) {
        return horizontal ? QList<int>{a.left(), a.center().x(), a.right()}
                          : QList<int>{a.top(), a.center().y(), a.bottom()};
      };
      auto targets = points(rect());
      for (int i = 0; i < items.size(); ++i)
        if (i != selected && !items[i].place.hidden)
          targets += points(box(i));
      int best = 9;
      for (int pos : points(r))
        for (int t : targets)
          if (qAbs(t - pos) < qAbs(best)) {
            best = t - pos;
            guide = t;
          }
      return guide < 0 ? 0 : best;
    };
    r.translate(align(true, guideX), align(false, guideY));
  }
  item.place =
      Placement::fromRect(r, size(), item.original.size(), item.place.hidden);
  update();
}
void Editor::mouseMoveEvent(QMouseEvent *e) {
  auto pt = e->position().toPoint();
  if (!dragging) {
    int h = handle(pt);
    setCursor(
        h >= 0 ? (h == 0 || h == 3 ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor)
               : Qt::ArrowCursor);
    return;
  }
  if (box(selected) == start)
    remember();
  auto d = pt - origin;
  if (corner < 0)
    adjust(start.translated(d), !(e->modifiers() & Qt::AltModifier));
  else {
    auto anchor = corners(start)[3 - corner];
    auto base = items[selected].original.size();
    double w = start.width() + (corner % 2 ? d.x() : -d.x());
    double h = start.height() + (corner >= 2 ? d.y() : -d.y());
    auto placement = Placement::fromRect(start, size(), base);
    if (e->modifiers() & Qt::ShiftModifier) {
      placement.scale = w / base.width();
      placement.scaleY = h / base.height();
    } else {
      double sw = start.width(), sh = start.height();
      placement.multiplyScale((w * sw + h * sh) / (sw * sw + sh * sh));
    }
    auto r = placement.rect(size(), base);
    r.translate(anchor - corners(r)[3 - corner]);
    adjust(r, false);
  }
  positionControls();
}
void Editor::mouseReleaseEvent(QMouseEvent *) {
  dragging = false;
  guideX = guideY = -1;
  refreshSizes();
}
void Editor::keyPressEvent(QKeyEvent *e) {
  int step = e->modifiers() & Qt::ShiftModifier ? 10 : 1;
  auto &item = items[selected];
  if (e->matches(QKeySequence::Undo)) {
    revert();
    return;
  }
  switch (e->key()) {
  case Qt::Key_Return:
  case Qt::Key_Enter:
  case Qt::Key_Escape:
    finish(true);
    return;
  case Qt::Key_T:
    moveBar();
    return;
  case Qt::Key_Tab:
    selected = (selected + 1) % items.size();
    break;
  case Qt::Key_H:
    toggleVisibility();
    return;
  case Qt::Key_R:
    resetSelected(e->modifiers().testFlag(Qt::ShiftModifier));
    return;
  case Qt::Key_Plus:
  case Qt::Key_Equal:
  case Qt::Key_Minus:
    remember();
    item.place.multiplyScale(1 + (e->key() == Qt::Key_Minus ? -.05 : .05) /
                                     item.place.scale);
    refreshSizes();
    return;
  case Qt::Key_Left:
  case Qt::Key_Right:
  case Qt::Key_Up:
  case Qt::Key_Down:
    remember();
    adjust(
        box(selected).translated(
            step * ((e->key() == Qt::Key_Right) - (e->key() == Qt::Key_Left)),
            step * ((e->key() == Qt::Key_Down) - (e->key() == Qt::Key_Up))),
        false);
    break;
  default:
    QWidget::keyPressEvent(e);
    return;
  }
  positionControls();
  update();
}
