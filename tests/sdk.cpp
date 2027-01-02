#include "check.h"
#include "events.h"
#include "plugins.h"
#include <QApplication>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>

static void compare(const char *kind, QStringList declared,
                    QStringList actual) {
  declared.sort();
  actual.sort();
  if (declared != actual) {
    qCritical() << "SDK" << kind << declared;
    qFatal("Runtime %s: %s", kind, qPrintable(actual.join(", ")));
  }
}

static void testLogging() {
  QTemporaryDir root;
  CHECK(root.isValid());
  auto path = root.filePath("sample");
  CHECK(QDir().mkpath(path));
  for (const auto *file : {"plugin.json", "style.qss"})
    CHECK(QFile::copy(QString("examples/starter/") + file, path + "/" + file));
  QFile script(path + "/main.lua");
  CHECK(script.open(QIODevice::WriteOnly));
  script.write(R"(
    assert(print == nil and warn == nil)
    rl.log("Plugin loaded")
    rl.debug("Current score:", 3, 2)
    rl.on("Loaded", function()
      local t = {nested = {42, true}}
      t.self = t
      setmetatable(t, {__tostring = function() error("unexpected") end})
      rl.log(t)
      rl.warn("line\nnext\027[31m", false, nil)
      rl.error("Invalid configuration")
      rl.log("still running")
      rl.log(string.rep("a", 4000))
      for i = 1, 100 do rl.log(i) end
    end)
  )");
  script.close();
  Api api;
  Motion motion;
  Plugins plugins(QDir(root.path()), root.filePath("prefs.json"), api, motion,
                  {});
  QStringList lines;
  QList<QtMsgType> levels;
  plugins.logger.write = [&](QtMsgType level, const QString &text) {
    levels << level;
    lines << text;
  };
  CHECK(plugins.load("sample", true).isEmpty());
  CHECK(plugins.find("sample") && plugins.find("sample")->error.isEmpty());
  CHECK(lines.size() == 11 && lines.first() == "[sample] Plugin loaded");
  CHECK(lines[1].contains("<cycle>") && lines[1].contains("nested") &&
        lines[1].contains("42") && lines[1].contains("true"));
  CHECK(lines[2] == "[sample] line next [31m false nil");
  CHECK(levels[2] == QtWarningMsg && levels[3] == QtCriticalMsg);
  CHECK(lines[4] == "[sample] still running" && levels[4] == QtInfoMsg);
  CHECK(lines[5].size() == 1024 && lines[5].endsWith("…"));
  CHECK(lines.last().contains("limit reached") &&
        levels.last() == QtWarningMsg);
  CHECK(!lines.join("").contains("Current score"));
  lines.clear();
  levels.clear();
  plugins.logger.debug = true;
  CHECK(plugins.preview("sample").isEmpty());
  CHECK(lines.size() == 11 && levels[1] == QtDebugMsg);
  CHECK(lines[1] == "[sample] Current score: 3 2");
}

static void testVisibility() {
  QTemporaryDir dir;
  CHECK(dir.isValid());
  auto write = [&](const char *name, const QByteArray &bytes) {
    QFile file(dir.filePath(name));
    CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
  };
  auto manifest = [&](QJsonValue visibility) {
    QJsonObject spec{{"api", 1},
                     {"width", 80},
                     {"height", 30},
                     {"labels", QJsonArray{QJsonObject{{"id", "title"}}}}};
    spec.insert("visibility", visibility);
    write("plugin.json", QJsonDocument(spec).toJson());
  };
  Api api;
  Motion motion;
  api.mode = "match";
  api.phase = "live";
  write("style.qss", "");
  write("main.lua", "rl.on('Loaded', function() end)");
  for (const auto &bad : QList<QJsonValue>{
           QJsonValue::Null, true, QJsonArray{}, QJsonObject{{"match", "true"}},
           QJsonObject{{"goalReplays", true}}}) {
    manifest(bad);
    Plugin plugin(dir.path(), api, false, motion);
    CHECK(plugin.error.contains("plugin.json") &&
          plugin.error.contains("visibility"));
    if (bad.isObject())
      CHECK(plugin.error.contains(bad.toObject().keys().first()));
  }
  // Omitting the object allows all contexts and Lua-only rules.
  manifest(QJsonValue::Undefined);
  Plugin unrestricted(dir.path(), api, false, motion);
  CHECK(unrestricted.error.isEmpty() && unrestricted.visibleInMatch());
  const QJsonObject training{
      {"mode", "training"}, {"phase", "paused"}, {"isReplay", true}};
  CHECK(!unrestricted.updateVisibility(training) && unrestricted.visibleInMatch());
  write("main.lua",
        "rl.visibleWhen(function(m) return m.mode == 'training' end)");
  Plugin luaOnly(dir.path(), api, false, motion);
  CHECK(luaOnly.error.isEmpty() && !luaOnly.visibleInMatch());
  CHECK(luaOnly.updateVisibility(training) && luaOnly.visibleInMatch());

  manifest(QJsonObject{{"match", true}});
  Plugin combined(dir.path(), api, false, motion);
  CHECK(combined.error.isEmpty() && !combined.visibleInMatch());
  CHECK(!combined.updateVisibility(training) && !combined.visibleInMatch());
  manifest(QJsonObject{{"training", true}});
  Plugin practice(dir.path(), api, false, motion);
  CHECK(practice.updateVisibility(training) && practice.visibleInMatch());

  write("main.lua", "-- Static widget");
  manifest(QJsonObject{});
  Plugin empty(dir.path(), api, false, motion);
  CHECK(empty.error.isEmpty() && !empty.visibleInMatch());
  manifest(QJsonObject{{"goalReplay", true}, {"match", false}});
  Plugin replay(dir.path(), api, false, motion);
  CHECK(replay.error.isEmpty() && !replay.visibleInMatch());
  auto state = Events::match(api);
  state["isReplay"] = true; // Snapshot can precede GoalReplayStart.
  CHECK(replay.updateVisibility(state) && replay.visibleInMatch());
  state["phase"] = "replay";
  state["isReplay"] = false;
  CHECK(!replay.updateVisibility(state) && replay.visibleInMatch());
  state["isOnTeam"] = false;
  CHECK(replay.updateVisibility(state) && !replay.visibleInMatch());
  state["isOnTeam"] = true;
  state["isSpectating"] = true;
  CHECK(!replay.updateVisibility(state) && !replay.visibleInMatch());
  state["isSpectating"] = false;
  state["phase"] = "ended";
  state["isReplay"] = true;
  CHECK(!replay.updateVisibility(state) && !replay.visibleInMatch());
  CHECK(!replay.updateVisibility(training) && !replay.visibleInMatch());
  manifest(QJsonObject{{"spectator", true}});
  Plugin audience(dir.path(), api, false, motion);
  state["phase"] = "live";
  state["isSpectating"] = true;
  state["isReplay"] = false;
  CHECK(!audience.updateVisibility(state) && !audience.visibleInMatch());
}

static void testBundledVisibility() {
  QTemporaryDir dir;
  CHECK(dir.isValid());
  Api api;
  Motion motion;
  api.mode = "match";
  api.phase = "live";
  api.player = "Steam|123|0";
  api.onTeam = true;
  api.state = {
      {"Players",
       QJsonArray{
           QJsonObject{{"PrimaryId", api.player}, {"TeamNum", 0}},
           QJsonObject{{"Name", "Scout"}, {"TeamNum", 1}, {"bBot", true}}}}};
  Plugins host(QDir("plugins"), dir.filePath("settings.json"), api, motion, {});
  const QStringList all{"scoreboard", "shots", "velocity",
                        "rivals",     "demos", "session"};
  const QJsonObject defaults{{"match", true}, {"goalReplay", true}};
  for (const auto &id : all) {
    QFile file("plugins/" + id + "/plugin.json");
    CHECK(file.open(QIODevice::ReadOnly));
    CHECK(QJsonDocument::fromJson(file.readAll())
              .object().value("visibility").toObject() == defaults);
    CHECK(host.load(id, true).isEmpty());
  }
  CHECK(!host.find("scoreboard")
             ->visibleInMatch()); // Still needs score and clock.
  auto check = [&](QString mode, QString phase, const QStringList &expected,
                   bool spectator = false) {
    QJsonObject state{{"mode", mode},
                      {"phase", phase},
                      {"seconds", 120},
                      {"score", QJsonObject{{"blue", 1}, {"orange", 2}}},
                      {"isSpectating", spectator},
                      {"isOnTeam", !spectator},
                      {"isSavedReplay", mode == "replay"}};
    for (auto &p : host.active) {
      p->updateVisibility(state);
      if (!p->error.isEmpty() ||
          p->visibleInMatch() != expected.contains(p->id))
        qFatal("Unexpected visibility for %s in %s/%s (spectator %d): %s",
               qPrintable(p->id), qPrintable(mode), qPrintable(phase),
               spectator, qPrintable(p->error));
    }
  };
  for (const auto *phase :
       {"countdown", "live", "paused", "unknown", "replay"}) {
    check("match", phase, all);
    check("match", phase, {}, true);
  }
  for (const auto *phase : {"ended", "podium"}) {
    check("match", phase, {});
    check("match", phase, {}, true);
  }
  check("match", "lobby", {});
  check("menu", "none", {});
  check("unknown", "unknown", {});
  check("freeplay", "live", {});
  check("training", "paused", {});
  check("replay", "replay", {});
  check("match", "countdown", all);

  // Players can opt into extra contexts independently of the bundled defaults.
  CHECK(host.saveVisibility("velocity", {{"freeplay", true}, {"training", true},
                                         {"savedReplay", true}}).isEmpty());
  CHECK(host.saveVisibility("session", {{"postMatch", true}}).isEmpty());
  CHECK(host.saveVisibility("shots", {{"spectator", true}}).isEmpty());
  check("match", "live", {"shots"}, true);
  check("match", "replay", {"shots"}, true);
  check("match", "ended", {"session"});
  check("match", "podium", {"session"});
  check("freeplay", "live", {"velocity"});
  check("training", "paused", {"velocity"});
  check("replay", "replay", {"velocity"});
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setApplicationVersion(RLO_VERSION);
  testLogging();
  testVisibility();
  testBundledVisibility();
  QFile sdk("sdk/rloverlay.lua");
  CHECK(sdk.open(QIODevice::ReadOnly));
  QStringList events, raw, functions, modifierFields;
  const QRegularExpression function(R"(^function (rl[.\w]+)\()");
  const QRegularExpression literal(R"re("([\w]+)")re");
  bool rawAlias = false, inModifiers = false;
  while (!sdk.atEnd()) {
    const auto line = QString::fromUtf8(sdk.readLine());
    if (line.startsWith("---@class "))
      inModifiers = line.trimmed() == "---@class RL.GoalModifiers";
    if (inModifiers && line.startsWith("---@field "))
      modifierFields.append(line.section(' ', 1, 1).chopped(1));
    auto match = function.match(line);
    if (match.hasMatch())
      functions.append(match.captured(1));
    if (line.startsWith("---@overload fun(name:") &&
        line.contains(", callback: fun(event:")) {
      auto names = literal.globalMatch(line);
      while (names.hasNext())
        events.append(names.next().captured(1));
    }
    if (!line.startsWith("---| "))
      rawAlias = line.startsWith("---@alias RL.RawEvent");
    else if (rawAlias) {
      auto name = literal.match(line);
      if (name.hasMatch())
        raw.append(name.captured(1));
    }
  }
  compare("events", events, Events::names() + Events::localEvents);
  compare("raw events", raw, Api::rawEvents);

  // Exercise the actual award mapping, including events that must stay
  // separate.
  Api game;
  const QJsonObject scorer{{"Name", "Player"}, {"TeamNum", 0}, {"Shortcut", 1}};
  QStringList flags;
  for (const auto &name : Events::names()) {
    Events play;
    play.process(game, "StatfeedEvent",
                 {{"EventName", name}, {"MainTarget", scorer}});
    auto goal =
        play.process(game, "GoalScored", {{"Scorer", scorer}}).first().data;
    if (goal["modifiers"].toObject()[name].toBool())
      flags.append(name);
  }
  compare("goal modifiers", modifierFields, flags);

  // Inspect the actual Lua table, including functions installed by Lua helpers.
  QTemporaryDir dir;
  CHECK(dir.isValid());
  for (const auto *file : {"plugin.json", "style.qss"})
    CHECK(QFile::copy(QString("examples/starter/") + file, dir.filePath(file)));
  QFile script(dir.filePath("main.lua"));
  CHECK(script.open(QIODevice::WriteOnly));
  script.write(R"(
    local function inspect(prefix, api)
      for key, value in pairs(api) do
        local name = prefix .. "." .. key
        if type(value) == "table" then inspect(name, value)
        elseif type(value) == "function" then rl.store.set(name, true) end
      end
    end
    inspect("rl", rl)
    rl.on("Loaded", function() end)
  )");
  script.close();
  Api api;
  Motion motion;
  Plugin probe(dir.path(), api, false, motion);
  CHECK(probe.error.isEmpty());
  compare("functions", functions, probe.storage.keys());

  // Exercise the copyable example with the same loader as developer mode.
  api.mode = "match";
  api.phase = "live";
  api.state = {
      {"Players", QJsonArray{QJsonObject{{"TeamNum", 0}, {"Shots", 7}}}}};
  Plugins examples(QDir("examples"), dir.filePath("settings.json"), api, motion,
                   {});
  CHECK(examples.preview("starter").isEmpty());
  auto &widget = *examples.active.front();
  CHECK(widget.visibleInMatch());
  CHECK(widget.findChild<QLabel *>("blue")->text() == "7");
  CHECK(widget.findChild<QLabel *>("orange")->text() == "0");
  auto *blue = widget.findChild<QLabel *>("blue");
  auto *orange = widget.findChild<QLabel *>("orange");
  CHECK(blue->x() < orange->x());
  widget.place({0, 0, 120, 144});
  CHECK(blue->y() < orange->y());
  CHECK(widget.updateVisibility({{"mode", "match"}, {"phase", "replay"}}));
  CHECK(!widget.visibleInMatch());
  CHECK(
      widget.deliver("TeamShotsChanged", {{"blue", 9}, {"orange", 6}}, false));
  CHECK(widget.updateVisibility({{"mode", "match"}, {"phase", "live"}}));
  CHECK(widget.visibleInMatch() && blue->text() == "9" &&
        orange->text() == "6");

  // Loading mid-match must work without waiting for the next goal.
  api.state = QJsonObject{
      {"Game",
       QJsonObject{
           {"Teams", QJsonArray{QJsonObject{{"TeamNum", 0}, {"Score", 3}},
                                QJsonObject{{"TeamNum", 1}, {"Score", 1}}}}}}};
  CHECK(examples.preview("goalgap").isEmpty());
  auto &gap = *examples.active.front();
  auto *lead = gap.findChild<QLabel *>("lead");
  auto *title = gap.findChild<QLabel *>("title");
  CHECK(lead && title && title->x() < lead->x());
  CHECK(lead->text() == "BLUE +2" && lead->property("state") == "BLUE");
  gap.place({0, 0, 128, 144});
  CHECK(title->y() < lead->y());
  auto score = [&](int blue, int orange) {
    QJsonObject totals{{"blue", blue}, {"orange", orange}};
    CHECK(gap.deliver("MatchChanged", {{"score", totals}}, false));
  };
  score(3, 3);
  CHECK(lead->text() == "TIED" && lead->property("state") == "tied");
  score(3, 4);
  CHECK(lead->text() == "ORANGE +1" && lead->property("state") == "ORANGE");
  CHECK(gap.deliver("MatchChanged", {}, false));
  CHECK(lead->text() == "—" && lead->property("state") == "waiting");

  CHECK(examples.preview("motion").isEmpty());
  auto &gallery = *examples.active.front();
  gallery.show();
  const auto presets = gallery.complete("play", "");
  CHECK(presets.size() == 12);
  CHECK(gallery.runCommand("play", "").isEmpty());
  for (const auto &name : presets.keys()) {
    if (name == "meter")
      continue;
    auto *label = gallery.findChild<QLabel *>(name);
    CHECK(label);
    auto *effect = dynamic_cast<LabelEffect *>(label->graphicsEffect());
    CHECK(effect && effect->preset == animationPreset(name));
    CHECK(gallery.runCommand("play", name).isEmpty());
    CHECK(effect->isEnabled());
    effect->step(.65);
    CHECK(!label->grab().isNull());
  }
  auto *meter = gallery.findChild<QLabel *>("meter");
  CHECK(meter && meter->property("fill").toDouble() == .2);
  motion.setProfile("competitive");
  CHECK(meter->property("fill").toDouble() == .8);
  CHECK(gallery.runCommand("play", "").isEmpty());
  CHECK(meter->property("fill").toDouble() == .2);
  CHECK(!gallery.findChild<QLabel *>("burst")->graphicsEffect()->isEnabled());
}
