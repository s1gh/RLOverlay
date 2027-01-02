#include "hudlabel.h"
#include "platform.h"
#include "plugin.h"
#include "widgetlayout.h"
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QPainter>
#include <QSvgRenderer>
#include <algorithm>
#include <cmath>

// Rasterize once per size, never on a match update.
void Plugin::renderArt() {
  for (auto it = artwork.cbegin(); it != artwork.cend(); ++it) {
    auto *art = it.key();
    if (!bounds.contains(art))
      art->setGeometry(rect());
    if (art->size().isEmpty())
      continue;
    const auto source =
        variant ? variant->art.value(art, it.value()) : it.value();
    QSvgRenderer renderer(source.bytes);
    if (!renderer.isValid() || renderer.animated()) {
      error = source.file + ": Expected a valid, static SVG";
      return;
    }
    QPixmap image(art->size() * devicePixelRatioF());
    image.setDevicePixelRatio(devicePixelRatioF());
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter, QRectF(art->rect()));
    painter.end();
    art->setPixmap(image);
  }
}

QPixmap Plugin::editorImage(QSize previewSize) {
  // Reflow the preview without moving the HUD window to a draft position.
  if (!previewSize.isEmpty())
    resizeContent(previewSize);
  auto image = grab();
  if (editorPlaceholders.isEmpty())
    return image;

  // A partially filled row can have empty slots beside live artwork.
  const auto occupied = panel->childrenRegion();
  QPainter painter(&image);
  painter.setOpacity(.4);
  for (auto *label : editorPlaceholders)
    if (label->isHidden() && !occupied.intersects(label->geometry()))
      painter.drawPixmap(label->pos(), label->pixmap());
  return image;
}

// Only the base layout defines labels. Variants move the same labels, so
// subscriptions and label values survive every change of aspect ratio.
QString Plugin::readLayouts(const QJsonObject &spec, QJsonArray &fields) {
  if (spec.contains("labels") && !spec["labels"].isArray())
    return "Expected an array of labels";
  fields = spec["labels"].toArray();
  LayoutGroups groups;
  QSet<QString> baseOnly;
  if (spec.contains("layout")) {
    layout = groups.expand(spec["layout"].toObject());
    if (!groups.error.isEmpty())
      return "layout: " + groups.error;
    WidgetLayout base(layout, original.size());
    if (!base.error.isEmpty())
      return "layout: " + base.error;
    for (const auto label : base.labels) {
      fields.append(label);
      if (label.toObject().value("baseOnly").toBool())
        baseOnly.insert(label.toObject().value("id").toString());
    }
    layoutBoxes = base.boxes;
  }
  if (resizeMode != ResizeMode::Responsive) {
    if (spec.contains("portrait") || spec.contains("compact") ||
        spec.contains("wide"))
      return "Set resizeMode to responsive to use layout variants";
    return {};
  }

  auto readVariant = [&](QString key, Variant &mode,
                         double fallback) -> QString {
    if (spec.contains(key) && !spec[key].isObject())
      return "Expected an object";
    const auto config = spec[key].toObject();
    mode.size = {config.contains("width") ? config["width"].toInt()
                                          : original.width(),
                 config.contains("height") ? config["height"].toInt()
                                           : original.height()};
    const auto limit = key == "wide" ? "above" : "below";
    mode.threshold =
        config.contains(limit) ? config[limit].toDouble() : fallback;
    if (mode.size.isEmpty() || mode.size.width() > 2048 ||
        mode.size.height() > 1024)
      return "Expected width 1–2048 and height 1–1024";
    if (spec.contains(key) && mode.threshold <= 0)
      return QString("Set a positive %1 breakpoint").arg(limit);

    mode.layout = layout;
    if (config.contains("layout")) {
      if (layout.isEmpty() || !config["layout"].isObject())
        return "Expected a layout object and a base layout";
      const auto overrides = config["layout"].toObject();
      // A named group supplies its own children instead of inheriting the root.
      if (overrides.contains("use"))
        mode.layout = {};
      for (auto it = overrides.begin(); it != overrides.end(); ++it)
        mode.layout[it.key()] = it.value();
      mode.layout = groups.expand(mode.layout);
      if (!groups.error.isEmpty())
        return groups.error;
    }
    if (!mode.threshold || mode.layout.isEmpty())
      return {};
    WidgetLayout alternate(mode.layout, mode.size);
    if (!alternate.error.isEmpty())
      return alternate.error;
    for (auto it = alternate.boxes.cbegin(); it != alternate.boxes.cend(); ++it)
      if (!layoutBoxes.contains(it.key()))
        return "Unknown label " + it.key();
    for (auto it = layoutBoxes.cbegin(); it != layoutBoxes.cend(); ++it)
      if (!alternate.boxes.contains(it.key()) && !baseOnly.contains(it.key()))
        return "Missing label " + it.key();
    return {};
  };

  // Absolute labels can also supply portrait rectangles without a root group.
  const double portraitDefault =
      spec.contains("compact") && !spec.contains("portrait") ? 0 : 1;
  if (auto problem = readVariant("portrait", portrait, portraitDefault);
      !problem.isEmpty())
    return "portrait: " + problem;
  if (auto problem = readVariant("compact", compact, 0); !problem.isEmpty())
    return "compact: " + problem;
  if (auto problem = readVariant("wide", wide, 0); !problem.isEmpty())
    return "wide: " + problem;
  if (compact.threshold && compact.threshold <= portrait.threshold)
    return "compact.below must be greater than portrait.below";
  if (wide.threshold &&
      wide.threshold <= std::max(compact.threshold, portrait.threshold))
    return "wide.above must be greater than the other breakpoints";
  return {};
}

double Plugin::layoutScale() const {
  const auto design = designSize();
  return std::min(double(width()) / design.width(),
                  double(height()) / design.height());
}

// Alternate designs share live labels, event subscriptions and match storage.
// The default choice keeps the original responsive breakpoints.
bool Plugin::selectDesign() {
  if (designs.isEmpty())
    return false;
  const auto name = settings.value("style").toString();
  const auto it = designs.constFind(name);
  const auto *next = it == designs.cend() ? nullptr : &it.value();
  if (design == next)
    return false;
  design = next;
  panel->setProperty("design", name);
  original.setSize(design ? design->size : baseSize);
  resizeMode = design ? ResizeMode::Proportional : baseMode;
  return true;
}

void Plugin::selectLayout() {
  const double aspect = double(width()) / height();
  variant = nullptr;
  if (design)
    return;
  if (aspect < portrait.threshold)
    variant = &portrait;
  else if (aspect < compact.threshold)
    variant = &compact;
  else if (wide.threshold && aspect > wide.threshold)
    variant = &wide;
}

void Plugin::reflow() {
  if (design || layout.isEmpty())
    return;
  QSet<QString> collapsed;
  for (auto *label : labels)
    if (label->collapsed())
      collapsed.insert(label->objectName());
  const auto &root = variant ? variant->layout : layout;
  layoutBoxes = WidgetLayout(root, size(), layoutScale(), collapsed).boxes;
}

QRect Plugin::labelBounds(QLabel *label) const {
  if (design) {
    const auto box = design->boxes.value(label->objectName());
    const auto scale = layoutScale();
    return QRectF(box.x() * scale, box.y() * scale, box.width() * scale,
                  box.height() * scale).toRect();
  }
  if (!layoutBoxes.isEmpty()) {
    const auto box = layoutBoxes.constFind(label->objectName());
    if (box != layoutBoxes.cend())
      return box.value();
  }
  double sx = double(width()) / designSize().width();
  double sy = double(height()) / designSize().height();
  auto b = bounds.value(label);
  if (variant)
    b = variant->boxes.value(label, b);
  QRect r(qRound(b.x() * sx), qRound(b.y() * sy), qRound(b.width() * sx),
          qRound(b.height() * sy));
  if (resizeMode == ResizeMode::Responsive &&
      !label->property("stretch").toBool()) {
    // Centers follow the canvas. Text and icons scale uniformly inside it.
    const auto scale = std::min(sx, sy);
    r.setSize(b.size() * scale);
    // Shared anchors keep related labels together in the extra space.
    const auto design = designSize();
    const auto x = label->property("anchorX");
    const auto y = label->property("anchorY");
    const auto row = label->property("rowCenter");
    const double ax =
        x.isValid() ? x.toDouble() * design.width() : b.x() + b.width() * .5;
    const double ay = row.isValid() ? row.toDouble()
                      : y.isValid() ? y.toDouble() * design.height()
                                    : b.y() + b.height() * .5;
    r.moveTo(qRound(b.x() * scale + ax * (sx - scale)),
             qRound(b.y() * scale + ay * (sy - scale)));
  }
  return r;
}

void Plugin::placeLabel(HudLabel *label) {
  if (variant && label->baseOnly) {
    label->setGeometry(QRect());
    return;
  }
  auto r = labelBounds(label);
  auto fill = label->property("fill").toDouble();
  if (label->markerWidth) {
    const int width =
        qMin(r.width(), qMax(1, qRound(label->markerWidth * layoutScale())));
    r.translate(qRound((r.width() - width) * fill), 0);
    r.setWidth(width);
    label->setGeometry(r);
    return;
  }
  const auto vertical = label->property("vertical");
  const bool automatic =
      vertical.typeId() == QMetaType::QString && vertical.toString() == "auto";
  if (automatic ? r.height() > r.width() : vertical.toBool())
    r.setTop(r.bottom() + 1 - qRound(r.height() * fill));
  else
    r.setWidth(qRound(r.width() * fill));
  label->setGeometry(r);
}

static QString scaledStyle(const QString &style, double factor) {
  if (factor == 1)
    return style;
  static const QRegularExpression px(R"((\d+(?:\.\d+)?)px\b)");
  QString result;
  qsizetype start = 0;
  auto matches = px.globalMatch(style);
  while (matches.hasNext()) {
    const auto match = matches.next();
    const double value = match.capturedView(1).toDouble();
    // Keep zero padding and borders at zero, even when scaling down.
    if (value == 0)
      continue;
    result += QStringView(style).sliced(start, match.capturedStart() - start);
    result += QString::number(qMax(1, qRound(value * factor)));
    start = match.capturedEnd(1);
  }
  result += QStringView(style).sliced(start);
  return result;
}

void Plugin::applyStyle() {
  panel->setProperty("portrait", variant == &portrait);
  panel->setProperty("compact", variant == &compact);
  panel->setProperty("wide", variant == &wide);
  auto sheet = style;
  // Only validated RGB values can be substituted into QSS.
  for (auto [key, option] : std::as_const(options).asKeyValueRange())
    if (option.color)
      sheet.replace("{{" + key + "}}", settings.value(key).toString());
  panel->setStyleSheet(scaledStyle(sheet, layoutScale()));
}

void Plugin::resizeContent(QSize next, bool force) {
  if (!force && size() == next)
    return;
  setFixedSize(next);
  selectLayout();
  reflow();
  panel->setGeometry(rect());
  for (auto *label : labels)
    placeLabel(label);
  renderArt();
  applyStyle();
}

void Plugin::place(QRect r) {
  if (resizeMode == ResizeMode::Proportional &&
      qAbs(r.height() -
           r.width() * double(original.height()) / original.width()) > 1)
    r.setSize(original.size()
                  .scaled(r.size(), Qt::KeepAspectRatio)
                  .expandedTo({1, 1}));
  placed = r;
  resizeContent(r.size());
  if (parentWidget())
    move(r.topLeft());
  else
    positionWindow(*this, r.topLeft(), false);
}
void Plugin::setHudOpacity(int percent) {
  // Wayland does not support window opacity. Composite the widget only
  // when transparency is requested, leaving the default paint path alone.
  if (percent == 100) {
    panel->setGraphicsEffect(nullptr);
    return;
  }
  auto *effect =
      qobject_cast<QGraphicsOpacityEffect *>(panel->graphicsEffect());
  if (!effect) {
    effect = new QGraphicsOpacityEffect(panel);
    panel->setGraphicsEffect(effect);
  }
  effect->setOpacity(percent / 100.);
}

void Plugin::setHudState(HudState state, QWidget *openPanel) {
  // Some compositors animate every map/unmap. Once shown, leave the
  // click-through surface empty on these desktops while the game is away.
  if (state == HudState::Transparent && isVisible()) {
    panel->hide();
    repaint();
    return;
  }
  panel->show();
  if (state == HudState::Visible)
    showHudWindow(*this, openPanel);
  else
    hide();
}
