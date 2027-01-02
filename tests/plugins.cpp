#include "plugins.h"
#include "check.h"
#include "events.h"
#include "jsonfile.h"
#include "metrics.h"
#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QSemaphore>
#include <QThreadPool>
#include <QtTest/QTest>

static void testScoreboardReload() {
  QTemporaryDir tmp;
  Motion motion;
  Profile profile(":memory:");
  auto &api = profile.api;
  Events events;
  Plugins host(QDir("plugins"), tmp.filePath("plugins.json"), api, motion, {});
  auto send = [&](QString name, QJsonObject data) {
    profile.observe(name, data);
    const auto batch = events.process(api, name, data);
    if (name == "Disconnected" || name == "MatchCreated") {
      host.resetMatch();
      if (auto *p = host.find("scoreboard"))
        p->deliver("MatchReset", {}, false);
    }
    if (auto *p = host.find("scoreboard"))
      for (const auto &e : batch)
        p->deliver(e.name, e.data, false);
  };
  auto snapshot = [&](int blue, QString id = "one") {
    QJsonArray teams{QJsonObject{{"TeamNum", 0}, {"Score", blue}},
                     QJsonObject{{"TeamNum", 1}, {"Score", 0}}};
    send("UpdateState",
         {{"MatchGuid", id},
          {"Game", QJsonObject{{"TimeSeconds", 102}, {"Teams", teams}}}});
  };
  auto label = [&](QString id) {
    auto *p = host.find("scoreboard");
    CHECK(p && p->error.isEmpty());
    return p->findChild<QLabel *>(id);
  };
  snapshot(11);
  CHECK(host.load("scoreboard", true).isEmpty());
  CHECK(label("empty")->text() == "Last goal unavailable");
  // The score and clock must cover the original in-game scoreboard.
  auto *board = host.find("scoreboard");
  board->place({QPoint(), board->original.size()});
  auto opaque = [&] {
    const auto image = board->grab().toImage();
    for (int y = 5; y < 60; ++y)
      for (int x = 180; x < 496; ++x)
        if (image.pixelColor(QPoint(x, y) * image.devicePixelRatio()).alpha() != 255)
          return false;
    return true;
  };
  CHECK(opaque());
  CHECK(host.saveOpacity("scoreboard", 65).isEmpty() && !opaque());
  CHECK(host.saveOpacity("scoreboard", 100).isEmpty() && opaque());
  CHECK(host.execute("plugin.disable scoreboard") == "Disabled scoreboard");
  auto goal = [&] {
    send("GoalScored",
         {{"MatchGuid", "one"},
          {"GoalSpeed", 98},
          {"Scorer", QJsonObject{{"Name", "River"}, {"TeamNum", 0}}}});
  };
  goal();
  snapshot(12);
  CHECK(host.execute("plugin.enable scoreboard") == "Enabled scoreboard");
  auto restored = [&] {
    CHECK(label("empty")->isHidden() && !label("scorer")->isHidden());
    CHECK(label("scorer")->text() == "River" && label("speed")->text() == "98");
    CHECK(label("stamp")->text() == "1:42" && label("blue")->text() == "12");
    CHECK(!label("goal1")->isHidden() && label("goal2")->isHidden());
  };
  restored();
  auto *live = host.find("scoreboard");
  auto style = [&](QString name, QSize size) {
    CHECK(host.setOption("scoreboard", "style", name).contains("saved"));
    CHECK(host.find("scoreboard") == live && live->original.size() == size);
    CHECK(live->size() == size && label("clock")->text() == "1:42");
    CHECK(label("blue")->text() == "12");
    CHECK(label("scorer")->geometry().isEmpty() == (name != "Goal Ribbon"));
    if (auto dir = qEnvironmentVariable("TEST_STYLE_DIR"); !dir.isEmpty())
      CHECK(live->grab().save(dir + "/" + name + ".png"));
    live->place({QPoint(), size * 1.5});
    CHECK(live->rect().contains(label("clock")->geometry()));
    CHECK(!label("blue")->geometry().intersects(label("clock")->geometry()));
  };
  style("Pinstripe", {400, 100});
  style("Pit Wall", {538, 130});
  CHECK(label("teamBlue")->text() == "BLUE");
  CHECK(label("teamOrange")->text() == "ORANGE");
  style("Ticket", {468, 96});
  live->deliver("MatchChanged", {{"seconds", 705}, {"isOvertime", true}},
                false);
  CHECK(label("period")->text() == "OVERTIME");
  CHECK(label("clock")->text() == "11:45");
  live->deliver("MatchChanged", {{"seconds", 102}, {"isOvertime", false}},
                false);
  CHECK(label("period")->text() == "REGULATION");
  style("Floodlight", {536, 104});
  live->deliver("TeamShotsChanged", {{"blue", 7}, {"orange", 14}}, false);
  CHECK(label("shotsBarBlue")->width() == 95);
  CHECK(label("shotsBarOrange")->width() == 135);
  CHECK(label("orangeShots")->text() == "14");
  CHECK(host.execute("plugin.reload scoreboard") == "Reloaded scoreboard");
  live = host.find("scoreboard");
  CHECK(live->settings.value("style") == "Floodlight");
  CHECK(live->original.size() == QSize(536, 104));
  style("Goal Ribbon", {676, 131});
  restored();
  CHECK(host.execute("plugin.reload scoreboard") == "Reloaded scoreboard");
  restored();
  CHECK(host.execute("plugin.reload") == "Reloaded plugins");
  restored();
  send("Disconnected", {});
  CHECK(api.recentGoals.isEmpty());
  snapshot(12);
  restored();
  send("Disconnected", {});
  snapshot(13);
  CHECK(label("empty")->text() == "Last goal unavailable");
  CHECK(label("scorer")->isHidden() && label("goal1")->isHidden());
  for (int i = 0; i < 33; ++i)
    goal();
  CHECK(api.recentGoals.size() == 32 && !label("goal32")->isHidden());
  send("Disconnected", {});
  snapshot(13, "two");
  CHECK(api.recentGoals.isEmpty() && label("scorer")->isHidden());
  CHECK(label("empty")->text() == "Last goal unavailable");
  send("GoalScored", {{"MatchGuid", "two"}});
  CHECK(api.recentGoals.size() == 1);
  send("MatchCreated", {{"MatchGuid", "three"}});
  CHECK(api.recentGoals.isEmpty() && label("goal32")->isHidden());
  CHECK(label("empty")->text() == "No goals yet");
}

static void testBackgroundStorage() {
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto file = tmp.filePath("storage.json");
  const QDir root("plugins");
  Api api;
  Motion motion;
  auto stored = [&] {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
      return QJsonObject{};
    return QJsonDocument::fromJson(f.readAll()).object();
  };
  auto peak = [&] {
    return stored()[root.absolutePath()]
        .toObject()["velocity"]
        .toObject()["storage"]
        .toObject()["peak"]
        .toInt();
  };
  {
    Plugins host(root, file, api, motion, {});
    CHECK(host.load("velocity", true).isEmpty());
    auto *widget = host.find("velocity");
    CHECK(widget && widget->storageChanged);
    widget->storage["peak"] = 101;
    widget->storageChanged();
    CHECK(QTest::qWaitFor([&] { return peak() == 101; }, 3000));
    widget->storage["peak"] = 123;
    widget->storageChanged();
    // Shutdown must flush the latest state even before the debounce expires.
  }
  CHECK(peak() == 123);
  {
    Plugins host(root, file, api, motion, {});
    CHECK(host.load().isEmpty());
    auto *widget = host.find("velocity");
    CHECK(widget && widget->storage["peak"].toInt() == 123);
    // Hold the automatic write in the pool while a newer settings change
    // and reset are published. Neither operation should wait for the queue.
    auto *pool = QThreadPool::globalInstance();
    CHECK(pool->waitForDone(3000));
    const int threads = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    QSemaphore started, release;
    pool->start([&] {
      started.release();
      release.tryAcquire(1, 4000);
    });
    CHECK(started.tryAcquire(1, 1000));
    widget->storage["peak"] = 150;
    widget->storageChanged();
    QTest::qWait(900);
    QElapsedTimer elapsed;
    elapsed.start();
    CHECK(host.saveOpacity("velocity", 72).isEmpty());
    CHECK(peak() == 150);
    CHECK(host.resetAll());
    CHECK(elapsed.elapsed() < 1000);
    release.release();
    CHECK(pool->waitForDone(3000));
    pool->setMaxThreadCount(threads);
  }
  CHECK(stored().isEmpty());
}

static void testStartupIsolation() {
  QTemporaryDir tmp;
  QDir root(tmp.path());
  CHECK(root.mkdir("assets") && root.mkdir("broken") && root.mkdir("working"));
  for (auto id : {"broken", "working"})
    for (auto file : {"plugin.json", "style.qss", "main.lua"})
      CHECK(QFile::copy(QString("examples/starter/") + file,
                        root.filePath(QString(id) + "/" + file)));
  const auto path = tmp.filePath("saved.json");
  const QJsonObject record{{"wins", 42}};
  CHECK(saveJson(
      path, {{root.absolutePath(),
              QJsonObject{{"broken", QJsonObject{{"storage", record}}}}}}));
  const auto manifest = root.filePath("broken/plugin.json");
  QFile original(manifest);
  CHECK(original.open(QIODevice::ReadOnly));
  auto spec = QJsonDocument::fromJson(original.readAll()).object();
  original.close();
  spec["persistStorageWhen"] = "typo";
  CHECK(saveJson(manifest, spec));
  Api api;
  Motion motion;
  Plugins host(root, path, api, motion, {});
  CHECK(host.load().isEmpty() && host.find("working") && !host.find("broken"));
  CHECK(!host.installedIds().contains("assets"));
  CHECK(host.execute("plugin.list").contains("persistStorageWhen"));
  CHECK(host.saveVisibility("working", {{"match", false}}).isEmpty());
  Plugins restart(root, path, api, motion, {});
  CHECK(restart.storageFor("broken") == record);
  spec.remove("persistStorageWhen");
  CHECK(saveJson(manifest, spec));
  CHECK(host.load("broken").isEmpty() && host.find("broken"));
  CHECK(host.storageFor("broken") == record);
  CHECK(host.saveVisibility("working", {}).isEmpty());
  spec["settings"] = QJsonObject{{"show", true}};
  CHECK(saveJson(root.filePath("working/plugin.json"), spec));
  QFile script(root.filePath("working/main.lua"));
  CHECK(script.open(QIODevice::WriteOnly));
  script.write(R"(
    rl.visibleWhen(function() return rl.setting("show") end)
    rl.registerCommand("write","Write storage", function()
      rl.store.session.set("total", 3)
      rl.store.match.set("goals", 2)
      rl.store.player.set("best", 4)
    end)
    rl.registerCommand("check","Read storage", function()
      return string.format("%d %d %d", rl.store.session.get("total"),
          rl.store.match.get("goals") or -1, rl.store.player.get("best") or -1)
    end)
  )");
  script.close();
  api.mode = "match";
  api.phase = "live";
  api.player = "Steam|123|0";
  CHECK(host.load("working").isEmpty());
  CHECK(host.find("working")->visibleInMatch());
  CHECK(host.setOption("working", "show", "false").contains("saved"));
  CHECK(!host.find("working")->visibleInMatch());
  CHECK(host.execute("plugin.working.write").isEmpty());
  CHECK(host.load("working").isEmpty());
  CHECK(host.execute("plugin.working.check") == "3 2 4");
  api.player = "Steam|456|0";
  CHECK(host.execute("plugin.working.check") == "3 2 -1");
  CHECK(host.load("working", false).isEmpty());
  host.resetMatch();
  CHECK(host.load("working", true).isEmpty());
  api.player = "Steam|123|0";
  CHECK(host.execute("plugin.working.check") == "3 -1 4");
  CHECK(host.storageFor("working").size() == 1);
}

static void testVisibilityPreferences() {
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto path = tmp.filePath("plugins.json");
  const QDir root("plugins");
  Api api;
  api.mode = "match";
  api.phase = "live";
  Motion motion;
  const QJsonObject changes{{"match", false}, {"postMatch", true}};
  auto renderedOpacity = [](Plugin *plugin) {
    auto *panel = plugin->findChild<QWidget *>("panel");
    CHECK(panel);
    auto *effect = qobject_cast<QGraphicsOpacityEffect *>(panel->graphicsEffect());
    return effect ? qRound(100 * effect->opacity()) : 100;
  };
  {
    Plugins host(root, path, api, motion, {});
    CHECK(host.load("shots", true).isEmpty());
    CHECK(host.load("velocity", true).isEmpty());
    auto *v = host.find("velocity");
    CHECK(v && v->visibleInMatch());
    CHECK(host.setOption("velocity", "units", "mph").contains("saved"));
    int transitions = 0;
    host.visibilityChanged = [&] { ++transitions; };
    auto options = v->visibilityOptions();
    options.set("freeplay", true);
    CHECK(options.overrides.value("freeplay").toBool());
    options.set("freeplay", false);
    options.set("match", false);
    options.set("postMatch", true);
    CHECK(options.overrides == changes);
    CHECK(renderedOpacity(v) == 95);
    CHECK(host.saveOpacity("velocity", 62).isEmpty());
    CHECK(renderedOpacity(v) == 62);
    CHECK(!host.saveOpacity("velocity", 101).isEmpty());
    CHECK(!host.saveOpacity("velocity", 9).isEmpty());
    CHECK(host.saveVisibility("velocity", changes).isEmpty());
    CHECK(!v->visibleInMatch() && transitions == 1);
    CHECK(host.find("velocity") == v && v->settings["units"] == "mph");
    CHECK(!host.saveVisibility("velocity", {{"freePlay", true}}).isEmpty());
    CHECK(!host.saveVisibility("velocity", {{"match", "no"}}).isEmpty());
    CHECK(v->visibilityOptions().overrides == changes);
    CHECK(host.load("velocity").isEmpty());
    CHECK(!host.find("velocity")->visibleInMatch());
  }
  {
    Plugins host(root, path, api, motion, {});
    CHECK(host.load().isEmpty());
    auto *v = host.find("velocity");
    CHECK(v && !v->visibleInMatch() &&
          v->visibilityOptions().overrides == changes);
    CHECK(host.find("shots")->visibleInMatch());
    auto *score = host.find("scoreboard");
    CHECK(renderedOpacity(score) == 100 && !host.hasOpacityOverride("scoreboard"));
    CHECK(renderedOpacity(v) == 62);
    CHECK(renderedOpacity(host.makePreview("velocity", api, motion).get()) == 62);
    host.setDefaultOpacity(71);
    CHECK(renderedOpacity(host.find("shots")) == 71);
    CHECK(renderedOpacity(score) == 100 && renderedOpacity(v) == 62);
    CHECK(host.saveOpacity("scoreboard", 81).isEmpty());
    CHECK(renderedOpacity(score) == 81);
    CHECK(host.saveOpacity("scoreboard", 100).isEmpty());
    CHECK(!host.hasOpacityOverride("scoreboard") && renderedOpacity(score) == 100);
    CHECK(!score->visibleInMatch()); // The Lua rule needs a score and clock.
    CHECK(host.saveVisibility("scoreboard", {{"postMatch", true}}).isEmpty());
    score->updateVisibility({{"mode", "match"}, {"phase", "ended"}});
    CHECK(!score->visibleInMatch());
    v->updateVisibility({{"mode", "match"}, {"phase", "ended"}});
    CHECK(v->visibleInMatch());
    CHECK(host.saveVisibility("velocity", {}).isEmpty());
    CHECK(!v->visibleInMatch() && v->settings["units"] == "mph");
    CHECK(host.saveVisibility("velocity", changes).isEmpty());
    CHECK(host.resetOptions("velocity").contains("saved"));
    CHECK(!v->visibleInMatch() && v->settings == v->defaults);
    CHECK(!host.hasOpacityOverride("velocity") && renderedOpacity(v) == 71);
    CHECK(v->visibilityOptions().overrides.isEmpty());
  }
  QFile file(path);
  CHECK(file.open(QIODevice::ReadOnly));
  const auto saved = QJsonDocument::fromJson(file.readAll())
                         .object()
                         .value(root.absolutePath())
                         .toObject();
  CHECK(!saved.value("velocity").toObject().contains("visibility"));
  CHECK(saved.value("scoreboard").toObject().contains("visibility"));
  // A failed save must leave the running widget and its preferences intact.
  Plugins blocked(root, path + "/blocked.json", api, motion, {});
  CHECK(blocked.load().isEmpty());
  CHECK(!blocked.saveOpacity("scoreboard", 40).isEmpty());
  CHECK(renderedOpacity(blocked.find("scoreboard")) == 100);
  CHECK(!blocked.hasOpacityOverride("scoreboard"));
  CHECK(!blocked.saveVisibility("scoreboard", {{"match", false}}).isEmpty());
  CHECK(blocked.find("scoreboard")->visibilityOptions().enabled("match"));
  CHECK(blocked.find("scoreboard")->visibilityOptions().overrides.isEmpty());
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setApplicationVersion(RLO_VERSION);
  testBackgroundStorage();
  testStartupIsolation();
  testScoreboardReload();
  testVisibilityPreferences();
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  auto file = tmp.filePath("plugins.json");
  Motion motion;
  Profile profile(":memory:");
  auto &api = profile.api;
  {
    Plugins host(QDir("plugins"), tmp.filePath("velocity.json"), api, motion,
                 {});
    CHECK(host.catalog()["demos"].requiresPlayer);
    CHECK(!host.catalog()["velocity"].requiresPlayer);
    CHECK(host.execute("plugin.enable demos").contains("Settings → Player"));
    CHECK(host.load("velocity", true).isEmpty());
    auto *v = host.find("velocity");
    CHECK(v && v->error.isEmpty());
    auto update = [v](double speed) {
      return v->deliver("StateUpdated",
                        {{"ball", QJsonObject{{"speed", speed}}}}, false);
    };
    CHECK(update(90));
    CHECK(!update(90.1));
    CHECK(v->findChild<QLabel *>("speed")->text() == "90");
    auto *meter = v->findChild<QLabel *>("meter");
    CHECK(qFuzzyCompare(meter->property("fill").toDouble(), 90.0 / 216));
    // The fast state can change while the speed still rounds to 144.
    CHECK(update(143.9));
    CHECK(update(144));
    CHECK(v->findChild<QLabel *>("speed")->property("state") == "fast");
    CHECK(update(143.9));
    CHECK(v->findChild<QLabel *>("speed")->property("state") == "");
    CHECK(update(216));
    CHECK(meter->property("fill").toDouble() == 1.0);
    CHECK(v->resizeMode == ResizeMode::Responsive);
    auto box = [v](const char *id) {
      return v->findChild<QLabel *>(id)->geometry();
    };
    for (QSize size : {QSize(162, 288), QSize(218, 142), QSize(324, 96)}) {
      v->place(QRect(QPoint(), size));
      CHECK(v->size() == size);
      CHECK(box("track") == box("meter") && box("meter") == box("ticks"));
      CHECK(box("target").width() == box("target").height());
      CHECK(qAbs(box("ball").width() * .95 - box("ball").height()) < 1);
      CHECK(v->findChild<QLabel *>("speed")->text() == "216");
      if (size.height() > size.width()) {
        CHECK(box("ball").bottom() < box("speed").top());
        CHECK(box("peak").bottom() < box("goal").top());
      } else if (size.width() == 218) {
        CHECK(box("speed").bottom() < box("peak").top());
        CHECK(box("peak").top() == box("goal").top());
      } else {
        CHECK(box("peak").left() > box("speed").right());
      }
    }
    CHECK(update(0));
    CHECK(v->findChild<QLabel *>("speed")->text() == "0");
    CHECK(v->deliver("StateUpdated", {{"ball", QJsonObject{}}}, false));
    CHECK(v->findChild<QLabel *>("speed")->text() == "—");
    CHECK(!v->deliver("GoalScored", {{"ball", QJsonObject{{"speed", -20}}}},
                      false));
    CHECK(
        !v->deliver("BallHit", {{"ball", QJsonObject{{"speed", 230}}}}, false));
    CHECK(v->deliver("GoalScored", {{"ball", QJsonObject{{"speed", 90}}}},
                     false));
    CHECK(v->findChild<QLabel *>("goal")->text() == "90");
    CHECK(v->findChild<QLabel *>("peak")->text() == "216");
    CHECK(v->deliver("MatchReset", {}, false));
    CHECK(v->findChild<QLabel *>("peak")->text() == "—");
  }
  api.player = "Steam|123|0";
  QJsonObject me{{"PrimaryId", api.player}, {"TeamNum", 0}};
  QJsonObject rival{
      {"PrimaryId", "Epic|456|0"}, {"TeamNum", 1}, {"Name", "River"}};
  QJsonObject state{{"MatchGuid", "one"}, {"Players", QJsonArray{me, rival}}};
  profile.observe("UpdateState", state);
  {
    QJsonValue initial;
    CHECK(!PluginOption{}.read(
        QJsonObject{{"default", 3}, {"min", 4}, {"max", 8}}, initial));
    CHECK(
        !PluginOption{}.read(QJsonObject{{"default", 1}, {"max", 8}}, initial));
    CHECK(!PluginOption{}.read(
        QJsonObject{{"default", "A"}, {"choices", QJsonArray{"B"}}}, initial));
    CHECK(!PluginOption{}.read(
        QJsonObject{{"default", "red"}, {"type", "color"}}, initial));
    const auto path = tmp.filePath("options.json");
    Plugins host(QDir("plugins"), path, api, motion, {});
    CHECK(host.load("session", true).isEmpty());
    auto *widget = host.find("session");
    CHECK(widget && widget->settings["winColor"] == "#85efd5");
    CHECK(host.arguments({"plugin.set", "session", "summary"})
              .contains("Games played"));
    const auto original = widget->settings;
    for (const auto *args :
         {"summary Other", "recentGames 0", "recentGames 1.5", "recentGames 9",
          "winColor #123456;", "winColor invalid"}) {
      CHECK(!host.execute(QString("plugin.set session ") + args)
                 .startsWith("Settings saved"));
      CHECK(widget->settings == original);
    }
    CHECK(host.execute("plugin.set session summary Games played")
              .startsWith("Settings saved"));
    CHECK(host.execute("plugin.set session winColor #cdef01")
              .startsWith("Settings saved"));
    CHECK(host.load("session").isEmpty());
    widget = host.find("session");
    CHECK(widget->settings["summary"] == "Games played");
    widget->place({0, 0, 648, 240});
    CHECK(widget->findChild<QWidget *>("panel")->styleSheet().contains(
        "#cdef01"));
    CHECK(host.resetOptions("session").startsWith("Settings saved"));
    CHECK(widget->settings == original);
    Plugin stale(
        "plugins/session", api, false, motion,
        {{"enabled", true},
         {"settings", QJsonObject{{"recentGames", 90}, {"winColor", "bad"}}}});
    CHECK(stale.settings == original);
  }
  {
    const auto path = tmp.filePath("session.json");
    const auto root = QDir("plugins").absolutePath();
    QJsonObject old{{"enabled", true},
                    {"storage", QJsonObject{{api.player, "Wold\n"}}}};
    CHECK(saveJson(path, {{root, QJsonObject{{"session", old}}}}));
    {
      Plugins host(QDir("plugins"), path, api, motion, {});
      CHECK(host.load().isEmpty());
      CHECK(host.storageFor("session").isEmpty());
      host.find("session")->deliver("MatchResult",
                                    {{"matchId", "one"}, {"won", true}}, false);
      CHECK(host.load("session").isEmpty());
      CHECK(host.storageFor("session").value(api.player + "/results") ==
            "Wone\n");
      CHECK(host.load("session", false).isEmpty());
      CHECK(host.load("session", true).isEmpty());
      CHECK(host.storageFor("session").value(api.player + "/results") ==
            "Wone\n");
      CHECK(host.setOption("session", "keepResults", "true")
                .startsWith("Settings saved"));
    }
    {
      Plugins host(QDir("plugins"), path, api, motion, {});
      CHECK(host.load().isEmpty());
      CHECK(host.find("session")->findChild<QLabel *>("wins")->text() == "1");
      CHECK(host.setOption("session", "keepResults", "false")
                .startsWith("Settings saved"));
      CHECK(host.storageFor("session").value(api.player + "/results") ==
            "Wone\n");
      CHECK(host.load("rivals", {}, true).isEmpty());
    }
    Plugins restarted(QDir("plugins"), path, api, motion, {});
    CHECK(restarted.load().isEmpty());
    CHECK(restarted.find("session")->findChild<QLabel *>("wins")->text() ==
          "0");
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty());
    CHECK(m.active.size() == 1 && m.find("scoreboard") &&
          m.commands().isEmpty());
    CHECK(m.execute("plugin.enable shots") == "Enabled shots");
    auto *original = m.active.front().get();
    api.mode = "match";
    api.phase = "paused";
    api.onTeam = true;
    CHECK(m.execute("plugin.enable rivals") == "Enabled rivals");
    CHECK(m.commands().contains("plugin.rivals.list"));
    CHECK(m.arguments({"plugin.rivals.note"}).contains(""));
    CHECK(
        m.execute("plugin.rivals.list").contains("River (0 previous matches)"));
    CHECK(m.arguments({"plugin.rivals.note"})["1"] == "River");
    CHECK(m.arguments({"plugin.rivals.note", "1"}).contains("-"));
    CHECK(m.execute("plugin.rivals.note 1 Fast kickoffs") == "Note updated");
    CHECK(m.arguments({"plugin.data"})["rivals"] == "1 saved key");
    auto *rivals = m.find("rivals");
    CHECK(rivals->confirmation("note", "1 -").contains("Clear"));
    CHECK(rivals->confirmation("note", "1 updated").isEmpty());
    int visibilityChanges = 0;
    m.visibilityChanged = [&] { ++visibilityChanges; };
    CHECK(rivals->visibleInMatch());
    CHECK(m.execute("plugin.set rivals returningOnly true")
              .startsWith("Settings saved"));
    CHECK(!rivals->visibleInMatch() && visibilityChanges == 1);
    api.opponents.insert("Epic|456|0", 1);
    rivals->deliver("RosterChanged", {}, false);
    CHECK(rivals->visibleInMatch());
    CHECK(rivals->findChild<QLabel *>("name1")->text() == "River");
    api.opponents.insert("Epic|456|0", 0);
    rivals->deliver("RosterChanged", {}, false);
    CHECK(!rivals->visibleInMatch());
    CHECK(m.setOption("rivals", "returningOnly", "false")
              .startsWith("Settings saved"));
    CHECK(rivals->visibleInMatch() && visibilityChanges == 2);
    CHECK(m.setOption("rivals", "returningOnly", "true")
              .startsWith("Settings saved"));
    api.mode = "unknown";
    api.phase = "none";
    {
      Api sample;
      auto preview = m.makePreview("rivals", sample, motion);
      CHECK(preview->findChild<QLabel *>("name3")->text().isEmpty());
      CHECK(preview->settings["returningOnly"].toBool());
      CHECK(preview->storage.isEmpty());
      sample.player = "Steam|123|0";
      auto demo = m.makePreview("demos", sample, motion);
      CHECK(demo->findChild<QLabel *>("combo")->text() == "×8");
      CHECK(!demo->storage.isEmpty());
      CHECK(m.storageFor("demos").isEmpty() && !m.find("demos"));
    }
    CHECK(m.execute("plugin.set rivals returningOnly 1") ==
          "Expected true or false");
    CHECK(m.execute("plugin.reload rivals") == "Reloaded rivals");
    CHECK(m.active.front().get() == original);
    CHECK(m.execute("plugin.rivals.list").contains("Fast kickoffs"));
    CHECK(m.execute("plugin.disable rivals") == "Disabled rivals");
    CHECK(m.active.size() == 2 && !m.commands().contains("plugin.rivals.list"));
    CHECK(m.execute("plugin.enable ../scoreboard").startsWith("Unknown"));
  }
  {
    state["MatchGuid"] = "two";
    profile.observe("UpdateState", state);
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 2);
    CHECK(m.execute("plugin.enable rivals") == "Enabled rivals");
    CHECK(m.execute("plugin.settings rivals").contains("returningOnly = true"));
    CHECK(m.execute("plugin.rivals.list")
              .contains("River (1 previous match) — Fast kickoffs"));
    auto *widget = m.active.back().get();
    CHECK(widget->findChild<QLabel *>("note1")->text() == "Fast kickoffs");
    CHECK(m.execute("plugin.set rivals showNotes false")
              .startsWith("Settings saved"));
    CHECK(widget->findChild<QLabel *>("note1")->text().isEmpty());
    m.execute("plugin.reset rivals");
    CHECK(widget->findChild<QLabel *>("count1")->text() == "YOU");
    CHECK(widget->findChild<QLabel *>("note2")->text() == "Fast kickoffs");
    CHECK(m.execute("plugin.rivals.note 1 -") == "Note cleared");
    CHECK(widget->findChild<QLabel *>("note2")->text().isEmpty());
    CHECK(m.execute("plugin.rivals.note").startsWith("Run plugin.rivals.list"));
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 3);
    CHECK(!m.execute("plugin.rivals.list").contains("Fast kickoffs"));
    CHECK(m.execute("plugin.rivals.note 1 Defends").contains("updated"));
    CHECK(m.execute("plugin.data rivals").contains("1 saved"));
    CHECK(m.execute("plugin.rivals.reset notes").contains("Cleared 1"));
    CHECK(!m.execute("plugin.rivals.list").contains("Defends"));
    CHECK(m.execute("plugin.rivals.note 1 Another").contains("updated"));
    CHECK(m.execute("plugin.set rivals showNotes false").contains("saved"));
    CHECK(m.execute("plugin.data.reset rivals").startsWith("Cleared"));
    CHECK(m.execute("plugin.settings rivals").contains("showNotes = false"));
    CHECK(!m.execute("plugin.rivals.list").contains("Another"));
    CHECK(m.execute("plugin.rivals.note 1 Again").contains("updated"));
    m.execute("plugin.disable rivals");
    CHECK(m.execute("plugin.data rivals").contains("1 saved"));
    CHECK(m.execute("plugin.data.reset rivals").startsWith("Cleared"));
    CHECK(!m.commands().contains("plugin.rivals.list"));
    CHECK(m.execute("plugin.data rivals").contains("0 saved"));
    CHECK(m.execute("plugin.data.reset rivals extra").startsWith("Usage"));
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 2);
    CHECK(m.execute("plugin.enable rivals") == "Enabled rivals");
    CHECK(!m.execute("plugin.rivals.list").contains("Again"));
    CHECK(m.execute("plugin.settings rivals").contains("showNotes = false"));
    CHECK(m.execute("plugin.rivals.note 1 Test").contains("updated"));
    CHECK(m.resetAll());
    CHECK(m.active.empty());
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 1 && m.find("scoreboard"));
    CHECK(m.execute("plugin.data rivals").contains("0 saved"));
  }

  {
    api.phase = "live";
    Plugin demos("plugins/demos", api, false, motion, {{"enabled", true}});
    CHECK(demos.resetButton("best") == "Reset best combo");
    CHECK(demos.resetButton("all") == "Reset all demo stats");
    CHECK(demos.complete("reset", "").value("best").startsWith("Clear"));
    CHECK(demos.error.isEmpty());
    auto label = [&](QString name) { return demos.findChild<QLabel *>(name); };
    auto tick = [&](int seconds, QString phase = "live",
                    bool overtime = false) {
      demos.deliver("MatchChanged",
                    {{"matchId", "test"},
                     {"phase", phase},
                     {"seconds", seconds},
                     {"isOvertime", overtime}},
                    false);
    };
    auto hit = [&](bool mine, bool self = false) {
      demos.deliver("PlayerDemolished",
                    {{"matchId", "test"},
                     {"attacker", QJsonObject{{"isMe", mine}}},
                     {"victim", QJsonObject{{"name", "River"},
                                            {"id", "Epic|456|0"},
                                            {"isMe", self}}}},
                    false);
    };
    tick(150);
    hit(false);
    hit(true, true);
    CHECK(label("total")->text() == "0");
    demos.place({0, 0, 972, 54});
    CHECK(label("last")->size().isEmpty());
    CHECK(qAbs(label("best")->geometry().center().y() -
               demos.rect().center().y()) <= 1);
    demos.place({0, 0, 162, 324});
    const auto idleBest = label("best")->y();
    const auto rail = label("rail")->geometry();
    const auto comboBox = label("combo")->geometry();
    CHECK(demos.runCommand("stats", "").startsWith("0 demolitions   Best ×0"));
    hit(true);
    CHECK(demos.runCommand("stats", "").startsWith("1 demolition   Best ×1"));
    demos.grab();
    CHECK(label("last")->text() == "River");
    CHECK(label("best")->y() < idleBest);
    CHECK(label("rail")->geometry() == rail);
    CHECK(label("combo")->geometry() == comboBox);
    demos.place(demos.original);
    tick(140);
    CHECK(label("meter")->height() == 42);
    demos.place(QRect(0, 0, 162, 324));
    CHECK(label("meter")->width() * 2 == label("rail")->width());
    CHECK(label("meter")->height() == label("rail")->height());
    CHECK(label("skull")->width() >= 100);
    CHECK(label("skull")->geometry().center().x() == demos.rect().center().x());
    demos.place(QRect(0, 0, 648, 216));
    CHECK(label("meter")->height() == 84);
    tick(120, "replay");
    tick(110, "countdown");
    tick(100, "paused");
    CHECK(label("meter")->height() == 84);
    tick(91);
    hit(true);
    CHECK(label("rank")->text() == "DOUBLE TAP");
    for (int i = 0; i < 3; ++i)
      hit(true);
    CHECK(label("combo")->property("state") == "flare");
    CHECK(label("rank")->text() == "UNREAL");
    tick(0, "live", true);
    tick(19, "live", true);
    CHECK(label("meter")->height() > 0 && label("rank")->text() == "UNREAL");
    tick(20, "live", true);
    CHECK(label("meter")->height() == 0 && label("rank")->text() == "READY");
    CHECK(label("combo")->text() == "×0" && label("total")->text() == "5");
    tick(20, "replay", true);
    tick(20, "countdown", true);
    tick(21, "live", true);
    CHECK(label("rank")->text() == "READY");
    hit(true);
    CHECK(label("combo")->text() == "×1");
    CHECK(demos.runCommand("stats", "").contains("6 demolitions   Best ×5"));
    tick(41, "live", true);
    CHECK(label("rank")->text() == "READY");
    hit(true);
    CHECK(label("combo")->text() == "×1" &&
          label("rank")->text() == "IGNITION");
    const QStringList titles{
        "DOUBLE TAP",   "TRIFECTA",         "RAMPAGE",  "UNREAL",
        "NO MERCY",     "FORFEIT INCOMING", "MASSACRE", "ROAD RAGE",
        "BLACKLISTED",  "MENACE",           "TOXIC",    "BAD OMEN",
        "NEMESIS",      "VENDETTA",         "UNHINGED", "CALAMITY",
        "ANNIHILATION", "EXTINCTION",       "WAR CRIME"};
    demos.show();
    QSet<QString> lateStages;
    for (const auto &title : titles) {
      if (title == "WAR CRIME") {
        demos.deliver("PlayerDemolished",
                      {{"matchId", "test"},
                       {"attacker", QJsonObject{{"isMe", true}}},
                       {"victim", QJsonObject{{"name", "River"}}}},
                      true);
        auto *effect =
            dynamic_cast<LabelEffect *>(label("combo")->graphicsEffect());
        CHECK(effect && effect->preset == Preset::Shockwave &&
              effect->isEnabled());
        auto *skull =
            dynamic_cast<LabelEffect *>(label("skull")->graphicsEffect());
        CHECK(skull && skull->preset == Preset::Shake && skull->isEnabled());
        CHECK(!demos.grab().isNull());
      } else
        hit(true);
      CHECK(label("rank")->text() == title);
      CHECK(label("finale")->isVisible() == (title == "WAR CRIME"));
      if (title == "BLACKLISTED" || !lateStages.isEmpty())
        lateStages.insert(label("combo")->property("state").toString());
    }
    CHECK(lateStages.size() == 11 && label("combo")->text() == "×20");
    const QString longName = "RocketLeagueChampion_ReallyLongName_123456789";
    demos.deliver("PlayerDemolished",
                  {{"matchId", "test"},
                   {"attacker", QJsonObject{{"isMe", true}}},
                   {"victim", QJsonObject{{"name", longName}}}},
                  false);
    CHECK(label("rank")->text() == "WAR CRIME");
    CHECK(label("last")->text().endsWith("…"));
    CHECK(label("last")->fontMetrics().horizontalAdvance(
              label("last")->text()) <= label("last")->width());
    auto largeText = label("last")->text();
    demos.place(QRect(0, 0, 972, 54));
    CHECK(label("combo")->geometry().right() < label("rank")->x());
    CHECK(label("rank")->text() == "WAR CRIME");
    CHECK(label("finale")->geometry() == demos.rect());
    CHECK(label("last")->text().endsWith("…"));
    CHECK(label("last")->geometry().right() < label("rail")->x());
    demos.place(QRect(0, 0, 162, 324));
    CHECK(label("last")->text().endsWith("…"));
    CHECK(label("finale")->y() > label("last")->geometry().bottom());
    CHECK(label("rank")->y() > label("combo")->geometry().bottom());
    demos.place(demos.original);
    CHECK(label("last")->text().endsWith("…"));
    CHECK(label("last")->text() == label("last")->fontMetrics().elidedText(
                                       longName, Qt::ElideRight, 125));
    demos.place(QRect(0, 0, 648, 216));
    CHECK(label("last")->font().pixelSize() == 24);
    CHECK(label("last")->text() == largeText);
    demos.show();
    auto liveClock = [&](int seconds) {
      demos.deliver("MatchChanged",
                    {{"matchId", "test"},
                     {"phase", "live"},
                     {"seconds", seconds},
                     {"isOvertime", true}},
                    true);
    };
    liveClock(42);
    CHECK(QTest::qWaitFor([&] { return label("meter")->height() < 168; }, 500));
    CHECK(QTest::qWaitFor([&] { return label("meter")->height() < 159; }, 500));
    const int frozen = label("meter")->height();
    demos.deliver("MatchPhaseChanged", {{"phase", "paused"}}, true);
    QTest::qWait(180);
    CHECK(label("meter")->height() == frozen);
    demos.deliver("MatchPhaseChanged", {{"phase", "replay"}}, true);
    tick(75, "replay", true);
    demos.deliver("MatchPhaseChanged", {{"phase", "unknown"}}, true);
    QTest::qWait(180);
    CHECK(label("meter")->height() == frozen);
    demos.deliver("MatchPhaseChanged", {{"phase", "countdown"}}, true);
    tick(42, "countdown", true);
    demos.deliver("MatchPhaseChanged", {{"phase", "live"}}, true);
    liveClock(42);
    QTest::qWait(180);
    CHECK(label("meter")->height() == frozen);
    liveClock(43);
    CHECK(label("meter")->height() <= frozen);
    CHECK(QTest::qWaitFor([&] { return label("meter")->height() < frozen; },
                          500));
    CHECK(label("combo")->text() == "×21");
    demos.deliver("MatchReset", {}, false);
    CHECK(label("total")->text() == "0");
    CHECK(label("last")->text().isEmpty() && label("finale")->isHidden());
    CHECK(demos.error.isEmpty());
    const auto prefix = api.player + "/";
    const auto lifetime = demos.storage.value(prefix + "total").toInt();
    CHECK(lifetime > 0 && demos.storage.value(prefix + "best").toInt() == 21);
    demos.storage["Steam|987|0/best"] = 17;
    CHECK(demos.runCommand("reset", "best").contains("cleared"));
    CHECK(label("best")->text() == "BEST   ×0");
    CHECK(demos.storage.value(prefix + "total").toInt() == lifetime);
    hit(true);
    CHECK(demos.runCommand("reset", "total").contains("cleared"));
    CHECK(demos.storage.value(prefix + "best").toInt() == 1);
    CHECK(!demos.storage.contains(prefix + "total"));
    CHECK(demos.storage.contains(prefix + "rival/Epic|456|0"));
    CHECK(demos.runCommand("reset", "all").contains("cleared"));
    CHECK(demos.storage.size() == 1 &&
          demos.storage["Steam|987|0/best"].toInt() == 17);
    CHECK(label("total")->text() == "0");

    Plugin session("plugins/session", api, false, motion, {{"enabled", true}});
    CHECK(session.complete("preview", "").contains("off"));
    CHECK(session.complete("preview", "WW").isEmpty());
    CHECK(session.complete("reset", "").isEmpty());
    CHECK(session.resetButton("") == "Reset session");
    CHECK(session.error.isEmpty());
    session.show();
    auto field = [&](QString id) { return session.findChild<QLabel *>(id); };
    auto outcome = [&](int n, bool win) {
      session.deliver("MatchResult",
                      {{"matchId", QString::number(n)}, {"won", win}}, true);
    };
    outcome(1, true);
    outcome(1, false);
    CHECK(field("wins")->text() == "1" && field("losses")->text() == "0");
    CHECK(field("r8")->text() == "W" && field("r7")->text().isEmpty());
    auto saved = session.storage;
    api.spectating = true;
    outcome(2, false);
    CHECK(session.storage == saved && field("losses")->text() == "0");
    api.spectating = false;
    CHECK(session.runCommand("preview", "WLWWWWW").startsWith("Preview"));
    CHECK(field("heading")->text() == "PREVIEW" && field("storm")->isVisible());
    CHECK(field("rate")->text() == "86%" &&
          field("best")->text() == "BEST   5");
    CHECK(session.runCommand("preview", "invalid").startsWith("Use "));
    CHECK(session.storage == saved);
    session.runCommand("preview", "off");
    CHECK(field("heading")->text() == "SESSION" &&
          field("wins")->text() == "1");
    for (int n = 2; n <= 10; ++n) {
      outcome(n, true);
      QString stage = n >= 10  ? "crown"
                      : n >= 7 ? "flame"
                      : n >= 5 ? "storm"
                      : n >= 3 ? "wings"
                               : "shield";
      CHECK(field(stage)->isVisible());
      CHECK(field("streak")->text() == QString::number(n));
    }
    CHECK(field("r1")->text() == "W");
    session.runCommand("preview", "LL");
    outcome(11, false);
    CHECK(field("heading")->text() == "SESSION");
    CHECK(field("r8")->text() == "L" && field("r7")->text() == "W");
    CHECK(field("rate")->text() == "91%" &&
          field("best")->text() == "BEST   10");
    CHECK(field("shield")->isVisible() && field("crown")->isHidden());
    CHECK(field("caption")->text() == "LOSS STREAK");
    auto originalId = api.player;
    api.player = "Steam|888|0";
    session.deliver("IdentityChanged", {}, false);
    CHECK(field("wins")->text() == "0" &&
          field("caption")->text() == "NO STREAK");
    api.player = originalId;
    session.deliver("IdentityChanged", {}, false);
    CHECK(field("wins")->text() == "10" && field("losses")->text() == "1");
    CHECK(session.runCommand("reset", "") == "Session reset");
    CHECK(field("wins")->text() == "0" && field("losses")->text() == "0");
    CHECK(session.storage.isEmpty());
  }

  // Reopen the real plugin file as a new host would after a process restart.
  {
    const auto path = tmp.filePath("resume.json");
    Api game;
    game.player = "Steam|123|0";
    game.mode = "match";
    game.phase = "live";
    auto state = [&](QString id, int seconds, int speed,
                     bool overtime = false) {
      game.state = {
          {"MatchGuid", id},
          {"Game", QJsonObject{{"TimeSeconds", seconds},
                               {"bOvertime", overtime},
                               {"Ball", QJsonObject{{"Speed", speed}}}}}};
    };
    state("first", 12, 157);
    {
      Plugins host(QDir("plugins"), path, game, motion, {});
      CHECK(host.load("velocity", true).isEmpty());
      CHECK(host.load("demos", true).isEmpty());
      host.find("velocity")
          ->deliver("GoalScored", {{"ball", QJsonObject{{"speed", 92}}}},
                    false);
      for (int n = 0; n < 2; ++n)
        host.find("demos")->deliver(
            "PlayerDemolished",
            {{"matchId", "first"},
             {"attacker", QJsonObject{{"isMe", true}}},
             {"victim", QJsonObject{{"name", "River"}}}},
            false);
    }
    auto check = [&](QString peak, QString goal, QString total, QString combo,
                     double fill) {
      Plugins host(QDir("plugins"), path, game, motion, {});
      CHECK(host.load().isEmpty());
      auto *velocity = host.find("velocity");
      auto *demos = host.find("demos");
      CHECK(velocity && demos);
      CHECK(velocity->findChild<QLabel *>("peak")->text() == peak);
      CHECK(velocity->findChild<QLabel *>("goal")->text() == goal);
      CHECK(demos->findChild<QLabel *>("total")->text() == total);
      CHECK(demos->findChild<QLabel *>("combo")->text() == combo);
      CHECK(demos->findChild<QLabel *>("last")->text() ==
            (total == "2" ? "River" : ""));
      CHECK(
          qAbs(
              demos->findChild<QLabel *>("meter")->property("fill").toDouble() -
              fill) < 0.001);
    };
    state("first", 7, 34);
    check("157", "92", "2", "×2", 0.75);
    game.player = "Steam|987|0";
    check("157", "92", "0", "×0", 0);
    game.player = "Steam|123|0";
    state("first", 3, 48, true);
    check("157", "92", "2", "×2", 0.25);
    state("first", 8, 48, true);
    check("157", "92", "2", "×0", 0);
    {
      Api restart;
      Plugins host(QDir("plugins"), path, restart, motion, {});
      CHECK(host.load().isEmpty());
      auto *velocity = host.find("velocity");
      restart.phase = "ended";
      for (bool replay : {true, false, true}) {
        restart.state = {
            {"MatchGuid", "first"},
            {"Game", QJsonObject{{"bReplay", replay},
                                 {"Ball", QJsonObject{{"Speed", 192}}}}}};
        velocity->deliver("StateUpdated",
                          Events{}.updates(restart).first().data, false);
        CHECK(velocity->findChild<QLabel *>("speed")->text() == "—");
        CHECK(velocity->findChild<QLabel *>("peak")->text() == "157");
        CHECK(velocity->findChild<QLabel *>("goal")->text() == "92");
      }
    }
    state("", 7, 25);
    check("25", "—", "0", "×0", 0);
    state("second", 300, 0);
    check("0", "—", "0", "×0", 0);
  }

  QDir root(tmp.filePath("scripts"));
  auto write = [&](QString name, QByteArray content) {
    QFile f(root.filePath(name));
    CHECK(f.open(QIODevice::WriteOnly) && f.write(content) == content.size());
  };
  for (QString id : {"alpha", "beta"}) {
    CHECK(root.mkpath(id));
    write(id + "/style.qss", "QLabel { padding: 0px 2px; }");
    write(
        id + "/plugin.json",
        R"({"api":1,"width":120,"height":30,"settings":{"count":1,"name":"test"},"labels":[{"id":"title","w":120,"h":30,"visible":false}]})");
    write(id + "/main.lua", R"(
      rl.registerCommand("reset","Clear records",function() end)
      rl.registerCommand("impact","Animate label",function()
        return {title={text="Impact",visible=true,animation="shockwave"}}
      end)
      rl.registerCommand("write","Record text",function(args)
        rl.store.set("value",args)
        rl.store.set("count",rl.setting("count"))
        rl.store.set("flag",false)
        return {title=args}
      end)
      rl.registerCommand("read","Read text",function()
        return rl.store.get("value") or "empty"
      end)
      rl.registerCommand("check","Check values",function()
        assert(rl.store.get("count")==3 and rl.store.get("flag")==false)
        return rl.setting("name")
      end)
    )");
  }
  Plugins m(root, file, api, motion, {});
  CHECK(m.load().isEmpty());
  {
    auto &widget = *m.active.front();
    CHECK(widget.resetButton("") == "Reset");
    CHECK(widget.findChild<QLabel *>("title")->isHidden());
    auto *panel = widget.findChild<QWidget *>("panel");
    const auto original = panel->styleSheet();
    widget.place({0, 0, 240, 60});
    CHECK(panel->styleSheet().contains("0px 4px"));
    widget.place(widget.original);
    CHECK(panel->styleSheet() == original);
    widget.show();
    widget.runCommand("impact", "");
    auto *title = widget.findChild<QLabel *>("title");
    CHECK(title->isVisible());
    auto *effect = dynamic_cast<LabelEffect *>(title->graphicsEffect());
    CHECK(effect && effect->preset == Preset::Shockwave);
  }
  CHECK(m.execute("plugin.disable ..") == "Unknown plugin: ..");
  CHECK(m.execute("plugin.set alpha count nan") == "Expected a number");
  m.execute("plugin.set alpha count 3");
  m.execute("plugin.set alpha name new name");
  CHECK(!m.commands().contains("alpha.write"));
  m.execute("alpha.write ignored");
  CHECK(m.execute("plugin.alpha.read") == "empty");
  m.execute("plugin.alpha.write hello");
  CHECK(m.active.front()->findChild<QLabel *>("title")->text() == "hello");
  CHECK(m.execute("plugin.beta.read") == "empty");
  CHECK(m.execute("plugin.reset alpha extra") == "Usage: plugin.reset <id>");
  CHECK(m.execute("plugin.alpha.check") == "new name");

  Metrics metrics(false);
  metrics.beginDispatch("UpdateState");
  metrics.finishWarmup(m);
  auto alphaStats = [&] {
    return metrics.report(m)["plugins"].toObject()["alpha"].toObject();
  };
  CHECK(alphaStats()["updates"].toInt() == 0);
  metrics.delivered(*m.active.front(), metrics.now());
  CHECK(alphaStats()["delivery"].toObject()["samples"].toInt() == 1);
  CHECK(m.execute("plugin.reload alpha") == "Reloaded alpha");
  CHECK(alphaStats()["updates"].toInt() == 0);
  CHECK(alphaStats()["delivery"].toObject()["samples"].toInt() == 0);
  metrics.beginDispatch("UpdateState");
  metrics.beginDispatch("Disconnected");
  const auto report = metrics.report(m);
  CHECK(report["ticks"].toInt() == 1 && report["disconnects"].toInt() == 1);
  CHECK(m.execute("plugin.alpha.check") == "new name");
  CHECK(m.execute("plugin.alpha.read") == "hello");
  write("alpha/main.lua", "rl.store.set('value','bad')\nerror('broken')");
  CHECK(m.execute("plugin.reload alpha").contains("broken"));
  CHECK(m.execute("plugin.reload").contains("broken"));
  CHECK(m.execute("plugin.alpha.read") == "hello");
  CHECK(m.execute("plugin.disable alpha") == "Disabled alpha");
  CHECK(m.load().isEmpty());
  CHECK(m.execute("plugin.enable alpha").contains("broken"));
  CHECK(!m.commands().contains("plugin.alpha.read"));
}
