#include "layout.h"
#include "animationprofiles.h"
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
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSvgRenderer>
#include <QTimer>
#include <QWindow>
#include <utility>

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
    : path(file), monitor(monitor), preset(name) {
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
Placement LayoutStore::get(QString id, QRect original, QSize screen,
                           ResizeMode mode) const {
  auto widgets = data.value(key()).toObject();
  if (!widgets.contains(id))
    renameBundledWidgets(widgets);
  auto saved = widgets.value(id).toObject();
  auto p = Placement::fromRect(original, screen, original.size());
  if (saved.isEmpty())
    return p;
  double scale = qBound(.5, saved["scale"].toDouble(1), 3.);
  return {saved["x"].toDouble(p.x), saved["y"].toDouble(p.y), scale,
          mode == ResizeMode::Proportional
              ? scale
              : qBound(.5, saved["scaleY"].toDouble(scale), 3.),
          saved["hidden"].toBool()};
}
QMap<QString, QStringList> LayoutStore::presets() const {
  QMap<QString, QStringList> result;
  for (auto it = data.begin(); it != data.end(); ++it) {
    const auto split = it.key().lastIndexOf('/');
    if (split >= 0 && it.value().isObject())
      result[it.key().left(split)] << it.key().mid(split + 1);
  }
  return result;
}

// Browsing another preset shares the JSON snapshot until a write succeeds.
LayoutStore LayoutStore::forPreset(const QString &name) const {
  auto next = *this;
  next.preset = name;
  return next;
}

bool LayoutStore::copyFrom(const QString &sourceMonitor) {
  const auto source = data.value(sourceMonitor + "/" + preset);
  if (sourceMonitor == monitor || !source.isObject())
    return false;
  auto next = data;
  next[key()] = source;
  return write(next);
}

bool LayoutStore::removePreset() {
  if (preset == "default" || !data.contains(key()))
    return false;
  auto next = data;
  next.remove(key());
  return write(next);
}

bool LayoutStore::write(const QJsonObject &next) {
  if (!valid || !saveJson(path, next))
    return false;
  data = next;
  return true;
}

QString LayoutStore::profile() const {
  auto p = data["profile"].toString();
  return animationProfiles.contains(p) ? p : "balanced";
}
// Changing global motion settings must not create a monitor preset.
bool LayoutStore::saveProfile(const QString &name) {
  auto next = data;
  next["version"] = 1;
  next["profile"] = name;
  return write(next);
}

bool LayoutStore::resetAll() { return write({{"version", 1}}); }
bool LayoutStore::save(const QList<Item> &items, QString profile) {
  auto copy = data;
  auto widgets = copy[key()].toObject();
  for (const auto &item : items) {
    auto p = item.place;
    widgets[item.id] = QJsonObject{{"x", p.x},
                                   {"y", p.y},
                                   {"scale", p.scale},
                                   {"scaleY", p.scaleY},
                                   {"hidden", p.hidden}};
  }
  copy[key()] = widgets;
  copy["version"] = 1;
  copy["profile"] = profile;
  return write(copy);
}
static QList<QPoint> corners(QRect r) {
  return {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()};
}
QRect Editor::box(int i) const {
  return items[i].place.rect(size(), items[i].original.size());
}

static QIcon toolIcon(const QByteArray &path, const QString &accent) {
  QSvgRenderer svg(
      "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
      "<path fill='none' stroke='" +
      accent.toUtf8() +
      "' stroke-width='2' "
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

Editor::Editor(QSize screen, QList<Item> widgets, QString mode,
               const Theme &colors)
    : items(std::move(widgets)), profile(mode) {
  setFixedSize(screen);
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  positionWindow(*this, {0, 0}, true);
  bar = new QWidget(this);
  bar->setObjectName("tools");
  bar->setAttribute(Qt::WA_StyledBackground);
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
  for (const auto &name : animationProfiles) {
    auto *b = button(profileTitle(name), [this, name] {
      profile = name;
      update();
    });
    group->addButton(b);
    b->setCheckable(true);
    b->setChecked(profile == name);
  }
  row->addSpacing(12);
  button("Undo", [this] { revert(); });
  button("Reset all", [this] { reset(); });
  button("Cancel", [this] { finish(false); });
  button("Done  ↵", [this] { finish(true); })->setObjectName("save");
  controls = new QWidget(this);
  controls->setObjectName("widgetTools");
  auto *tools = new QHBoxLayout(controls);
  tools->setContentsMargins(12, 4, 10, 4);
  tools->setSpacing(2);
  title = new QLabel;
  title->setTextFormat(Qt::PlainText);
  title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  dimensions = new QLabel;
  dimensions->setObjectName("dimensions");
  tools->addWidget(title, 1);
  tools->addWidget(dimensions);
  tools->addSpacing(4);
  auto action = [&](QString name, QString tip, auto fn) {
    auto *b = new QPushButton;
    b->setObjectName(name);
    b->setFixedSize(30, 28);
    b->setIconSize({18, 18});
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    connect(b, &QPushButton::clicked, this, fn);
    tools->addWidget(b);
    return b;
  };
  action("resetSize", "Reset size (R)", [this] { resetSelected(false); });
  action("resetPosition", "Reset size and position (Shift+R)",
         [this] { resetSelected(true); });
  visibility = action("visibility", "", [this] { toggleVisibility(); });
  setTheme(colors);
  if (bar->sizeHint().width() > width() - 16) {
    row->setSpacing(1);
    for (auto *b : bar->findChildren<QPushButton *>())
      b->setStyleSheet("padding:8px 4px; font-size:11px;");
  }
  bar->adjustSize();
  bar->move((width() - bar->width()) / 2, 20);
}

void Editor::setTheme(const Theme &colors) {
  theme = colors;
  bar->setStyleSheet(theme.panelStyle(R"(
    #tools { background:@base; border:1px solid @border; border-radius:12px; }
    QPushButton { color:@text; font-size:14px; font-weight:600; border:0; padding:9px 12px; border-radius:6px; }
    QPushButton:hover {background:@hover;}
    QPushButton:checked {background:@selected;color:@accent;}
    #save {background:@accent;color:@base;}
    #save:hover {background:@text;}
  )"));
  controls->setStyleSheet(theme.panelStyle(R"(
    QLabel { color:@text; font-size:13px; font-weight:600; }
    #dimensions { color:@muted; font-size:12px; font-weight:400; }
    QPushButton { background:transparent; border:0; border-radius:5px; }
    QPushButton:hover { background:@hover; }
    QPushButton:pressed { background:@selected; }
  )"));
  auto icon = [&](const QByteArray &path) {
    return toolIcon(path, theme.accent);
  };
  controls->findChild<QPushButton *>("resetSize")
      ->setIcon(icon("M3 4v6h6 M3.5 10a9 9 0 1 1 2 8"));
  controls->findChild<QPushButton *>("resetPosition")
      ->setIcon(icon("M3 10l9-8 9 8v11h-6v-7H9v7H3Z"));
  eye =
      icon("M2 12Q12 -3 22 12Q12 27 2 12Z M15 12a3 3 0 1 1 -6 0a3 3 0 1 1 6 0");
  hidden = icon("M3 3l18 18 M9 5q8-2 13 7l-3 4 M5 8l-3 4q5 9 14 7");
  update();
  positionControls();
}
void Editor::positionControls() {
  const auto &item = items[selected];
  const auto r = box(selected);
  const auto name = item.title.isEmpty() ? item.id : item.title;
  title->setToolTip(name);
  const int sx = qRound(item.place.scale * 100),
            sy = qRound(item.place.scaleY * 100);
  const QString scale =
      sx == sy ? QString("%1%").arg(sx) : QString("%1% × %2%").arg(sx).arg(sy);
  const QString pixels = QString("%1 × %2").arg(r.width()).arg(r.height());
  dimensions->setToolTip(QString("%1 px at %2    X %3   Y %4")
                             .arg(pixels, scale)
                             .arg(r.x())
                             .arg(r.y()));
  visibility->setIcon(item.place.hidden ? hidden : eye);
  visibility->setToolTip(item.place.hidden ? "Show widget (H)"
                                           : "Hide widget (H)");
  visibility->setAccessibleName(visibility->toolTip());

  // Share the selection frame. Prefer the bottom edge unless it is occupied.
  constexpr int h = 36;
  const int w = qMin(width(), qMax(124, r.width()));
  const int x = qBound(0, r.left(), width() - w);
  QRect below(x, r.bottom() + 1, w, h), above(x, r.top() - h, w, h);
  auto clear = [&](QRect area) {
    if (!rect().contains(area) || area.intersects(bar->geometry()))
      return false;
    for (int i = 0; i < items.size(); ++i)
      if (i != selected && area.intersects(box(i)))
        return false;
    return true;
  };
  const int y = r.center().y() - h / 2;
  const QRect right(r.right() + 1, y, 124, h), left(r.left() - 124, y, 124, h);
  QRect strip = below;
  if (!clear(below)) {
    if (clear(above))
      strip = above;
    else if (clear(right))
      strip = right;
    else if (clear(left))
      strip = left;
    else if (!rect().contains(below) || bar->geometry().intersects(below))
      strip = above;
  }
  strip.moveTop(qBound(0, strip.top(), qMax(0, height() - h)));
  controls->setGeometry(strip);
  const int room = strip.width() - 126;
  title->setVisible(room >= 48);
  dimensions->setText(pixels + "    " + scale);
  if (dimensions->sizeHint().width() + 110 > room)
    dimensions->setText(pixels);
  dimensions->setVisible(dimensions->sizeHint().width() + 88 <= room);
  controls->setToolTip(name + "   " + dimensions->toolTip());
  controls->layout()->activate();
  title->setText(
      title->fontMetrics().elidedText(name, Qt::ElideRight, title->width()));
  controls->setVisible(!dragging);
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
  positionControls();
}
void Editor::finish(bool commit) {
  if (!isEnabled())
    return;
  if (commit && save && !save(items, profile)) {
    warning = "Could not write layout. Check file permissions or cancel.";
    update();
    return;
  }
  if (!done) {
    hide();
    return;
  }
  // Freeze the last frame while the live windows take over underneath it.
  setUpdatesEnabled(false);
  setEnabled(false);
  done();
}

void Editor::dismiss() {
  hide();
  deleteLater();
}

void Editor::waitForHud(const QList<QWidget *> &widgets) {
  if (widgets.isEmpty() || !windowHandle()->isExposed()) {
    dismiss();
    return;
  }
  for (auto *widget : widgets) {
    pendingPaints.insert(widget);
    widget->installEventFilter(this);
    widget->update();
  }
  // A compositor can withhold exposure from an obscured surface.
  QTimer::singleShot(150, this, &Editor::dismiss);
}

bool Editor::eventFilter(QObject *object, QEvent *event) {
  if (pendingPaints.contains(object) &&
      (event->type() == QEvent::Paint || event->type() == QEvent::Hide ||
       event->type() == QEvent::Destroy)) {
    object->removeEventFilter(this);
    pendingPaints.remove(object);
    // Paint events arrive before Qt flushes the backing store.
    if (pendingPaints.isEmpty())
      QTimer::singleShot(0, this, &Editor::dismiss);
  }
  return QWidget::eventFilter(object, event);
}

void Editor::closeEvent(QCloseEvent *event) {
  event->accept();
  finish(false);
}
// Reflow responsive widgets once per painted size, even during a drag.
static void renderSize(Item &item, QRect bounds) {
  if (item.render &&
      item.image.deviceIndependentSize().toSize() != bounds.size())
    item.image = item.render(bounds);
}

void Editor::refreshSizes() {
  for (int i = 0; i < items.size(); ++i)
    renderSize(items[i], box(i));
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
void Editor::paintEvent(QPaintEvent *event) {
  // Let Qt flush the editor's backing store before hiding the live widgets.
  if (firstFrame && isVisible() && windowHandle()->isExposed())
    QTimer::singleShot(0, this, std::exchange(firstFrame, {}));

  QPainter p(this);
  p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
  QColor shade(theme.base), grid(theme.muted);
  shade.setAlpha(132);
  grid.setAlpha(55);
  p.fillRect(event->rect(), shade);
  const QColor accent(theme.accent);
  p.setPen(grid);
  // Keep the grid anchored to the screen even for a small partial repaint.
  const auto area = event->rect().adjusted(-1, -1, 1, 1).intersected(rect());
  const int x0 = area.left() + (width() / 2 % 32 + 32 - area.left() % 32) % 32;
  const int y0 = area.top() + (height() / 2 % 32 + 32 - area.top() % 32) % 32;
  for (int x = x0; x <= area.right(); x += 32)
    for (int y = y0; y <= area.bottom(); y += 32)
      p.drawPoint(x, y);
  p.setPen(QPen(accent, 1, Qt::DashLine));
  if (guideX >= 0)
    p.drawLine(guideX, 0, guideX, height());
  if (guideY >= 0)
    p.drawLine(0, guideY, width(), guideY);
  for (int i = 0; i < items.size(); ++i) {
    auto r = box(i);
    if (!event->region().intersects(r.adjusted(-5, -5, 5, 5)))
      continue;
    p.setOpacity(items[i].place.hidden ? .36 : 1.);
    if (dragging && i == selected &&
        items[i].resizeMode == ResizeMode::Responsive)
      renderSize(items[i], r);
    p.drawPixmap(r, items[i].image);
    p.setOpacity(1);
    if (i == selected)
      continue;
    p.setPen(QPen(QColor(theme.muted), 1, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r.adjusted(-2, -2, 1, 1), 6, 6);
  }
  auto r = box(selected);
  QPainterPath frame;
  frame.addRoundedRect(r.adjusted(-2, -2, 2, 2), 5, 5);
  if (controls->isVisible()) {
    const auto strip = controls->geometry();
    QPainterPath edge;
    edge.addRoundedRect(strip.adjusted(-2, -2, 2, 2), 5, 5);
    p.fillPath(edge, QColor(theme.surface));
    frame = frame.united(edge);
  }
  p.setPen(QPen(accent, 2));
  p.setBrush(Qt::NoBrush);
  p.drawPath(frame);
  for (auto pt : corners(r))
    p.fillRect(QRect(pt - QPoint(4, 4), QSize(9, 9)), accent);
  auto caption = [&](QString text, int y, QColor color) {
    auto type = font();
    type.setPixelSize(14);
    type.setWeight(QFont::Medium);
    p.setFont(type);
    int w = qMin(width() - 12, p.fontMetrics().horizontalAdvance(text) + 32);
    QRect area((width() - w) / 2, y, w, 32);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(theme.base));
    p.drawRoundedRect(area, 7, 7);
    p.setPen(color);
    p.drawText(area, Qt::AlignCenter,
               p.fontMetrics().elidedText(text, Qt::ElideRight, w - 16));
  };
  bool top = bar->y() == 20;
  if (!warning.isEmpty()) {
    caption(warning, top ? height() - 54 : 20, QColor(theme.warning));
    return;
  }
  QString tips = "Drag to move    Drag a corner to resize";
  if (items[selected].resizeMode != ResizeMode::Proportional)
    tips += "    Drag a side or Shift-drag a corner to resize freely";
  if (width() >= 900)
    tips += "    Tab to select    H to toggle visibility    T to move tools";
  caption(tips + "    Esc to save", top ? height() - 54 : 20,
          QColor(theme.text));
}
Qt::Edges Editor::handle(QPoint p) const {
  const auto r = box(selected);
  const auto pts = corners(r);
  for (int i = 0; i < 4; ++i)
    if ((pts[i] - p).manhattanLength() <= 16)
      return (i % 2 ? Qt::RightEdge : Qt::LeftEdge) |
             (i >= 2 ? Qt::BottomEdge : Qt::TopEdge);

  if (items[selected].resizeMode == ResizeMode::Proportional ||
      !r.adjusted(-5, -5, 5, 5).contains(p))
    return {};
  if (qAbs(p.x() - r.left()) <= 5)
    return Qt::LeftEdge;
  if (qAbs(p.x() - r.right()) <= 5)
    return Qt::RightEdge;
  if (qAbs(p.y() - r.top()) <= 5)
    return Qt::TopEdge;
  if (qAbs(p.y() - r.bottom()) <= 5)
    return Qt::BottomEdge;
  return {};
}
void Editor::mousePressEvent(QMouseEvent *e) {
  if (e->button() != Qt::LeftButton)
    return;
  origin = e->position().toPoint();
  edges = handle(origin);
  if (!edges) {
    int i = items.size() - 1;
    while (i >= 0 && !box(i).contains(origin))
      --i;
    if (i < 0)
      return;
    selected = i;
  }
  start = box(selected);
  dragging = true;
  controls->hide();
  update();
}
void Editor::adjust(QRect r, bool snap) {
  auto &item = items[selected];
  const auto before = box(selected);
  const int oldX = guideX, oldY = guideY;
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
  if (item.resizeMode == ResizeMode::Proportional)
    item.place.scaleY = item.place.scale;
  // The selection handles extend four pixels beyond the widget. Repaint
  // both positions and only the guide lines that appeared or disappeared.
  const auto after = box(selected);
  QRegion dirty;
  if (before != after) {
    dirty += before.adjusted(-5, -5, 5, 5);
    dirty += after.adjusted(-5, -5, 5, 5);
  }
  if (oldX != guideX)
    for (int x : {oldX, guideX})
      if (x >= 0)
        dirty += QRect(x - 2, 0, 5, height());
  if (oldY != guideY)
    for (int y : {oldY, guideY})
      if (y >= 0)
        dirty += QRect(0, y - 2, width(), 5);
  if (!dirty.isEmpty())
    update(dirty);
}
void Editor::mouseMoveEvent(QMouseEvent *e) {
  auto pt = e->position().toPoint();
  // A release can be lost when the window takes focus.
  if (dragging && !(e->buttons() & Qt::LeftButton))
    endDrag();
  if (!dragging) {
    const auto h = handle(pt);
    if (h == Qt::LeftEdge || h == Qt::RightEdge)
      setCursor(Qt::SizeHorCursor);
    else if (h == Qt::TopEdge || h == Qt::BottomEdge)
      setCursor(Qt::SizeVerCursor);
    else if (h)
      setCursor(h == (Qt::LeftEdge | Qt::TopEdge) ||
                        h == (Qt::RightEdge | Qt::BottomEdge)
                    ? Qt::SizeFDiagCursor
                    : Qt::SizeBDiagCursor);
    else
      setCursor(Qt::ArrowCursor);
    return;
  }
  if (box(selected) == start)
    remember();
  auto d = pt - origin;
  if (!edges) {
    adjust(start.translated(d), !(e->modifiers() & Qt::AltModifier));
    return;
  }
  const auto &item = items[selected];
  const auto base = item.original.size();
  const bool horizontal = edges & (Qt::LeftEdge | Qt::RightEdge);
  const bool vertical = edges & (Qt::TopEdge | Qt::BottomEdge);
  const double sw = start.width(), sh = start.height();
  const double w =
      sw + (horizontal ? (edges & Qt::LeftEdge ? -d.x() : d.x()) : 0);
  const double h = sh + (vertical ? (edges & Qt::TopEdge ? -d.y() : d.y()) : 0);
  auto placement = Placement::fromRect(start, size(), base);
  // At minimum width and maximum height (or vice versa), no uniform scale can
  // move.
  const bool pinned =
      (sw == qRound(base.width() * .5) && sh == base.height() * 3) ||
      (sh == qRound(base.height() * .5) && sw == base.width() * 3);
  if (item.resizeMode != ResizeMode::Proportional &&
      (!horizontal || !vertical || pinned ||
       e->modifiers() & Qt::ShiftModifier)) {
    placement.scale = w / base.width();
    placement.scaleY = h / base.height();
  } else {
    if (item.resizeMode == ResizeMode::Proportional)
      placement.scaleY = placement.scale;
    placement.multiplyScale((w * sw + h * sh) / (sw * sw + sh * sh));
  }
  auto r = placement.rect(size(), base);
  r.moveTopLeft(start.topLeft());
  if (edges & Qt::LeftEdge)
    r.moveRight(start.right());
  if (edges & Qt::TopEdge)
    r.moveBottom(start.bottom());
  adjust(r, false);
}
void Editor::mouseReleaseEvent(QMouseEvent *e) {
  if (dragging && e->button() == Qt::LeftButton)
    endDrag();
}
void Editor::endDrag() {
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
