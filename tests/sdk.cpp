#include "check.h"
#include "events.h"
#include "plugins.h"
#include <QApplication>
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

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QFile sdk("sdk/rloverlay.lua");
  CHECK(sdk.open(QIODevice::ReadOnly));
  QStringList events, raw, functions;
  const QRegularExpression function(R"(^function (rl[.\w]+)\()");
  const QRegularExpression literal(R"re("([\w]+)")re");
  bool rawAlias = false;
  while (!sdk.atEnd()) {
    const auto line = QString::fromUtf8(sdk.readLine());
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
