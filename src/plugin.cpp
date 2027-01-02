#include "plugin.h"
#include "bingotile.h"
#include "events.h"
#include "hudlabel.h"
#include "manifest.h"
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QSvgRenderer>

const QStringList WidgetVisibility::keys{
    "match",    "goalReplay", "postMatch",  "spectator",
    "freeplay", "training",   "savedReplay"};

void WidgetVisibility::set(const QString &key, bool value) {
  if (value == defaultFor(key))
    overrides.remove(key);
  else
    overrides.insert(key, value);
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
               Motion &animator, const QJsonObject &config,
               PluginMemory initial, PluginLog log)
    : memory(std::move(initial)), logger(std::move(log)), motion(animator),
      api(game), commands(allowCommands) {
  QDir dir(path);
  id = dir.dirName();
  auto read = [&](const QString &name) {
    if (!error.isEmpty())
      return QByteArray{};
    const bool platform = name.startsWith(":/assets/platforms/");
    const auto relative =
        platform ? name.sliced(QStringLiteral(":/assets/platforms/").size())
                 : name;
    if (relative.isEmpty() || !QDir::isRelativePath(relative) ||
        relative.contains(':') || relative.contains('\\') ||
        relative.split('/').contains("..")) {
      error = "Invalid plugin asset path: " + name;
      return QByteArray{};
    }
    QFile file(platform ? name : dir.filePath(name));
    if (!file.open(QIODevice::ReadOnly)) {
      error = name + ": " + file.errorString();
      return QByteArray{};
    }
    return file.readAll();
  };
  auto readSvg = [&](const QString &name) {
    auto bytes = read(name);
    if (error.isEmpty()) {
      QSvgRenderer renderer(bytes);
      if (!renderer.isValid() || renderer.animated())
        error = name + ": Expected a valid, static SVG";
    }
    return bytes;
  };
  const auto manifest = PluginManifest::read(path);
  error = manifest.error;
  if (!error.isEmpty())
    return;
  const auto &spec = manifest.spec;
  enabled = config["enabled"].toBool(spec.value("enabled").toBool(true));
  if (!enabled)
    return;
  persistStorageWhen = manifest.persistStorageWhen;
  overview = manifest.overview;
  if (spec.contains("visibility"))
    visibility.defaults = spec.value("visibility").toObject();
  const auto savedVisibility = config.value("visibility").toObject();
  for (const auto &key : WidgetVisibility::keys)
    if (const auto value = savedVisibility.value(key); value.isBool())
      visibility.set(key, value.toBool());
  defaults = manifest.defaults;
  options = manifest.options;
  settings = defaults;
  const auto overrides = config["settings"].toObject();
  for (auto it = overrides.begin(); it != overrides.end(); ++it)
    if (defaults.contains(it.key()) &&
        it.value().type() == defaults.value(it.key()).type() &&
        options.value(it.key()).validate(it.value()).isEmpty())
      settings[it.key()] = it.value();
  storage = config["storage"].toObject();
  style = QString::fromUtf8(read("style.qss"));
  auto code = read("main.lua");
  if (!error.isEmpty())
    return;
  title = spec["name"].toString(id);
  int width = spec["width"].toInt(), height = spec["height"].toInt();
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
  centerX = spec["centerX"].toBool();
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
    artwork[art] = {name, readSvg(name)};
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
    const bool elide = obj["elide"].toBool();
    HudLabel *label = id == "bingo" && key.startsWith("cell")
                          ? new BingoTile(panel, elide)
                          : new HudLabel(panel, elide);
    label->setObjectName(key);
    label->setProperty("fadeMs",
                       qBound(0, obj["fadeMs"].toInt(duration), 1000));
    label->setProperty("fill", 1.);
    label->markerWidth = obj["markerWidth"].toInt();
    label->baseOnly = obj["baseOnly"].toBool();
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
      artwork[label] = {name, readSvg(name)};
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
        layout->art[label] = {svg, readSvg(svg)};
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
  baseSize = original.size();
  baseMode = resizeMode;
  const auto alternatives = spec.value("designs").toObject();
  for (auto it = alternatives.begin(); it != alternatives.end(); ++it) {
    const auto name = it.key();
    const auto data = it.value().toObject();
    auto &item = designs[name];
    item.size =
        QSize(data.value("width").toInt(), data.value("height").toInt());
    const auto boxes = data.value("boxes").toObject();
    if (!options.value("style").choices.contains(name) ||
        name == defaults.value("style") || item.size.isEmpty() ||
        item.size.width() > 2048 || item.size.height() > 1024 ||
        boxes.isEmpty()) {
      error = "plugin.json: Invalid style design " + name;
      return;
    }
    for (auto box = boxes.begin(); box != boxes.end(); ++box) {
      const auto key = box.key();
      const auto a = box.value().toArray();
      if (!labels.contains(key) || a.size() != 4 || a[0].toInt(-1) < 0 ||
          a[1].toInt(-1) < 0 || a[2].toInt() <= 0 || a[3].toInt() <= 0 ||
          a[0].toInt() > item.size.width() - a[2].toInt() ||
          a[1].toInt() > item.size.height() - a[3].toInt()) {
        error = "plugin.json: Invalid " + name + " box for " + key;
        return;
      }
      item.boxes.insert(
          key, QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt()));
    }
  }
  selectDesign();
  resizeContent(original.size(), true);
  if (!error.isEmpty())
    return;
  panel->ensurePolished();
  loadScript(code);
  for (const auto &control : overview.controls)
    if (error.isEmpty() && control.type == "command" &&
        !consoleCommands.contains(control.value))
      error = "overview.json: Unknown plugin command " + control.value;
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
  bool changed = false;
  if (event == "SettingsChanged") {
    if (selectDesign()) {
      resizeContent(original.size(), true);
      changed = true;
    } else if (style.contains("{{"))
      applyStyle();
  }
  auto refs = handlers.constFind(event);
  if (refs != handlers.cend())
    for (int ref : refs.value()) {
      ++callbacks;
      changed |= invoke(ref, event, payload, animate);
      if (!error.isEmpty())
        break;
    }
  // These handlers can change visibility even when the match clock is still.
  if (visibilityRule && error.isEmpty() &&
      (event == "Loaded" || event == "RosterChanged" ||
       event == "SettingsChanged" || event == "IdentityChanged" ||
       event == "HistoryReset")) {
    lastMatch = {};
    updateVisibility(Events::match(api));
  }
  if (changed)
    ++updates;
  return changed;
}
