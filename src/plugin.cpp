#include "plugin.h"
#include "events.h"
#include "platform.h"
#include "widgetlayout.h"
#include <QDir>
#include <QEvent>
#include <QFontDatabase>
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QRegularExpression>
#include <QStyle>
#include <QSvgRenderer>
#include <algorithm>
#include <cmath>
#include <lua.hpp>

// Keep the full value so resizing can reveal more of it.
class HudLabel final : public QLabel {
  bool elide;
  QString fullText;

  void refresh() {
    if (elide)
      setText(fontMetrics().elidedText(fullText, Qt::ElideRight,
                                       contentsRect().width()));
  }

public:
  bool collapseWhenEmpty = false;
  bool collapsed() const { return collapseWhenEmpty && fullText.isEmpty(); }

  HudLabel(QWidget *parent, bool shorten) : QLabel(parent), elide(shorten) {}

  bool setValue(QString value) {
    if (elide) {
      static const QRegularExpression breaks(R"([\r\n\t\x{2028}\x{2029}])");
      value.replace(breaks, " ");
    }
    if (value == fullText)
      return false;
    fullText = value;
    if (elide)
      refresh();
    else
      setText(value);
    return true;
  }

protected:
  void resizeEvent(QResizeEvent *event) override {
    QLabel::resizeEvent(event);
    refresh();
  }
  void changeEvent(QEvent *event) override {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange)
      refresh();
  }
};

static void resetBudget(lua_State *vm) {
  lua_sethook(
      vm,
      [](lua_State *l, lua_Debug *) {
        luaL_error(l, "Instruction limit exceeded");
      },
      LUA_MASKCOUNT, 100000);
}

static void push(lua_State *vm, const QJsonValue &value, int depth = 0) {
  if (depth > 24) {
    lua_pushnil(vm);
    return;
  }
  if (value.isObject()) {
    lua_newtable(vm);
    const auto object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
      push(vm, it.value(), depth + 1);
      lua_setfield(vm, -2, it.key().toUtf8());
    }
  } else if (value.isArray()) {
    lua_newtable(vm);
    int index = 1;
    for (auto entry : value.toArray()) {
      push(vm, entry, depth + 1);
      lua_rawseti(vm, -2, index++);
    }
  } else if (value.isString())
    lua_pushstring(vm, value.toString().toUtf8());
  else if (value.isDouble())
    lua_pushnumber(vm, value.toDouble());
  else if (value.isBool())
    lua_pushboolean(vm, value.toBool());
  else
    lua_pushnil(vm);
}

const QStringList WidgetVisibility::keys{"match", "goalReplay", "postMatch",
                                         "spectator", "freeplay", "training",
                                         "savedReplay"};

void WidgetVisibility::set(const QString &key, bool value) {
  if (value == defaultFor(key))
    overrides.remove(key);
  else
    overrides.insert(key, value);
}

static QString validateVisibility(const QJsonValue &value) {
  if (!value.isObject())
    return "plugin.json: Expected a visibility object";
  const auto &keys = WidgetVisibility::keys;
  const auto fields = value.toObject();
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    if (!keys.contains(it.key()))
      return "plugin.json: Unknown visibility." + it.key() +
             ". Expected one of " + keys.join(", ");
    if (!it.value().isBool())
      return "plugin.json: Expected a boolean for visibility." + it.key();
  }
  return {};
}

// Select one activity. Spectator permission only widens the audience for
// enabled match activities, including team selection before joining a side.
bool WidgetVisibility::allows(const QJsonObject &m) const {
  const auto mode = m.value("mode");
  if (mode == "freeplay" || mode == "training")
    return enabled(mode.toString());
  if (mode == "replay" || m.value("isSavedReplay").toBool())
    return enabled("savedReplay");
  if (mode != "match")
    return !defaults;
  if ((m.value("isSpectating").toBool() || !m.value("isOnTeam").toBool(true)) &&
      !enabled("spectator"))
    return false;
  const auto phase = m.value("phase");
  if (phase == "none" || phase == "lobby")
    return !defaults;
  if (phase == "ended" || phase == "podium")
    return enabled("postMatch");
  if (phase == "replay" || m.value("isReplay").toBool())
    return enabled("goalReplay");
  // A mid-match connection can have a known mode but an unknown phase.
  return enabled("match");
}

Plugin::Plugin(const QString &path, Api &game, bool allowCommands,
               Motion &animator, const QJsonObject &config)
    : motion(animator), api(game), commands(allowCommands) {
  QDir dir(path);
  id = dir.dirName();
  auto read = [&](const QString &name) {
    if (!error.isEmpty())
      return QByteArray{};
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::ReadOnly)) {
      error = name + ": " + file.errorString();
      return QByteArray{};
    }
    return file.readAll();
  };
  const auto bytes = read("plugin.json");
  if (!error.isEmpty())
    return;
  QJsonParseError parse;
  const auto manifest = QJsonDocument::fromJson(bytes, &parse);
  if (parse.error != QJsonParseError::NoError) {
    // Qt reports a byte offset. Count lines in the original UTF-8 input.
    const auto line = bytes.left(parse.offset).count('\n') + 1;
    error = QString("plugin.json:%1: %2").arg(line).arg(parse.errorString());
    return;
  }
  if (!manifest.isObject()) {
    error = "plugin.json: Expected a JSON object";
    return;
  }
  auto spec = manifest.object();
  enabled = config["enabled"].toBool(spec.value("enabled").toBool(true));
  if (!enabled)
    return;
  if (spec.contains("visibility")) {
    error = validateVisibility(spec.value("visibility"));
    if (!error.isEmpty())
      return;
    visibility.defaults = spec.value("visibility").toObject();
  }
  const auto savedVisibility = config.value("visibility").toObject();
  for (const auto &key : WidgetVisibility::keys)
    if (const auto value = savedVisibility.value(key); value.isBool())
      visibility.set(key, value.toBool());
  if (spec.contains("settings") && !spec.value("settings").isObject()) {
    error = "plugin.json: Expected a settings object";
    return;
  }
  const auto declarations = spec.value("settings").toObject();
  const auto overrides = config["settings"].toObject();
  for (auto it = declarations.begin(); it != declarations.end(); ++it) {
    const auto key = it.key();
    auto &option = options[key];
    QJsonValue initial;
    if (key.isEmpty() || key.contains(' ') ||
        !option.read(it.value(), initial)) {
      error = "plugin.json: Invalid setting " + key;
      return;
    }
    defaults[key] = initial;
    const auto saved = overrides.value(key);
    settings[key] =
        saved.type() == initial.type() && option.validate(saved).isEmpty()
            ? saved
            : initial;
  }
  storage = config["storage"].toObject();
  style = QString::fromUtf8(read("style.qss"));
  auto code = read("main.lua");
  if (!error.isEmpty())
    return;
  title = spec["name"].toString(id);
  int width = spec["width"].toInt(), height = spec["height"].toInt();
  if (spec["api"].toInt() != 1) {
    error = "plugin.json: Set api to 1";
    return;
  }
  if (width < 1 || height < 1 || width > 2048 || height > 1024) {
    error = "plugin.json: Expected width 1–2048 and height 1–1024";
    return;
  }
  const auto mode = spec.value("resizeMode");
  if (mode == "responsive")
    resizeMode = ResizeMode::Responsive;
  else if (mode == "stretch")
    resizeMode = ResizeMode::Stretch;
  else if (!mode.isUndefined() && mode != "proportional") {
    error = "plugin.json: Expected proportional, responsive or stretch for "
            "resizeMode";
    return;
  }
  original = QRect(spec["x"].toInt(), spec["y"].toInt(), width, height);
  setFixedSize(width, height);
  QJsonArray fields;
  const auto problem = readLayouts(spec, fields);
  if (!problem.isEmpty()) {
    error = "plugin.json: " + problem;
    return;
  }
  selectLayout();
  static const auto fonts = [] {
    QFontDatabase::addApplicationFont(
        ":/fonts/FiraSansCondensed-HeavyItalic.ttf");
    return QFontDatabase::addApplicationFont(":/fonts/FiraSans-SemiBold.ttf");
  }();
  Q_UNUSED(fonts)
  panel = new QWidget(this);
  panel->setObjectName("panel");
  panel->setGeometry(rect());
  if (spec.contains("background")) {
    auto *art = new QLabel(panel);
    art->setObjectName("art");
    const auto name = spec["background"].toString();
    artwork[art] = {name, read(name)};
  }
  int duration = qBound(0, spec["fadeMs"].toInt(), 1000);
  // Expand repeated rows once. Lua receives ordinary labels such as name1.
  if (spec.contains("rows")) {
    const auto rows = spec["rows"].toObject();
    const int count = rows["count"].toInt(), step = rows["height"].toInt();
    const auto cells = rows["labels"].toArray();
    if (count < 1 || count > 32 || step < 1 || step > height ||
        cells.isEmpty()) {
      error = "plugin.json: Expected 1–32 rows with a height and labels";
      return;
    }
    for (int i = 0; i < count; ++i) {
      for (const auto &cell : cells) {
        auto copy = cell.toObject();
        const auto key = copy.value("id").toString();
        if (!key.isEmpty())
          copy["id"] = key + QString::number(i + 1);
        copy["y"] = copy.value("y").toDouble() + i * step;
        if (rows.contains("y"))
          copy["rowCenter"] = rows["y"].toDouble() + (i + .5) * step;
        for (auto layout : {"portrait", "compact", "wide"}) {
          auto box = copy.value(layout).toArray();
          if (box.size() == 4 && box[1].isDouble()) {
            box[1] = box[1].toDouble() + i * step;
            copy[layout] = box;
          }
        }
        fields.append(copy);
      }
    }
  }
  for (auto item : fields) {
    auto obj = item.toObject();
    auto key = obj["id"].toString();
    if (key.isEmpty() || labels.contains(key)) {
      error = key.isEmpty() ? QString("plugin.json: Label %1 needs an id")
                                  .arg(labels.size() + 1)
                            : "plugin.json: Duplicate label id " + key;
      return;
    }
    auto *label = new HudLabel(panel, obj["elide"].toBool());
    label->setObjectName(key);
    label->setProperty("fadeMs",
                       qBound(0, obj["fadeMs"].toInt(duration), 1000));
    label->setProperty("fill", 1.);
    label->setProperty("stretch", obj["stretch"].toBool());
    for (auto key : {"anchorX", "anchorY"})
      if (obj.contains(key))
        label->setProperty(key, qBound(0., obj[key].toDouble(), 1.));
    if (obj.contains("rowCenter"))
      label->setProperty("rowCenter", obj["rowCenter"].toDouble());
    label->setProperty("vertical", obj["vertical"].toVariant());
    label->setTextFormat(Qt::PlainText);
    label->setGeometry(obj["x"].toInt(), obj["y"].toInt(), obj["w"].toInt(),
                       obj["h"].toInt());
    label->setAlignment(
        Qt::AlignVCenter |
        (obj["center"].toBool() ? Qt::AlignHCenter : Qt::AlignLeft));
    if (obj.contains("svg")) {
      const auto name = obj["svg"].toString();
      artwork[label] = {name, read(name)};
      if (obj["editorPlaceholder"].toBool())
        editorPlaceholders.append(label);
    }
    label->setVisible(obj["visible"].toBool(true));
    label->setValue(obj["text"].toString());
    label->collapseWhenEmpty =
        layoutBoxes.contains(key) && obj["collapseWhenEmpty"].toBool();
    bounds[label] = label->geometry();
    for (auto *layout : {&portrait, &compact, &wide}) {
      QString name = layout == &portrait ? "portrait"
                     : layout == &wide   ? "wide"
                                         : "compact";
      const auto svg = obj.value(name + "Svg").toString();
      if (!svg.isEmpty()) {
        if (!layout->threshold || !artwork.contains(label)) {
          error = "plugin.json: Invalid " + name + "Svg for " + key;
          return;
        }
        layout->art[label] = {svg, read(svg)};
      }
      if (!obj.contains(name))
        continue;
      const auto box = obj[name].toArray();
      if (!layout->threshold || box.size() != 4 || !box[0].isDouble() ||
          !box[1].isDouble() || box[2].toInt() <= 0 || box[3].toInt() <= 0) {
        error = "plugin.json: Invalid " + name + " bounds for " + key;
        return;
      }
      layout->boxes[label] =
          QRect(box[0].toInt(), box[1].toInt(), box[2].toInt(), box[3].toInt());
    }
    labels.insert(key, label);
  }
  if (!error.isEmpty())
    return;
  if (labels.isEmpty()) {
    error = "plugin.json: Expected at least one label";
    return;
  }
  reflow();
  for (auto *label : labels)
    placeLabel(label);
  renderArt();
  if (!error.isEmpty())
    return;
  applyStyle();
  panel->ensurePolished();
  vm = luaL_newstate();
  if (!vm || !lua_checkstack(vm, 128)) {
    error = "Cannot allocate Lua stack";
    return;
  }
  luaL_requiref(vm, "_G", luaopen_base, 1);
  lua_pop(vm, 1);
  for (auto name : {"load", "loadfile", "dofile", "pcall", "xpcall",
                    "collectgarbage", "print", "warn"}) {
    lua_pushnil(vm);
    lua_setglobal(vm, name);
  }
  luaL_requiref(vm, "math", luaopen_math, 1);
  lua_pop(vm, 1);
  luaL_requiref(vm, "string", luaopen_string, 1);
  lua_pop(vm, 1);
  bindApi();
  resetBudget(vm);
  if (luaL_loadbufferx(vm, code.constData(), code.size(),
                       ("@" + id + "/main.lua").toUtf8(), "t") ||
      lua_pcall(vm, 0, 1, 0)) {
    error = QString::fromUtf8(lua_tostring(vm, -1));
    if (error.isEmpty())
      error = "Lua load error";
    return;
  }
  loading = false;
  lua_pop(vm, 1);
  if (!consoleCommands.isEmpty() &&
      (QStringList{"plugin", "player", "console", "overlay", "bind", "events",
                   "factory", "game", "data"}
           .contains(id) ||
       id.contains(' ') || id.contains('.'))) {
    error =
        "Choose a non-reserved plugin directory name without spaces or dots";
    return;
  }
  if (handlers.isEmpty() && !visibilityRule && !visibility.defaults) {
    error = "main.lua: Register an event, visibility rule or console command";
    return;
  }
  updateVisibility(Events::match(api));
}
// Rasterize once per size, never on a match update.
void Plugin::renderArt() {
  for (auto it = artwork.cbegin(); it != artwork.cend(); ++it) {
    auto *art = it.key();
    if (!bounds.contains(art))
      art->setGeometry(rect());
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
  if (spec.contains("layout")) {
    layout = groups.expand(spec["layout"].toObject());
    if (!groups.error.isEmpty())
      return "layout: " + groups.error;
    WidgetLayout base(layout, original.size());
    if (!base.error.isEmpty())
      return "layout: " + base.error;
    for (const auto label : base.labels)
      fields.append(label);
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
      if (!alternate.boxes.contains(it.key()))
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

void Plugin::selectLayout() {
  const double aspect = double(width()) / height();
  variant = nullptr;
  if (aspect < portrait.threshold)
    variant = &portrait;
  else if (aspect < compact.threshold)
    variant = &compact;
  else if (wide.threshold && aspect > wide.threshold)
    variant = &wide;
}

void Plugin::reflow() {
  if (layout.isEmpty())
    return;
  QSet<QString> collapsed;
  for (auto *label : labels)
    if (label->collapsed())
      collapsed.insert(label->objectName());
  const auto &root = variant ? variant->layout : layout;
  layoutBoxes = WidgetLayout(root, size(), layoutScale(), collapsed).boxes;
}

QRect Plugin::labelBounds(QLabel *label) const {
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

void Plugin::placeLabel(QLabel *label) {
  auto r = labelBounds(label);
  auto fill = label->property("fill").toDouble();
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

void Plugin::resizeContent(QSize next) {
  if (size() == next)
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

Plugin::~Plugin() {
  if (vm)
    lua_close(vm);
}
void Plugin::paintEvent(QPaintEvent *event) {
  ++paints;
  QWidget::paintEvent(event);
}

bool Plugin::applyVisibility(const QJsonObject &overrides) {
  const bool before = visibleInMatch();
  visibility.overrides = overrides;
  contextVisible = visibility.allows(lastMatch);
  return before != visibleInMatch();
}

bool Plugin::updateVisibility(const QJsonObject &match) {
  if (!error.isEmpty() || match == lastMatch)
    return false;
  const bool before = visibleInMatch();
  lastMatch = match;
  contextVisible = visibility.allows(match);
  if (visibilityRule)
    invoke(visibilityRule, "rl.visibleWhen", match, false);
  return before != visibleInMatch();
}

bool Plugin::deliver(const QString &event, const QJsonObject &payload,
                     bool animate) {
  if (!error.isEmpty())
    return false;
  if (event == "SettingsChanged" && style.contains("{{"))
    applyStyle();
  auto refs = handlers.constFind(event);
  if (refs == handlers.cend())
    return false;
  bool changed = false;
  for (int ref : refs.value()) {
    ++callbacks;
    changed |= invoke(ref, event, payload, animate);
    if (!error.isEmpty())
      break;
  }
  // These handlers can change visibility even when the match clock is still.
  if (visibilityRule && error.isEmpty() &&
      (event == "RosterChanged" || event == "SettingsChanged" ||
       event == "IdentityChanged" || event == "HistoryReset")) {
    lastMatch = {};
    updateVisibility(Events::match(api));
  }
  if (changed)
    ++updates;
  return changed;
}

// Reset button labels use the same argument keys as console completions.
static QMap<QString, QString> argumentMap(lua_State *vm) {
  QMap<QString, QString> result;
  if (lua_istable(vm, -1)) {
    lua_pushnil(vm);
    while (lua_next(vm, -2)) {
      if (lua_type(vm, -2) == LUA_TSTRING && lua_type(vm, -1) == LUA_TSTRING) {
        const auto key = QString::fromUtf8(lua_tostring(vm, -2));
        if (!key.contains(' ') && !key.contains('\n'))
          result[key] = QString::fromUtf8(lua_tostring(vm, -1));
      }
      lua_pop(vm, 1);
    }
  }
  return result;
}

QString Plugin::resetButton(const QString &argument) const {
  const auto text = resetButtons.value(argument).trimmed();
  return text.isEmpty() ? "Reset" : text;
}

QMap<QString, QString> Plugin::complete(const QString &name,
                                        const QString &args) {
  if (!error.isEmpty() || !completions.contains(name))
    return {};
  resetBudget(vm);
  lua_rawgeti(vm, LUA_REGISTRYINDEX, completions.value(name));
  push(vm, args);
  if (lua_pcall(vm, 1, 1, 0)) {
    qWarning() << id << name << "completion failed" << lua_tostring(vm, -1);
    lua_pop(vm, 1);
    return {};
  }
  const auto result = argumentMap(vm);
  lua_pop(vm, 1);
  return result;
}

QString Plugin::runCommand(const QString &name, const QString &args) {
  if (!error.isEmpty())
    return error;
  if (!consoleCommands.contains(name))
    return "Unknown plugin command";
  QString reply;
  if (invoke(handlers.value("cmd." + name).first(), commandName(name), args,
             true, &reply))
    ++updates;
  return error.isEmpty() ? reply : error;
}

bool Plugin::invoke(int ref, const QString &handler, const QJsonValue &argument,
                    bool animate, QString *reply) {
  if (!lua_checkstack(vm, 128)) {
    error = "Cannot grow Lua stack";
  } else {
    resetBudget(vm);
    lua_rawgeti(vm, LUA_REGISTRYINDEX, ref);
    push(vm, argument);
    if (!lua_pcall(vm, 1, reply ? 2 : 1, 0)) {
      if (ref == visibilityRule) {
        if (!lua_isboolean(vm, -1)) {
          lua_pop(vm, 1);
          // The rule returned normally, so Lua has no error location to report.
          lua_Debug info{};
          lua_rawgeti(vm, LUA_REGISTRYINDEX, ref);
          lua_getinfo(vm, ">S", &info);
          error =
              QString("%1/main.lua:%2: rl.visibleWhen must return a boolean")
                  .arg(id)
                  .arg(info.linedefined);
          hide();
          return false;
        }
        bool visible = lua_toboolean(vm, -1);
        lua_pop(vm, 1);
        bool changed = visible != ruleVisible;
        ruleVisible = visible;
        return changed;
      }
      // Commands may return a message plus a table of label updates.
      if (reply) {
        if (lua_isstring(vm, -2))
          *reply = QString::fromUtf8(lua_tostring(vm, -2));
        lua_remove(vm, lua_istable(vm, -2) ? -1 : -2);
      }
      const bool changed = apply(animate);
      if (error.isEmpty())
        return changed;
    } else {
      error = QString::fromUtf8(lua_tostring(vm, -1));
      if (error.isEmpty())
        error = "Lua runtime error";
      lua_pop(vm, 1);
    }
  }
  error = handler + " — " + error;
  qWarning().noquote() << id << error;
  hide();
  return false;
}

bool Plugin::apply(bool animate) {
  bool changed = false;
  bool resize = false;
  if (lua_istable(vm, -1)) {
    // Visit only the returned updates. A typo should identify the callback
    // and the missing label instead of silently leaving stale text on screen.
    lua_pushnil(vm);
    while (lua_next(vm, -2)) {
      const auto key = lua_type(vm, -2) == LUA_TSTRING
                           ? QString::fromUtf8(lua_tostring(vm, -2))
                           : QString{};
      auto *label = labels.value(key);
      if (!label || !(lua_isstring(vm, -1) || lua_istable(vm, -1))) {
        error = !label ? "Unknown label '" + key + "'"
                       : "Expected text, a number or a table for label '" +
                             key + "'";
        lua_pop(vm, 2); // value and key
        break;
      }
      const bool wasCollapsed = label->collapsed();
      changed |= applyLabel(label, animate);
      resize |= wasCollapsed != label->collapsed();
      lua_pop(vm, 1);
    }
  }
  lua_pop(vm, 1);
  if (resize) {
    reflow();
    bool resizedArt = false;
    for (auto *label : labels) {
      const auto before = label->size();
      placeLabel(label);
      resizedArt |= before != label->size() && artwork.contains(label);
    }
    if (resizedArt)
      renderArt();
  }
  return changed;
}

// JSON counters arrive as Lua floats. Keep explicit strings (e.g. "01") intact.
static QString labelText(lua_State *vm) {
  if (lua_type(vm, -1) == LUA_TNUMBER) {
    int whole;
    const auto value = lua_tointegerx(vm, -1, &whole);
    if (whole)
      return QString::number(value);
  }
  return QString::fromUtf8(lua_tostring(vm, -1));
}

// A label accepts plain text or a table of fields. Leave its value on the
// stack so the caller can pop it the same way in both cases.
bool Plugin::applyLabel(HudLabel *label, bool animate) {
  bool changed = false;
  Preset preset = Preset::None;
  int durationMs = 0, delayMs = 0;
  bool hasValue = false;
  const bool structured = lua_istable(vm, -1);
  if (structured) {
    auto field = [&](const char *key) {
      lua_pushstring(vm, key);
      lua_rawget(vm, -2);
    };
    auto milliseconds = [&](const char *key, int limit) {
      field(key);
      int value = std::clamp<lua_Integer>(lua_tointeger(vm, -1), 0, limit);
      lua_pop(vm, 1);
      return value;
    };
    field("visible");
    hasValue = lua_isboolean(vm, -1);
    if (lua_isboolean(vm, -1) &&
        label->isHidden() == bool(lua_toboolean(vm, -1))) {
      label->setVisible(lua_toboolean(vm, -1));
      changed = true;
    }
    lua_pop(vm, 1);
    field("state");
    if (lua_isstring(vm, -1)) {
      hasValue = true;
      auto state = QString::fromUtf8(lua_tostring(vm, -1));
      if (label->property("state").toString() != state) {
        label->setProperty("state", state);
        label->style()->unpolish(label);
        label->style()->polish(label);
        label->update();
        changed = true;
      }
    }
    lua_pop(vm, 1);
    field("fill");
    bool hasFill = lua_isnumber(vm, -1) && std::isfinite(lua_tonumber(vm, -1));
    double fill = hasFill ? qBound(0., lua_tonumber(vm, -1), 1.) : 0.;
    lua_pop(vm, 1);
    field("drainMs");
    if (hasFill || lua_isnumber(vm, -1)) {
      auto paint = [this, label](double value) {
        label->setProperty("fill", value);
        placeLabel(label);
      };
      const double current = label->property("fill").toDouble();
      const int drainMs =
          std::clamp<lua_Integer>(lua_tointeger(vm, -1), 0, 3600000);
      lua_pop(vm, 1);
      const int smoothMs = hasFill ? milliseconds("smoothMs", 1000) : 0;
      motion.meter(label, hasFill ? fill : current, animate ? drainMs : 0,
                   animate ? smoothMs : 0, paint);
      changed |= hasFill && fill != current;
      hasValue = true;
    } else
      lua_pop(vm, 1);
    field("animation");
    if (!lua_isnil(vm, -1) && !lua_isboolean(vm, -1)) {
      const auto name = lua_isstring(vm, -1) ? labelText(vm) : QString{};
      preset = animationPreset(name);
      if (preset == Preset::None)
        error = "Unknown animation '" + name + "' on label '" +
                label->objectName() + "'";
    }
    lua_pop(vm, 1);
    if (preset != Preset::None) {
      durationMs = milliseconds("durationMs", 2000);
      delayMs = milliseconds("delayMs", 1000);
    }
    field("text");
  }
  if (lua_isstring(vm, -1)) {
    hasValue = true;
    if (label->setValue(labelText(vm))) {
      changed = true;
      if (preset == Preset::None && label->property("fadeMs").toInt()) {
        preset = Preset::Fade;
        durationMs = label->property("fadeMs").toInt();
      }
    }
  }
  if (structured)
    lua_pop(vm, 1);
  // A standalone animation is an explicit trigger, including on static SVGs.
  // Repeated snapshots with unchanged values must not restart effects.
  if (animate && preset != Preset::None && (changed || !hasValue) &&
      label->isVisible()) {
    motion.play(label, preset, durationMs, delayMs);
    changed = true;
  } else if (changed && label->graphicsEffect()) {
    motion.stop(label);
  }
  return changed;
}

static Plugin *pluginFor(lua_State *l) {
  return static_cast<Plugin *>(lua_touserdata(l, lua_upvalueindex(1)));
}

void Plugin::bindApi() {
  lua_newtable(vm);
  auto bind = [&](const char *name, lua_CFunction fn, bool raw = false) {
    lua_pushlightuserdata(vm, this);
    lua_pushboolean(vm, raw);
    lua_pushcclosure(vm, fn, 2);
    lua_setfield(vm, -2, name);
  };
  auto subscribe = [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading)
      return luaL_error(l, "Register subscriptions at startup");
    const char *event = luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TFUNCTION);
    bool raw = lua_toboolean(l, lua_upvalueindex(2));
    if (raw ? !Api::rawEvents.contains(event)
            : !Events::localEvents.contains(event) &&
                  !Events::names().contains(event))
      return luaL_error(l, "Unknown event %s", event);
    lua_pushvalue(l, 2);
    auto key = QString::fromUtf8(event);
    if (raw)
      key.prepend("raw.");
    p->handlers[key].append(luaL_ref(l, LUA_REGISTRYINDEX));
    return 0;
  };
  bind("visibleWhen", [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading || p->visibilityRule)
      return luaL_error(l, "Register one visibility rule at startup");
    luaL_checktype(l, 1, LUA_TFUNCTION);
    lua_pushvalue(l, 1);
    p->visibilityRule = luaL_ref(l, LUA_REGISTRYINDEX);
    return 0;
  });
  bind("setting", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *key = luaL_checkstring(l, 1);
    if (!p->settings.contains(key))
      return luaL_error(l, "Unknown setting %s", key);
    push(l, p->settings.value(key));
    return 1;
  });
  bind("registerCommand", [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading)
      return luaL_error(l, "Register commands at startup");
    const char *name = luaL_checkstring(l, 1);
    const char *help = luaL_checkstring(l, 2);
    luaL_checktype(l, 3, LUA_TFUNCTION);
    static const QRegularExpression valid("^[a-z][a-z0-9_]*$");
    if (!valid.match(name).hasMatch() || p->consoleCommands.contains(name))
      return luaL_error(l, "Invalid or duplicate command %s", name);
    if (!lua_isnoneornil(l, 4)) {
      luaL_checktype(l, 4, LUA_TFUNCTION);
      lua_pushvalue(l, 4);
      p->completions.insert(name, luaL_ref(l, LUA_REGISTRYINDEX));
    }
    if (!lua_isnoneornil(l, 5)) {
      if (QString::fromUtf8(name) != "reset")
        return luaL_error(l, "Button labels are only for reset commands");
      if (lua_type(l, 5) == LUA_TSTRING) {
        p->resetButtons[QString()] = QString::fromUtf8(lua_tostring(l, 5));
      } else {
        luaL_checktype(l, 5, LUA_TTABLE);
        lua_pushvalue(l, 5);
        p->resetButtons = argumentMap(l);
        lua_pop(l, 1);
      }
    }
    p->consoleCommands.insert(name, help);
    lua_pushvalue(l, 3);
    p->handlers["cmd." + QString::fromUtf8(name)].append(
        luaL_ref(l, LUA_REGISTRYINDEX));
    return 0;
  });
  lua_newtable(vm);
  bind("get", [](lua_State *l) {
    push(l, pluginFor(l)->storage.value(luaL_checkstring(l, 1)));
    return 1;
  });
  bind("set", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *key = luaL_checkstring(l, 1);
    if (!*key)
      return luaL_error(l, "Storage keys cannot be empty");
    int type = lua_type(l, 2);
    if (type != LUA_TNIL && type != LUA_TSTRING && type != LUA_TBOOLEAN &&
        !(type == LUA_TNUMBER && std::isfinite(lua_tonumber(l, 2))))
      return luaL_error(l, "Store a string, boolean, finite number or nil");
    QJsonValue value(QJsonValue::Undefined);
    if (type == LUA_TSTRING)
      value = QString::fromUtf8(lua_tostring(l, 2));
    if (type == LUA_TBOOLEAN)
      value = bool(lua_toboolean(l, 2));
    if (type == LUA_TNUMBER)
      value = lua_tonumber(l, 2);
    if (p->storage.value(key) != value) {
      p->storage.insert(key, value);
      if (p->storageChanged)
        p->storageChanged();
    }
    return 0;
  });
  bind("clearPrefix", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *keyPrefix = luaL_checkstring(l, 1);
    if (!*keyPrefix)
      return luaL_error(l, "Expected a nonempty storage prefix");
    const auto prefix = QString::fromUtf8(keyPrefix);
    int removed = 0;
    for (const auto &key : p->storage.keys()) {
      if (key.startsWith(prefix)) {
        p->storage.remove(key);
        ++removed;
      }
    }
    if (removed && p->storageChanged)
      p->storageChanged();
    lua_pushinteger(l, removed);
    return 1;
  });
  lua_setfield(vm, -2, "store");
  bind("on", subscribe);
  lua_newtable(vm);
  bind("on", subscribe, true);
  bind("state", [](lua_State *l) {
    auto &state = pluginFor(l)->api.state;
    if (state.isEmpty())
      return 0;
    push(l, state);
    return 1;
  });
  lua_setfield(vm, -2, "raw");
  bind("display", [](lua_State *l) {
    push(l, pluginFor(l)->api.display);
    return 1;
  });
  bind("player_id", [](lua_State *l) {
    const auto &playerId = pluginFor(l)->api.player;
    if (playerId.isEmpty())
      lua_pushnil(l);
    else
      lua_pushstring(l, playerId.toUtf8());
    return 1;
  });
  bind("me", [](lua_State *l) {
    const auto &game = pluginFor(l)->api;
    if (game.me.isEmpty())
      return 0;
    push(l, Events::player(game, game.me));
    return 1;
  });
  bind("players", [](lua_State *l) {
    const auto &game = pluginFor(l)->api;
    push(l, Events::players(game));
    return 1;
  });
  bind("match", [](lua_State *l) {
    const auto &game = pluginFor(l)->api;
    push(l, Events::match(game));
    return 1;
  });
  bind("command", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *name = luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TTABLE);
    QJsonObject args;
    lua_pushnil(l);
    while (lua_next(l, 2)) {
      if (lua_type(l, -2) != LUA_TSTRING) {
        lua_pushboolean(l, 0);
        lua_pushliteral(l, "Expected named fields");
        return 2;
      }
      auto key = QString::fromUtf8(lua_tostring(l, -2));
      switch (lua_type(l, -1)) {
      case LUA_TSTRING:
        args[key] = QString::fromUtf8(lua_tostring(l, -1));
        break;
      case LUA_TNUMBER:
        args[key] = lua_tonumber(l, -1);
        break;
      case LUA_TBOOLEAN:
        args[key] = bool(lua_toboolean(l, -1));
        break;
      default:
        lua_pushboolean(l, 0);
        lua_pushliteral(l, "Expected scalar fields");
        return 2;
      }
      lua_pop(l, 1);
    }
    const auto reason = p->commands && !p->loading
                            ? p->api.command(QString::fromUtf8(name), args)
                            : QString("Commands disabled");
    lua_pushboolean(l, reason.isEmpty());
    lua_pushstring(l, reason.toUtf8());
    return 2;
  });
  lua_setglobal(vm, "rl");
  static constexpr char helpers[] = R"lua(
    local function filter(role)
      local list = {}
      for _, p in ipairs(rl.players()) do
        if p[role] then list[#list+1] = p end
      end
      return list
    end
    function rl.opponents() return filter("isOpponent") end
    function rl.teammates() return filter("isTeammate") end
  )lua";
  if (luaL_dostring(vm, helpers))
    error = QString::fromUtf8(lua_tostring(vm, -1));
}
