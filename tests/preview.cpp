#include "check.h"
#include "console.h"
#include "events.h"
#include "focus.h"
#include "platform.h"
#include "plugin.h"
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QTest>

// Link the real application entry point without touching desktop shortcuts.
void Focus::watch(QObject &, Gate &) {
  qFatal("Developer mode watched the game");
}
ShortcutSwitch registerKeys(QObject &, const Bindings &,
                            std::function<void(int)>) {
  qFatal("Shortcuts should be disabled");
  return {};
}

static void testPreview() {
  auto *dir = new QTemporaryDir;
  CHECK(dir->isValid());
  for (auto id :
       {"scoreboard", "shots", "demos", "session", "rivals", "velocity"}) {
    QDir src(QString("plugins/") + id);
    CHECK(QDir().mkpath(dir->filePath(src.path())));
    for (const auto &name : src.entryList(QDir::Files))
      CHECK(QFile::copy(src.filePath(name), dir->filePath(src.filePath(name))));
  }
  QDir gallery("examples/motion");
  CHECK(QDir().mkpath(dir->filePath("plugins/motion")));
  for (const auto &name : gallery.entryList(QDir::Files))
    CHECK(QFile::copy(gallery.filePath(name),
                      dir->filePath("plugins/motion/" + name)));
  auto cwd = QDir::currentPath();
  CHECK(QDir::setCurrent(dir->path()));
  QObject::connect(qApp, &QCoreApplication::aboutToQuit, [dir, cwd] {
    QDir::setCurrent(cwd);
    delete dir;
  });
  QTimer::singleShot(0, qApp, [] {
    Console *console = nullptr;
    for (auto *w : QApplication::topLevelWidgets())
      if (auto *c = dynamic_cast<Console *>(w))
        console = c;
    CHECK(console && console->isVisible());
    auto *input = console->findChild<QLineEdit *>("command");
    auto *log = console->findChild<QPlainTextEdit *>("log");
    auto enter = [input](QString cmd) {
      input->setText(cmd);
      QTest::keyClick(input, Qt::Key_Return);
    };
    auto widget = []() -> Plugin * {
      Plugin *result = nullptr;
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *p = dynamic_cast<Plugin *>(w)) {
          CHECK(!result);
          result = p;
        }
      return result;
    };
    auto text = [&](const char *label) {
      CHECK(widget() && widget()->findChild<QLabel *>(label));
      return widget()->findChild<QLabel *>(label)->text();
    };
    CHECK(!widget());
    CHECK(log->toPlainText().contains(
        "Type plugin.preview and press Tab to choose a widget."));
    CHECK(!log->toPlainText().contains("Developer mode"));
    enter("game.info");
    CHECK(log->toPlainText().contains("No current snapshot"));
    enter("events.watch MatchCreated");
    enter("events.emit MatchCreated");
    CHECK(log->toPlainText().contains("MatchCreated {"));
    enter("events.stop");
    enter("events.emit MatchInitialized");
    CHECK(log->toPlainText().count("MatchInitialized") == 1); // Command only.
    enter("events.emit RoundStarted");
    enter("events.emit RoundStarted");
    enter(R"(events.emit UpdateState {"MatchGuid":"private-guid","Players":[)"
          R"({"TeamNum":0,"Name":"PrivateName","PrimaryId":"Steam|321|0"},)"
          R"({"TeamNum":1,"bBot":true},{"TeamNum":255,"bBot":false}],)"
          R"("Game":{"Arena":"Stadium_P","TimeSeconds":0,"PlaylistId":0,)"
          R"("bReplay":false,"Teams":[{"TeamNum":1,"Score":0}]}})");
    enter("clear");
    enter("game.info");
    const auto info = log->toPlainText().simplified();
    CHECK(info.contains(
        "Start events MatchCreated, MatchInitialized, RoundStarted"));
    CHECK(info.count("RoundStarted") == 1);
    CHECK(info.contains("PlaylistId 0 MatchGuid present Arena Stadium_P"));
    CHECK(info.contains("3 total, 1 blue, 1 orange, 1 other"));
    CHECK(info.contains("bBot 1 true, 1 false, 1 unknown"));
    CHECK(info.contains("Team 1 = 0"));
    CHECK(info.contains("TimeSeconds 0 bOvertime missing bReplay false"));
    CHECK(!info.contains("PrivateName") && !info.contains("Steam|321|0") &&
          !info.contains("private-guid"));
    enter("events.emit MatchDestroyed");
    enter("clear");
    enter("events.list all");
    for (const auto &name : Events::names())
      CHECK(log->toPlainText().contains(name));
    enter("boost.info start");
    auto boostTick = [&](int value, bool replay = false) {
      QJsonObject me{
          {"PrimaryId", "Steam|123|0"}, {"TeamNum", 0}, {"bBoosting", false}};
      if (value >= 0)
        me["Boost"] = value;
      QJsonArray players{
          me,
          QJsonObject{
              {"PrimaryId", "Steam|456|0"}, {"TeamNum", 0}, {"Boost", 0}},
          QJsonObject{{"PrimaryId", "Steam|789|0"}, {"TeamNum", 1}}};
      QJsonObject game{{"PlaylistId", 9}, {"bReplay", replay}};
      QJsonObject packet{
          {"Players", players}, {"Game", game}, {"MatchGuid", "boost-test"}};
      enter("events.emit UpdateState " +
            QString::fromUtf8(
                QJsonDocument(packet).toJson(QJsonDocument::Compact)));
    };
    boostTick(0);
    boostTick(100);
    boostTick(0);
    boostTick(-1);
    boostTick(40);
    enter("events.emit BoostPickup");
    enter("events.emit GoalReplayStart");
    boostTick(10, true);
    enter("events.emit BoostPickup");
    enter("events.emit GoalReplayEnd");
    boostTick(80);
    enter("events.emit RoundStarted");
    boostTick(33);
    enter("clear");
    enter("boost.info stop");
    const auto report = log->toPlainText().simplified();
    CHECK(report.contains("Stopped Snapshots 7 · BoostPickup packets 1"));
    CHECK(report.contains("You Boost 6/7 · bBoosting 7/7 · range 0–100"));
    CHECK(
        report.contains("Pairs 2 · Rises 1 · Drops 1 · To zero 1 · To full 1"));
    CHECK(report.contains("Your Boost Zero 2 · Missing 1 · Invalid 0"));
    CHECK(report.contains(
        "Your bBoosting True 0 · False 7 · Missing 0 · Invalid 0"));
    CHECK(report.contains("Recent gaps 0 → 1 missing → 40"));
    CHECK(report.contains("Teammates Boost 7/7 · bBoosting 0/7 · range 0–0"));
    CHECK(report.contains("Opponents Boost 0/7"));
    CHECK(!report.contains("Steam|") && !report.contains("boost-test"));
    boostTick(90);
    enter("boost.info");
    CHECK(log->toPlainText().simplified().count("Stopped Snapshots 7") == 2);
    enter("boost.info start");
    enter("boost.info");
    CHECK(log->toPlainText().simplified().contains(
        "Recording Snapshots 0 · BoostPickup packets 0"));
    enter("boost.info stop");
    CHECK(log->toPlainText().contains("No boost samples received"));
    enter("boost.info start");
    boostTick(1);
    boostTick(-1);
    boostTick(-1);
    boostTick(12);
    boostTick(-1);
    enter("events.emit RoundStarted");
    boostTick(33);
    enter(
        R"(events.emit UpdateState {"MatchGuid":"boost-test","Game":{"PlaylistId":9},"Players":[{"PrimaryId":"Steam|123|0","TeamNum":0,"Boost":null,"bBoosting":true}]})");
    enter(
        R"(events.emit UpdateState {"MatchGuid":"boost-test","Game":{"PlaylistId":9},"Players":[{"PrimaryId":"Steam|123|0","TeamNum":0,"Boost":100}]})");
    enter("clear");
    enter("boost.info stop");
    const auto gaps = log->toPlainText().simplified();
    CHECK(gaps.contains("Your Boost Zero 0 · Missing 3 · Invalid 1"));
    CHECK(gaps.contains(
        "Your bBoosting True 1 · False 6 · Missing 1 · Invalid 0"));
    CHECK(gaps.contains("1 → 2 missing → 12 · 12 → 1 missing → ?"));
    CHECK(gaps.contains("Pairs 0 · Rises 0 · Drops 0 · To zero 0 · To full 0"));
    enter("events.emit MatchDestroyed");
    enter("events.emit RoundStarted");
    enter("boost.info start");
    for (auto boost : {"1", "", "", "100", "100"}) {
      QJsonObject local{{"TeamNum", 0}, {"PrimaryId", "Steam|123|0"}};
      if (*boost)
        local["Boost"] = QString(boost).toInt();
      QJsonObject live{{"MatchGuid", "observed"},
                       {"Players", QJsonArray{local}},
                       {"Game", QJsonObject{{"PlaylistId", 6}}}};
      enter("events.emit UpdateState " +
            QString::fromUtf8(
                QJsonDocument(live).toJson(QJsonDocument::Compact)));
    }
    enter("clear");
    enter("boost.info stop");
    const auto normalized = log->toPlainText().simplified();
    CHECK(normalized.contains(
        "Your events Gained 1 · Consumed 1 · Depleted 1 · Full 1"));
    CHECK(normalized.contains("1 → 2 missing → 100"));

    // Named bots share a placeholder ID, sometimes without bBot or Touches.
    enter("boost.info start");
    enter("events.watch BoostGained");
    auto botTick = [&](int value, bool duplicate = false) {
      QJsonObject bot{{"Name", "BotName"},
                      {"TeamNum", 0},
                      {"PrimaryId", "Unknown|0|0"},
                      {"Boost", value}};
      QJsonArray roster{
          QJsonObject{{"TeamNum", 0}, {"PrimaryId", "Steam|123|0"}}, bot};
      if (duplicate) {
        bot.remove("Boost");
        roster.append(bot);
      }
      bot["TeamNum"] = 1;
      bot.remove("Boost");
      roster.append(bot);
      QJsonObject packet{{"MatchGuid", "observed"}, {"Players", roster}};
      enter("events.emit UpdateState " +
            QString::fromUtf8(
                QJsonDocument(packet).toJson(QJsonDocument::Compact)));
    };
    botTick(33);
    botTick(45);
    botTick(90, true);
    botTick(100);
    botTick(91);
    const auto gain =
        log->toPlainText().section("BoostGained {", -1).section('\n', 0, 0);
    CHECK(log->toPlainText().count("BoostGained {") == 1);
    CHECK(gain.contains("\"amount\":12") && gain.contains("\"isBot\":true") &&
          gain.contains("\"isTeammate\":true") && !gain.contains("\"id\":"));
    enter("events.stop");
    enter("clear");
    enter("boost.info stop");
    const auto botReport = log->toPlainText().simplified();
    CHECK(botReport.contains("Teammates Boost 5/6"));
    CHECK(botReport.contains("Pairs 2 · Rises 1 · Drops 1"));
    CHECK(botReport.contains(
        "Bot pairs 2 · Unidentified readings 0 · Duplicate keys 1"));
    CHECK(botReport.contains("Opponents Boost 0/5"));
    CHECK(!botReport.contains("BotName"));
    enter("events.emit MatchDestroyed");
    enter(
        R"(events.emit UpdateState {"MatchGuid":"","Players":[{"TeamNum":0}]})");
    enter("clear");
    enter("game.info");
    CHECK(log->toPlainText().simplified().contains(
        "Start events None observed PlaylistId missing MatchGuid empty"));
    // Free Play emits the same kickoff events as a private match. Training
    // can even report bReplay while paused. Neither is a scored match.
    auto snapshot = [&](int playlist, bool replay = false,
                        bool spectating = false, bool joined = true) {
      QJsonObject game{
          {"PlaylistId", playlist},
          {"bReplay", replay},
          {"TimeSeconds", 0},
          {"Teams", QJsonArray{QJsonObject{{"TeamNum", 0}, {"Score", 0}},
                               QJsonObject{{"TeamNum", 1}, {"Score", 0}}}}};
      QJsonObject player{{"TeamNum", 0}};
      if (spectating)
        player["bHasCar"] = true;
      if (joined && !spectating)
        player["PrimaryId"] = "Steam|123|0";
      QJsonArray players{player};
      if (playlist == 6)
        players.append(
            QJsonObject{{"TeamNum", 1}, {"Name", "Scout"}, {"bBot", true}});
      QJsonObject data{{"MatchGuid", playlist == 6 ? "private" : ""},
                       {"Game", game},
                       {"Players", players}};
      enter("events.emit UpdateState " +
            QString::fromUtf8(
                QJsonDocument(data).toJson(QJsonDocument::Compact)));
      CHECK(widget()->error.isEmpty());
    };
    for (const auto *id :
         {"scoreboard", "shots", "demos", "rivals", "session", "velocity"}) {
      enter(QString("plugin.preview ") + id);
      enter("events.emit MatchCreated");
      enter("events.emit MatchInitialized");
      enter("events.emit CountdownBegin");
      enter("events.emit RoundStarted");
      snapshot(9);
      CHECK(!widget()->isVisible());
      snapshot(21);
      CHECK(!widget()->isVisible());
      enter("events.emit MatchPaused");
      snapshot(21, true);
      CHECK(!widget()->isVisible());
      enter("events.emit MatchDestroyed");
      snapshot(6);
      CHECK(widget()->isVisible());
      snapshot(6, true);
      CHECK(widget()->isVisible());
      enter("events.emit GoalReplayStart");
      snapshot(6, true);
      CHECK(widget()->isVisible());
      enter("events.emit GoalReplayEnd");
      snapshot(6);
      CHECK(widget()->isVisible());
      enter("events.emit MatchEnded");
      CHECK(!widget()->isVisible());
      enter("events.emit PodiumStart");
      CHECK(!widget()->isVisible());
      QSignalSpy visibility(widget()->windowHandle(), &QWindow::visibleChanged);
      for (int loop = 0; loop < 2; ++loop) {
        snapshot(6, true);
        enter("events.emit MatchPaused");
        CHECK(!widget()->isVisible());
        enter("events.emit MatchUnpaused");
        CHECK(!widget()->isVisible());
        enter("events.emit GoalReplayStart");
        snapshot(6, true);
        enter("events.emit GoalReplayWillEnd");
        enter("events.emit GoalReplayEnd");
        snapshot(6);
      }
      enter(
          R"(events.emit UpdateState {"MatchGuid":"clip","Game":{"bReplay":true,"bHasWinner":true},"Players":[]})");
      CHECK(!widget()->isVisible());
      CHECK(visibility.isEmpty());
      enter("events.emit MatchDestroyed");
      snapshot(6, true);
      CHECK(!widget()->isVisible());
    }
    for (const auto *id :
         {"demos", "session", "scoreboard", "shots", "velocity", "rivals"}) {
      enter(QString("plugin.preview ") + id);
      enter("events.emit MatchDestroyed");
      snapshot(6, false, false, false); // Before spectator fields arrive.
      CHECK(!widget()->isVisible());
      snapshot(6, false, true);
      CHECK(!widget()->isVisible());
      snapshot(6);
      CHECK(widget()->isVisible());
      snapshot(6, false, false, false); // Change Team directly from live play.
      CHECK(!widget()->isVisible());
      if (QString(id) == "session") {
        enter("clear");
        enter("game.info");
        CHECK(log->toPlainText().contains("session hidden"));
      }
      snapshot(6, false, false, true);
      CHECK(widget()->isVisible());
      snapshot(6, false, true);
      CHECK(!widget()->isVisible());
      snapshot(6, false, false,
               false); // Team selection, with only other players on the field.
      CHECK(!widget()->isVisible());
      snapshot(6, false, false, true);
      CHECK(widget()->isVisible());
    }
    enter("plugin.preview velocity");
    CHECK(text("speed") == "128" && text("peak") == "155" &&
          text("goal") == "113");
    enter(
        R"(events.emit UpdateState {"MatchGuid":"next","Game":{"Ball":{"Speed":90}},)"
        R"("Players":[{"TeamNum":0,"PrimaryId":"Steam|123|0"}]})");
    CHECK(text("speed") == "90" && text("peak") == "90" && text("goal") == "—");
    enter(R"(events.emit BallHit {"Ball":{"PostHitSpeed":123}})");
    enter(R"(events.emit UpdateState {"Game":{"Ball":{"Speed":157}}})");
    CHECK(widget()->isVisible() && text("speed") == "157" &&
          text("peak") == "157");
    enter(R"(events.emit UpdateState {"Game":{"Ball":{"Speed":27}}})");
    enter(R"(events.emit GoalScored {"GoalSpeed":90})");
    enter(R"(events.emit GoalScored {"GoalSpeed":72})");
    CHECK(text("peak") == "157" && text("goal") == "90");
    enter("events.emit GoalReplayStart");
    CHECK(widget()->isVisible());
    enter(
        R"(events.emit UpdateState {"MatchGuid":"","Game":{"bReplay":true,"Ball":{"Speed":178}}})");
    CHECK(widget()->isVisible() && text("speed") == "178");
    enter(R"(events.emit BallHit {"Ball":{"PostHitSpeed":190}})");
    enter(R"(events.emit GoalScored {"GoalSpeed":180})");
    CHECK(text("peak") == "157" && text("goal") == "90");
    enter("events.emit GoalReplayEnd");
    enter(
        R"(events.emit UpdateState {"MatchGuid":"next","Game":{"bReplay":false,"Ball":{"Speed":90}}})");
    CHECK(widget()->isVisible() && text("goal") == "90");
    enter("plugin.set velocity units mph");
    CHECK(text("speed") == "56" && text("peak") == "98" &&
          text("goal") == "56");
    enter("plugin.set velocity units km/h");
    CHECK(text("speed") == "90" && text("peak") == "157" &&
          text("goal") == "90");
    enter("events.emit MatchEnded");
    CHECK(!widget()->isVisible() && text("speed") == "—");
    enter("events.emit PodiumStart");
    CHECK(!widget()->isVisible());
    enter(R"(events.emit UpdateState {"Game":{"Ball":{"Speed":203}}})");
    enter("events.emit GoalReplayStart");
    enter(
        R"(events.emit UpdateState {"Game":{"bReplay":true,"Ball":{"Speed":201}}})");
    CHECK(!widget()->isVisible() && text("speed") == "—" &&
          text("peak") == "157" && text("goal") == "90");
    enter("events.emit GoalReplayEnd");
    enter(
        R"(events.emit UpdateState {"MatchGuid":"rematch","Game":{"Ball":{"Speed":42}},)"
        R"("Players":[{"TeamNum":0,"PrimaryId":"Steam|123|0"}]})");
    CHECK(widget()->isVisible() && text("speed") == "42" &&
          text("peak") == "42" && text("goal") == "—");
    enter("events.emit PodiumStart");
    enter(R"(events.emit UpdateState {"Game":{"Ball":{"Speed":196}}})");
    CHECK(!widget()->isVisible() && text("speed") == "—" &&
          text("peak") == "42");
    enter("events.emit ReplayCreated");
    enter(
        R"(events.emit UpdateState {"Game":{"bReplay":true,"Ball":{"Speed":102}}})");
    CHECK(!widget()->isVisible() && text("speed") == "102" &&
          text("peak") == "—" && text("goal") == "—");
    enter("events.emit MatchDestroyed");
    CHECK(!widget()->isVisible() && text("speed") == "—" &&
          text("goal") == "—");
    CHECK(console->isVisible());
    enter("events.emit MatchCreated");
    enter(R"(events.emit UpdateState {"Players":[],"Game":{}})");
    CHECK(!widget()->isVisible());
    snapshot(6);
    CHECK(!widget()->isVisible());
    enter("events.emit MatchPaused");
    enter("events.emit MatchUnpaused");
    CHECK(!widget()->isVisible());
    enter("overlay.toggle");
    enter("overlay.toggle");
    CHECK(!widget()->isVisible());
    enter("events.emit CountdownBegin");
    CHECK(widget()->isVisible());
    enter(R"(events.emit UpdateState {"Game":{"bHasWinner":true}})");
    CHECK(!widget()->isVisible());
    enter("events.emit MatchCreated");
    snapshot(9);
    CHECK(!widget()->isVisible());
    enter("events.emit ReplayCreated");
    CHECK(!widget()->isVisible());
    snapshot(6, true);
    CHECK(!widget()->isVisible());
    enter("plugin.preview motion");
    CHECK(widget() && widget()->isVisible());
    enter("plugin.motion.play");
    CHECK(widget()->findChild<QLabel *>("meter")->property("fill").toDouble() ==
          .8);
    enter("plugin.motion.play typo");
    CHECK(log->toPlainText().contains("Unknown effect"));
    enter("plugin.preview demos");
    CHECK(text("combo") == "×8");
    enter(
        R"(events.emit StatfeedEvent {"EventName":"Demolish","MainTarget":{"PrimaryId":"Steam|123|0"},"SecondaryTarget":{"PrimaryId":"Epic|456|0"}})");
    CHECK(text("combo") == "×9");
    enter("plugin.preview session");
    CHECK(text("heading") == "PREVIEW" && text("streak") == "5");
    snapshot(9);
    CHECK(!widget()->isVisible());
    snapshot(9, true);
    CHECK(!widget()->isVisible());
    enter("events.emit MatchDestroyed");
    CHECK(!widget()->isVisible() && text("streak") == "5");
    enter("events.emit MatchCreated");
    snapshot(6);
    CHECK(!widget()->isVisible());
    enter("events.emit MatchInitialized");
    CHECK(widget()->isVisible() && text("streak") == "5");
    enter("events.emit MatchDestroyed");
    // Restarting on Choose Team gives us snapshots but no MatchCreated.
    enter(
        R"(events.emit UpdateState {"Game":{"PlaylistId":6,"TimeSeconds":300},"Players":[]})");
    CHECK(!widget()->isVisible());
    enter(
        R"(events.emit UpdateState {"Game":{"PlaylistId":6,"TimeSeconds":300},"Players":[{"TeamNum":255}]})");
    CHECK(!widget()->isVisible());
    enter("events.emit CountdownBegin");
    CHECK(!widget()->isVisible());
    enter("events.emit MatchDestroyed");
    // Connected after kickoff, without any start events.
    snapshot(6);
    CHECK(widget()->isVisible() && text("streak") == "5");
    // Leaving in the winning replay can mean MatchEnded never arrives.
    auto sessionState = [&](QString id, QJsonObject game) {
      QJsonObject me{{"PrimaryId", "Steam|123|0"}, {"TeamNum", 0}};
      QJsonObject data{
          {"MatchGuid", id}, {"Game", game}, {"Players", QJsonArray{me}}};
      enter("events.emit UpdateState " +
            QString::fromUtf8(
                QJsonDocument(data).toJson(QJsonDocument::Compact)));
    };
    sessionState("ot", {{"bOvertime", true}});
    enter(R"(events.emit GoalScored {"Scorer":{"TeamNum":0}})");
    CHECK(text("wins") == "1" && text("losses") == "0");
    enter("events.emit GoalReplayStart");
    enter("events.emit MatchDestroyed");
    sessionState("regulation", {{"bOvertime", false}});
    enter(R"(events.emit GoalScored {"Scorer":{"TeamNum":1}})");
    enter("events.emit GoalReplayStart");
    CHECK(text("losses") == "0");
    enter(R"(events.emit MatchEnded {"WinnerTeamNum":1})");
    CHECK(text("losses") == "1");
    enter("events.emit GoalReplayEnd");
    enter(R"(events.emit MatchEnded {"WinnerTeamNum":1})");
    CHECK(text("losses") == "1");
    enter("events.emit MatchDestroyed");
    QJsonObject finalGame{
        {"bHasWinner", true},
        {"Winner", "Home"},
        {"Teams", QJsonArray{QJsonObject{{"TeamNum", 0}, {"Name", "Home"}},
                             QJsonObject{{"TeamNum", 1}, {"Name", "Away"}}}}};
    sessionState("final", finalGame);
    CHECK(text("wins") == "2");
    enter(R"(events.emit MatchEnded {"WinnerTeamNum":0})");
    CHECK(text("wins") == "2");
    enter("events.emit ReplayCreated");
    sessionState("saved", finalGame);
    CHECK(text("wins") == "2");
    enter("plugin.preview rivals");
    CHECK(text("name1") == "Alex" && text("count1") == "YOU");
    CHECK(text("platform1") == "STEAM" && text("platform6") == "PSN");
    CHECK(text("platform2") == "XBOX" && text("platform3") == "SWITCH");
    CHECK(text("blue") == "4" && text("orange") == "4");
    CHECK(text("platform4") == "BOT" && text("count4") == "—");
    CHECK(widget()->findChild<QLabel *>("bot4")->isVisible());
    auto roster = [&](const QJsonArray &players, QString id = "lobby") {
      QJsonObject data{{"Players", players}, {"MatchGuid", id}};
      enter("events.emit UpdateState " +
            QString::fromUtf8(
                QJsonDocument(data).toJson(QJsonDocument::Compact)));
      CHECK(widget()->error.isEmpty());
    };
    auto player = [](QString name, QString id, int team) {
      return QJsonObject{{"Name", name}, {"PrimaryId", id}, {"TeamNum", team}};
    };
    auto me = player("Alex", "Steam|123|0", 0);
    auto rival = player("River", "Epic|999|0", 1);
    auto scout = player("Scout", "Unknown|0|0", 0);
    auto beast = player("Beast", "Unknown|0|0", 1);
    roster({me, scout, beast, player("Guest", "", 1)});
    CHECK(text("name2") == "Scout" && text("name3") == "Beast");
    CHECK(text("platform2") == "BOT" && text("platform3") == "BOT");
    CHECK(text("platform4") == "—");
    scout["bBot"] = false;
    roster({me, scout, beast, player("Guest", "", 1)});
    CHECK(text("platform2") == "—");
    CHECK(widget()->findChild<QLabel *>("bot2")->isHidden());
    QJsonArray lobby{me, rival};
    roster(lobby);
    CHECK(text("count1") == "YOU" && text("count2") == "NEW");
    CHECK(text("name3").isEmpty() && text("platform3").isEmpty());
    enter("plugin.rivals.list");
    enter("plugin.rivals.note 1 Fast kickoffs");
    CHECK(text("note2") == "Fast kickoffs");
    enter("plugin.rivals.note 1 -");
    CHECK(text("note2") == "Fast kickoffs");
    enter("cancel");
    enter("plugin.rivals.reset notes");
    CHECK(text("note2") == "Fast kickoffs");
    enter("cancel");
    auto before = widget()->callbacks;
    roster({rival, me});
    CHECK(widget()->callbacks == before);
    // A replacement can have the same name, but must not inherit a note.
    auto replacement = player("River", "PS5|42|0", 1);
    roster({me, replacement});
    CHECK(text("platform2") == "PSN" && text("note2").isEmpty());
    enter("plugin.rivals.note 1 stale");
    CHECK(text("note2").isEmpty());
    roster({me});
    CHECK(text("name2").isEmpty() && text("count2").isEmpty());
    CHECK(widget()->findChild<QLabel *>("playstation2")->isHidden());
    roster(lobby);
    CHECK(text("note2") == "Fast kickoffs" && text("count2") == "NEW");
    auto bot = QJsonObject{{"TeamNum", 0}, {"Name", "Scout"}, {"bBot", true}};
    lobby.append(bot);
    lobby.append(replacement);
    roster(lobby);
    CHECK(text("platform2") == "BOT" && text("name4") == "River");
    CHECK(widget()->findChild<QLabel *>("bot2")->isVisible());
    lobby[2] = player("Ari", "NSwitch|77|0", 0);
    roster(lobby);
    CHECK(widget()->findChild<QLabel *>("bot2")->isHidden());
    CHECK(text("count2") == "ALLY" && text("platform2") == "SWITCH");
    lobby.append(player("Jo", "XboxOne|7|0", 0));
    lobby.append(player("Sky", "Steam|78|0", 1));
    roster(lobby);
    CHECK(text("blue") == "3" && text("orange") == "3");
    CHECK(text("name6") == "Sky" && text("platform3") == "XBOX");
    lobby.append(lobby.takeAt(0)); // The game can list us last.
    roster(lobby);
    enter("plugin.set rivals hideSelf true");
    CHECK(text("blue") == "3" && text("orange") == "3");
    CHECK(text("name1") == "Ari" && text("name5") == "Sky");
    CHECK(widget()->findChild<QLabel *>("row6")->isHidden());
    enter("plugin.set rivals hideSelf false");
    CHECK(text("count1") == "YOU" && text("name6") == "Sky");
    lobby.append(bot);
    lobby.append(player("Kai", "Epic|567|0", 1));
    roster(lobby);
    CHECK(text("blue") == "4" && text("orange") == "4");
    CHECK(text("name8") == "Kai" && text("count8") == "NEW");
    CHECK(text("note5") == "Fast kickoffs");
    roster(lobby, "second");
    CHECK(text("count5") == "×1");
    enter("events.emit GoalReplayStart");
    CHECK(widget()->isVisible());
    enter(
        R"(events.emit UpdateState {"MatchGuid":"second","Game":{"bReplay":true},"Players":[]})");
    CHECK(widget()->isVisible() && text("name8") == "Kai");
    CHECK(text("count5") == "×1" && text("note5") == "Fast kickoffs");
    enter("events.emit GoalReplayEnd");
    roster({me, replacement}, "second");
    CHECK(widget()->isVisible() && text("name8").isEmpty());
    CHECK(widget()->findChild<QLabel *>("row8")->isHidden());
    CHECK(text("note2").isEmpty() && text("platform2") == "PSN");
    me["TeamNum"] = 1;
    roster({scout, replacement, me}, "orange");
    CHECK(text("count1") == "YOU" && text("count2") == "ALLY");
    enter("plugin.set rivals hideSelf true");
    CHECK(text("name1") == "River" && text("name2") == "Scout");
    enter("plugin.set rivals hideSelf false");
    CHECK(text("count1") == "YOU" && text("name2") == "River");
    CHECK(text("blue") == "1" && text("orange") == "2");
    roster({me}, "orange");
    CHECK(!widget()->isVisible());
    enter("plugin.set rivals hideSelf true");
    CHECK(!widget()->isVisible());
    roster({me, scout}, "orange");
    CHECK(widget()->isVisible() && text("name1") == "Scout");
    enter("plugin.set rivals hideSelf false");
    CHECK(widget()->isVisible() && text("count1") == "YOU");
    enter("plugin.preview shots");
    CHECK(text("left") == "7");
    enter("events.emit GoalReplayStart");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter(
        R"(events.emit UpdateState {"Game":{"PlaylistId":6,"bReplay":true},"Players":[{"TeamNum":0,"Shots":2}]})");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter("events.emit GoalReplayEnd");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter(R"(events.emit UpdateState {"Game":{"PlaylistId":6,"bReplay":false},)"
          R"("Players":[{"TeamNum":0,"Shots":2,"PrimaryId":"Steam|123|0"}]})");
    CHECK(widget()->isVisible() && text("left") == "2");
    enter("scenario saved-replay");
    CHECK(text("left") == "7");
    enter("scenario goal-replay");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter("scenario disconnected");
    CHECK(!widget()->isVisible());
    enter("scenario match");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter("events.emit MatchDestroyed");
    CHECK(!widget()->isVisible());
    enter("plugin.preview shots");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter("plugin.preview scoreboard");
    CHECK(widget()->isVisible() && text("clock") == "5:00");
    enter("events.emit MatchPaused");
    CHECK(widget()->isVisible());
    enter("events.emit MatchUnpaused");
    enter("events.emit GoalReplayStart");
    CHECK(widget()->isVisible());
    enter("events.emit GoalReplayEnd");
    enter("events.emit MatchEnded");
    CHECK(!widget()->isVisible());
    enter("events.emit MatchDestroyed");
    enter("events.emit MatchCreated");
    enter("events.emit CountdownBegin");
    CHECK(!widget()->isVisible());
    enter(
        R"(events.emit UpdateState {"Game":{"TimeSeconds":300,"Teams":[{"TeamNum":0,"Score":0},{"TeamNum":1,"Score":0}]},)"
        R"("Players":[{"TeamNum":0,"PrimaryId":"Steam|123|0"}]})");
    CHECK(widget()->isVisible());
    enter("events.emit ReplayCreated");
    enter(
        R"(events.emit UpdateState {"Game":{"TimeSeconds":236,"Teams":[{"TeamNum":0,"Score":2},{"TeamNum":1,"Score":1}]}})");
    CHECK(!widget()->isVisible());
    enter("plugin.preview scoreboard");
    CHECK(text("clock") == "5:00");
    enter("events.emit UpdateState {broken}");
    CHECK(text("clock") == "5:00");
    enter(R"(events.emit UpdateState {"Game":{"TimeSeconds":83}})");
    CHECK(text("clock") == "1:23");
    auto save = [](const QString &file, const QByteArray &data) {
      QSaveFile out("plugins/scoreboard/" + file);
      CHECK(out.open(QIODevice::WriteOnly) && out.write(data) == data.size() &&
            out.commit());
    };
    enter("plugin.preview missing");
    CHECK(text("clock") == "1:23");
    QPointer<Plugin> previous = widget();
    QFile manifest("plugins/scoreboard/plugin.json");
    CHECK(manifest.open(QIODevice::ReadOnly));
    auto original = manifest.readAll();
    manifest.close();
    save("plugin.json", "{\n  \"api\": 1,\n  broken\n}");
    CHECK(QTest::qWaitFor(
        [&] { return log->toPlainText().contains("plugin.json:3:"); }, 2000));
    CHECK(previous && text("clock") == "1:23");
    save("plugin.json", original);
    save("main.lua", "local x = 1\ninvalid syntax");
    CHECK(QTest::qWaitFor(
        [&] { return log->toPlainText().contains("scoreboard/main.lua:2"); },
        2000));
    CHECK(previous && text("clock") == "1:23");
    save("main.lua", "rl.on('Preview', function()\n  error('oops')\nend)");
    CHECK(QTest::qWaitFor(
        [&] {
          return log->toPlainText().contains(
              "Preview — scoreboard/main.lua:2: oops");
        },
        2000));
    CHECK(previous && text("clock") == "1:23");
    save("main.lua",
         R"(rl.log("Plugin loaded")
            rl.on("Preview", function()
              rl.debug("Current score:", 3, 2)
              rl.warn("Player not found")
              rl.error("Invalid configuration")
              return {clock="fixed"}
            end))");
    CHECK(QTest::qWaitFor([&] { return !previous; }, 2000));
    CHECK(text("clock") == "fixed");
    const auto logged = log->toPlainText().simplified();
    CHECK(logged.contains("[scoreboard] Plugin loaded"));
    CHECK(logged.contains("Debug [scoreboard] Current score: 3 2"));
    CHECK(logged.contains("Warning [scoreboard] Player not found"));
    CHECK(logged.contains("Error [scoreboard] Invalid configuration"));
    for (auto file : {"plugin.json", "style.qss", "panel.svg"}) {
      previous = widget();
      QFile in(QString("plugins/scoreboard/") + file);
      CHECK(in.open(QIODevice::ReadOnly));
      auto data = in.readAll();
      in.close();
      save(file, data + "\n");
      CHECK(QTest::qWaitFor([&] { return !previous; }, 2000));
      CHECK(text("clock") == "fixed");
    }
    enter("plugin.preview stop");
    CHECK(!widget());
    save("main.lua", "broken");
    QTest::qWait(250);
    CHECK(!widget());
    QCoreApplication::quit();
  });
}
Q_COREAPP_STARTUP_FUNCTION(testPreview)
