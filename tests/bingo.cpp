#include "bingo.h"
#include "check.h"
#include "events.h"
#include "plugin.h"
#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

struct BingoTest {
  static void integration(QString bridge) {
    QTemporaryDir storage;
    CHECK(storage.isValid());
    QProcess server;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("DATA_DIR", storage.path());
    server.setProcessEnvironment(env);
    server.start("dotnet", {bridge});
    CHECK(server.waitForStarted() && server.waitForReadyRead(5000));
    CHECK(server.readLine().trimmed() == "ready");
    Bingo a, b, solo;
    auto pump = [&](int count) {
      while (count--) {
        while (!server.canReadLine())
          CHECK(server.waitForReadyRead(3000));
        auto line = server.readLine();
        auto &client = line.startsWith("a ")   ? a
                       : line.startsWith("b ") ? b
                                               : solo;
        client.socket.textMessageReceived(QString::fromUtf8(line.mid(2)));
        CHECK(client.status().isEmpty());
      }
    };
    auto attach = [&](Bingo &client, QByteArray prefix, QJsonObject hello) {
      client.opening = hello;
      client.write = [&, prefix](QString text) {
        server.write(prefix + text.toUtf8() + "\n");
      };
      client.socket.connected();
    };
    attach(a, "a ", {{"type", "create"}, {"mode", "coop"}, {"name", "Alex"}});
    pump(2);
    attach(
        b, "b ",
        {{"type", "join"}, {"code", a.board.value("code")}, {"name", "Sam"}});
    pump(3);
    a.start();
    pump(3);
    CHECK(a.playing() && a.board == b.board);
    auto card = a.board.value("card").toArray();
    int i = 0;
    while (i < card.size() && card.at(i).toObject().value("stat") != "manual")
      ++i;
    CHECK(i < card.size());
    Api api;
    Motion animator;
    Plugin widget("plugins/bingo", api, false, animator, {{"enabled", true}});
    widget.place(widget.original);
    auto *label = widget.findChild<QLabel *>("cell" + QString::number(i));
    b.render(widget);
    CHECK(label && label->property("state") == "manual");
    int counter = 0;
    while (counter < card.size() &&
           card.at(counter).toObject()["stat"] != "score")
      ++counter;
    CHECK(counter < card.size());
    auto *points =
        widget.findChild<QLabel *>("cell" + QString::number(counter));
    CHECK(points && points->toolTip().contains("Middle-click"));
    QTest::mouseClick(points, Qt::LeftButton);
    QTest::mouseClick(label, Qt::MiddleButton);
    CHECK(b.pending.isEmpty());
    QTest::mouseClick(points, Qt::MiddleButton);
    pump(3);
    b.render(widget);
    CHECK(points->property("state") == "done" &&
          points->toolTip().contains("undo"));
    QTest::mouseClick(points, Qt::RightButton);
    pump(3);
    b.render(widget);
    CHECK(points->property("state") == "open" && a.board == b.board);
    QTest::mouseClick(label, Qt::LeftButton);
    pump(3);
    a.render(widget);
    CHECK(label->property("state") == "done");
    a.queue({{"type", "stats"},
             {"match", "test"},
             {"stats", QJsonObject{{"goals", 3}, {"saves", 2}}}});
    pump(3);
    b.render(widget);
    CHECK(a.board == b.board && widget.error.isEmpty());
    if (auto path = qEnvironmentVariable("TEST_BINGO_CARD"); !path.isEmpty())
      CHECK(widget.grab().save(path));
    QTest::mouseClick(label, Qt::RightButton);
    pump(3);
    a.render(widget);
    CHECK(label->property("state") == "manual");
    attach(solo, "s ",
           {{"type", "create"}, {"mode", "solo"}, {"name", "Alex"}});
    pump(2);
    CHECK(solo.playing() && solo.board.value("players").toArray().size() == 1);
    solo.render(widget);
    CHECK(widget.error.isEmpty());
    CHECK(widget.findChild<QLabel *>("title")->text().contains("SOLO"));
    solo.queue({{"type", "stats"},
                {"match", "solo-test"},
                {"stats", QJsonObject{{"goals", 1}}}});
    pump(2);
    CHECK(solo.sequence == 1 && solo.pending.isEmpty());
    auto snapshot = solo.board;
    auto squares = snapshot["card"].toArray();
    auto me = snapshot["players"].toArray()[0].toObject();
    auto progress = me["progress"].toArray();
    for (int n : {0, 1, 2, 3, 4, 5, 9, 20})
      progress[n] = squares[n].toObject()["target"];
    me["progress"] = progress;
    snapshot["players"] = QJsonArray{me};
    snapshot["winner"] = "Alex";
    solo.receive(snapshot);
    solo.render(widget);
    CHECK(widget.error.isEmpty());
    auto *banner = widget.findChild<QLabel *>("victory");
    CHECK(!banner->isHidden() && solo.celebration.isActive());
    if (auto path = qEnvironmentVariable("TEST_BINGO_VICTORY"); !path.isEmpty())
      CHECK(widget.grab().save(path));
    solo.celebration.stop();
    solo.receive(snapshot);
    solo.render(widget);
    CHECK(banner->isHidden() && !solo.celebration.isActive());
    CHECK(widget.findChild<QLabel *>("footer")->text().contains("Row 1"));
    for (int n = 0; n < 5; ++n)
      CHECK(widget.findChild<QLabel *>("cell" + QString::number(n))
                ->property("state") == "win");
    if (auto path = qEnvironmentVariable("TEST_BINGO_FINISH"); !path.isEmpty())
      CHECK(widget.grab().save(path));
    server.closeWriteChannel();
    CHECK(server.waitForFinished(3000));
  }
  static void automaticPlays() {
    Bingo b;
    const QStringList keys{
        "zeroBoostGoal", "zeroBoostSave", "quickGoal",     "longGoal",
        "comebackWin",   "lateWin",       "lateEqualizer", "zeroSecondGoal",
        "lateOtGoal",    "kickoffDemo",   "doubleDemo",    "saveGoal",
        "postDemoGoal",  "respawnGoal",   "kickoffGoal",   "otKickoffGoal",
        "rebound",       "keepUp",        "teamGoal"};
    QFile catalog("server/config/tiles.json");
    CHECK(catalog.open(QIODevice::ReadOnly));
    const auto tiles = QJsonDocument::fromJson(catalog.readAll()).array();
    QJsonArray card;
    for (const auto &key : keys) {
      for (const auto &tile : tiles)
        if (tile.toObject().value("detect") == key)
          card.append(tile);
    }
    CHECK(card.size() == keys.size());
    while (card.size() < 25)
      card.append(QJsonObject{});
    b.opening = {{"code", "ABCDEF"}};
    b.player = 0;
    b.write = [](QString) {};
    b.receive({{"type", "state"},
               {"code", "ABCDEF"},
               {"card", card},
               {"players", QJsonArray{QJsonObject{}}}});
    CHECK(b.needsRespawns());
    auto has = [&](QString key) {
      return b.detected.contains(keys.indexOf(key));
    };
    Profile profile(":memory:");
    auto &api = profile.api;
    Events events;
    api.player = "Steam|123|0";
    QJsonObject me{{"PrimaryId", api.player}, {"TeamNum", 0}};
    QJsonObject rival{{"PrimaryId", "Steam|456|0"}, {"TeamNum", 1}};
    QJsonObject rival2{{"PrimaryId", "Steam|789|0"}, {"TeamNum", 1}};
    QJsonObject mate{{"PrimaryId", "Steam|222|0"}, {"TeamNum", 0}};
    QJsonObject mate2{{"PrimaryId", "Steam|333|0"}, {"TeamNum", 0}};
    auto send = [&](QString name, QJsonObject data = {}) {
      data["MatchGuid"] = "plays";
      profile.observe(name, data);
      const auto batch = events.process(api, name, data);
      b.observe(profile, batch);
    };
    auto tick = [&](int seconds, int us, int them, bool ot = false) {
      QJsonArray teams{QJsonObject{{"TeamNum", 0}, {"Score", us}},
                       QJsonObject{{"TeamNum", 1}, {"Score", them}}};
      QJsonObject game{{"TimeSeconds", seconds},
                       {"Teams", teams},
                       {"bReplay", false},
                       {"bOvertime", ot}};
      send("UpdateState", {{"Game", game}, {"Players", QJsonArray{me}}});
    };
    auto hit = [&](QJsonObject p) {
      send("BallHit", {{"Players", QJsonArray{p}}});
    };
    auto award = [&](QString name, QJsonObject p, QJsonObject other = {}) {
      send(
          "StatfeedEvent",
          {{"EventName", name}, {"MainTarget", p}, {"SecondaryTarget", other}});
    };
    auto goal = [&] { send("GoalScored", {{"Scorer", me}}); };
    send("MatchCreated");
    tick(80, 0, 0);
    send("RoundStarted");
    hit(rival);
    award("Save", me);
    hit(rival);
    award("LongGoal", rival);
    award("Demolish", me, rival);
    award("Demolish", me, rival);
    hit(mate);
    hit(rival);
    hit(mate2);
    hit(me);
    goal();
    CHECK(b.detected.isEmpty());
    send("RoundStarted");
    award("Demolish", me, rival);
    award("Demolish", me, rival2);
    hit(me);
    award("Shot", me);
    award("Demolish", rival, me);
    send("GoalScored", {{"Scorer", me}, {"GoalTime", 5}});
    CHECK(has("kickoffDemo") && has("doubleDemo") && has("postDemoGoal"));
    CHECK(has("quickGoal") && has("kickoffGoal") && !has("otKickoffGoal"));
    send("RoundStarted");
    me["Boost"] = 0;
    tick(60, 0, 2);
    award("LongGoal", me);
    award("EpicSave", me);
    goal();
    CHECK(has("longGoal") && has("zeroBoostGoal") && has("zeroBoostSave"));
    CHECK(has("saveGoal") && !has("lateWin") && !has("comebackWin"));
    send("RoundStarted");
    tick(10, 1, 2);
    goal();
    tick(10, 2, 2);
    CHECK(!has("lateEqualizer"));
    send("RoundStarted");
    tick(9, 2, 3);
    goal();
    tick(9, 3, 3);
    CHECK(has("lateEqualizer"));
    b.detected.removeLast();
    send("RoundStarted");
    tick(5, 3, 4);
    tick(5, 4, 4);
    goal();
    CHECK(has("lateEqualizer"));
    send("RoundStarted");
    me["bDemolished"] = true;
    tick(3, 4, 4);
    me["bDemolished"] = false;
    tick(2, 4, 4);
    award("Save", rival);
    hit(me);
    hit(me);
    hit(rival);
    goal();
    CHECK(!has("respawnGoal") && !has("rebound"));
    send("RoundStarted");
    me["bDemolished"] = true;
    tick(1, 4, 4);
    me["bDemolished"] = false;
    tick(0, 4, 4);
    hit(rival);
    award("Save", rival);
    hit(me);
    CHECK(!has("keepUp"));
    QTest::qWait(510);
    tick(0, 4, 4);
    goal();
    CHECK(has("respawnGoal") && has("rebound") && has("keepUp"));
    CHECK(has("zeroSecondGoal"));
    send("RoundStarted");
    tick(0, 4, 4, true);
    hit(me);
    goal();
    CHECK(has("otKickoffGoal") && !has("lateOtGoal"));
    send("RoundStarted");
    tick(60, 4, 4, true);
    hit(mate);
    hit(mate2);
    hit(me);
    goal();
    CHECK(has("teamGoal") && has("lateOtGoal"));
    send("MatchEnded", {{"WinnerTeamNum", 0}});
    CHECK(has("lateWin") && has("comebackWin"));
    CHECK(b.detected.size() == keys.size());
    CHECK(b.pending.last().value("detected").toArray().size() == keys.size());
    CHECK(!QJsonDocument(b.pending.last()).toJson().contains("Steam"));
  }

  static void run() {
    Bingo b;
    // Stop at name validation so no network connection is made.
    b.enter("  bingo.example.com  ", {}, "coop", {});
    CHECK(b.url == QUrl("wss://bingo.example.com/v1/ws"));
    b.enter("bingo.example.com:8443/custom", {}, "coop", {});
    CHECK(b.url == QUrl("wss://bingo.example.com:8443/custom"));
    b.enter("ws://127.0.0.1:3000", {}, "coop", {});
    CHECK(b.url == QUrl("ws://127.0.0.1:3000/v1/ws"));
    for (const auto *address : {"", "ws://example.com", "http://example.com",
                                "user@example.com", "example.com?token=value",
                                "example.com#fragment"}) {
      b.enter(address, "A", "coop", {});
      CHECK(!b.active());
    }
    b.enter("wss://example.com", "A", "join", "123");
    CHECK(!b.active() && b.url == QUrl("wss://example.com/v1/ws"));
    b.opening = {{"type", "create"}, {"password", "test-bingo-password"}};
    QJsonObject session{{"type", "session"},
                        {"id", 0},
                        {"seq", 0},
                        {"code", "ABC234"},
                        {"token", "secret"}};
    b.receive(session);
    CHECK(b.host() && b.opening.value("type") == "resume");
    CHECK(b.opening.value("password") == "test-bingo-password");
    QJsonArray squares, progress;
    for (int i = 0; i < 25; ++i) {
      squares.append(
          QJsonObject{{"label", "Rule 1"}, {"stat", "manual"}, {"target", 1}});
      progress.append(0);
    }
    squares[1] = QJsonObject{{"stat", "goals"},
                             {"target", 3},
                             {"label", "Hat trick"},
                             {"singleMatch", true}};
    QJsonObject me{{"id", 0},
                   {"name", "Sam"},
                   {"claims", QJsonArray{}},
                   {"progress", progress}};
    QJsonObject state{{"type", "state"},
                      {"mode", "coop"},
                      {"players", QJsonArray{me, me}},
                      {"card", squares},
                      {"owners", QJsonObject{}},
                      {"code", "ABC234"}};
    b.receive(state);
    CHECK(b.playing() && b.ready);
    Profile profile(":memory:");
    auto &api = profile.api;
    Motion animator;
    Plugin plugin("plugins/bingo", api, false, animator, {{"enabled", true}});
    b.render(plugin);
    CHECK(plugin.error.isEmpty());
    auto *cell = plugin.findChild<QLabel *>("cell0");
    CHECK(cell && cell->text() == "Rule 1" &&
          cell->property("state") == "manual");
    QTest::mouseClick(plugin.findChild<QLabel *>("cell1"), Qt::LeftButton);
    CHECK(b.pending.isEmpty());
    QTest::mouseClick(cell, Qt::LeftButton);
    CHECK(b.pending.size() == 1 && b.pending.head().value("checked").toBool());
    CHECK(b.sending);
    b.offline();
    b.retry.stop();
    session["seq"] = 1;
    b.receive(session);
    CHECK(b.pending.isEmpty());
    me["claims"] = QJsonArray{0};
    progress[0] = 1;
    me["progress"] = progress;
    state["players"] = QJsonArray{me, me};
    b.receive(state);
    b.render(plugin);
    CHECK(cell->property("state") == "done");
    QTest::mouseClick(cell, Qt::RightButton);
    CHECK(b.pending.size() == 1 && !b.pending.head().value("checked").toBool());
    b.receive({{"type", "ack"}, {"seq", 2}});
    CHECK(b.pending.isEmpty());
    auto solo = state;
    solo["mode"] = "solo";
    solo["players"] = QJsonArray{me};
    b.receive(solo);
    b.render(plugin);
    CHECK(plugin.error.isEmpty());
    CHECK(plugin.findChild<QLabel *>("title")->text().contains("SOLO"));
    auto diagonal = progress;
    for (int i : {0, 6, 12, 18, 24})
      diagonal[i] = 1;
    auto winner = me;
    winner["progress"] = diagonal;
    solo["players"] = QJsonArray{winner};
    solo["winner"] = "Sam";
    b.receive(solo);
    b.render(plugin);
    CHECK(plugin.findChild<QLabel *>("footer")->text().contains("Sam won"));
    CHECK(!plugin.findChild<QLabel *>("victory")->isHidden());
    CHECK(b.celebration.isActive() && b.celebration.interval() == 8000);
    CHECK(cell->cursor().shape() == Qt::ArrowCursor);
    QTest::mouseClick(cell, Qt::RightButton);
    CHECK(b.pending.isEmpty());
    b.render(plugin, false);
    CHECK(plugin.findChild<QLabel *>("victory")->isHidden());
    CHECK(cell->property("state") == "win");
    CHECK(plugin.findChild<QLabel *>("footer")->text().contains("Diagonal"));
    auto team = solo;
    team["mode"] = "coop";
    team["winner"] = "team";
    team["players"] = QJsonArray{winner, winner};
    b.receive(team);
    b.render(plugin, false);
    CHECK(plugin.findChild<QLabel *>("title")->text().contains("TEAM WIN"));
    auto rival = winner;
    rival["id"] = 1;
    rival["name"] = "Alex";
    auto duel = state;
    duel["mode"] = "versus";
    auto opponent = rival;
    auto almost = diagonal;
    almost[24] = 0;
    opponent["progress"] = progress;
    opponent["connected"] = true;
    duel["players"] = QJsonArray{me, opponent};
    b.receive(duel);
    CHECK(!b.activity.isActive());
    b.render(plugin, false);
    CHECK(plugin.findChild<QLabel *>("keyHelp")->isHidden());
    CHECK(!plugin.findChild<QLabel *>("keyYou")->isHidden());
    CHECK(!plugin.findChild<QLabel *>("keyRule")->isHidden());
    {
      QWidget settings;
      Plugin preview("plugins/bingo", api, false, animator,
                     {{"enabled", true}});
      preview.setParent(&settings);
      b.render(preview, false);
      auto *help = preview.findChild<QLabel *>("keyHelp");
      CHECK(!help->isHidden() && help->text().contains("Click to claim"));
    }
    opponent["progress"] = almost;
    duel["players"] = QJsonArray{me, opponent};
    b.receive(duel);
    plugin.place(plugin.original);
    b.render(plugin, false);
    auto *title = plugin.findChild<QLabel *>("title");
    auto *footer = plugin.findChild<QLabel *>("footer");
    auto label = [&](QString id) { return plugin.findChild<QLabel *>(id); };
    auto *stripe = label("markRival1_2");
    auto *flag = label("markFlag4_5");
    auto *banner = label("claimTitle");
    CHECK(plugin.error.isEmpty() && title->isHidden() && footer->isHidden());
    CHECK(!label("duel")->isHidden() && label("rivalName")->text() == "Alex");
    CHECK(label("yourScore")->text() == "1" &&
          label("rivalScore")->text() == "4");
    CHECK(!banner->isHidden() && banner->text() == "Alex claimed 3 squares");
    CHECK(label("claimDetail")->text() == "Alex needs Rule 1 to win");
    CHECK(b.activity.interval() == 5000);
    CHECK(label("cell24")->property("state") == "duelPoint");
    CHECK(!flag->isHidden() && label("markTop4_5")->isHidden());
    CHECK(flag->parentWidget()->childAt(flag->geometry().center()) ==
          label("cell24"));
    CHECK(label("cell6")->property("state") == "theirs");
    CHECK(!stripe->isHidden() && stripe->height() == label("cell6")->height());
    CHECK(stripe->geometry().right() == label("cell6")->geometry().right());
    CHECK(label("cell0")->property("state") == "shared");
    CHECK(!label("markRival0_1")->isHidden());
    CHECK(stripe->parentWidget()->childAt(stripe->geometry().center()) ==
          label("cell6"));
    CHECK(label("cell6")->cursor().shape() == Qt::PointingHandCursor);
    b.claimAlerts = false;
    b.render(plugin, false);
    CHECK(banner->isHidden() && !stripe->isHidden());
    CHECK(label("cell6")->property("state") == "theirs");
    CHECK(label("rivalScore")->text() == "4");
    b.claimAlerts = true;
    b.showActivity = false;
    b.render(plugin);
    CHECK(banner->isHidden() && stripe->isHidden() && flag->isHidden());
    CHECK(label("cell0")->property("state") == "duelDone");
    CHECK(label("keyBoth")->isHidden() && label("sampleBoth")->isHidden());
    CHECK(!label("keyHelp")->isHidden() && label("keyRival")->isHidden());
    b.showActivity = true;
    b.activity.stop();
    b.render(plugin, false);
    CHECK(banner->isHidden() && !stripe->isHidden());
    CHECK(label("cell6")->property("state") == "theirs");
    CHECK(!label("keyYou")->isHidden() && !label("keyRival")->isHidden());
    CHECK(label("keyHelp")->text() == "Alex needs Rule 1 to win");
    CHECK(!label("keyBoth")->isHidden() && !label("sampleBoth")->isHidden());
    auto *key = label("keyYou");
    const int legendY = key->y() + key->contentsRect().center().y();
    CHECK(legendY + key->fontMetrics().height() / 2 < label("keyBand")->y());
    // The guest sees the same card from the opposite side.
    Bingo guest;
    guest.opening = {{"type", "join"}};
    auto guestSession = session;
    guestSession["id"] = 1;
    guest.receive(guestSession);
    guest.receive(duel);
    guest.render(plugin, false);
    CHECK(label("yourScore")->text() == "4" &&
          label("rivalName")->text() == "Sam");
    CHECK(stripe->isHidden() &&
          label("cell6")->property("state") == "duelDone");
    CHECK(label("keyHelp")->text() == "You need Rule 1 to win");
    auto undone = almost;
    undone[6] = 0;
    opponent["progress"] = undone;
    duel["players"] = QJsonArray{me, opponent};
    b.receive(duel);
    b.render(plugin, false);
    CHECK(stripe->isHidden() && label("rivalScore")->text() == "3");
    opponent["progress"] = almost;
    duel["players"] = QJsonArray{me, opponent};
    b.receive(duel);
    b.render(plugin, false);
    CHECK(!banner->isHidden() && banner->text() == "Alex claimed Rule 1");
    opponent["connected"] = false;
    duel["players"] = QJsonArray{me, opponent};
    b.receive(duel);
    b.render(plugin);
    CHECK(banner->isHidden() && footer->text() == "Alex disconnected");
    opponent["connected"] = true;
    auto local = me;
    local["progress"] = almost;
    duel["players"] = QJsonArray{local, opponent};
    b.receive(duel);
    b.render(plugin);
    CHECK(footer->text() == "Alex reconnected");
    CHECK(!stripe->isHidden() && label("cell6")->property("state") == "shared");
    auto *last = plugin.findChild<QLabel *>("cell24");
    CHECK(last->property("state") == "duelPoint");
    CHECK(last->cursor().shape() == Qt::PointingHandCursor);
    b.activity.stop();
    b.render(plugin, false);
    CHECK(label("keyHelp")->text() == "You both need Rule 1 to win");

    // A winning move can already be claimed on the other player's card.
    auto held = progress;
    held[24] = 1;
    local["progress"] = held;
    duel["players"] = QJsonArray{local, opponent};
    auto wide = squares;
    wide[24] = QJsonObject{{"stat", "manual"},
                           {"target", 1},
                           {"label", "Opponents collide"},
                           {"shortLabel", "Opponents\ncollide"}};
    duel["card"] = wide;
    b.receive(duel);
    b.render(plugin, false);
    CHECK(last->property("state") == "heldTop");
    CHECK(flag->isHidden() && !label("markTop4_5")->isHidden());
    CHECK(label("keyHelp")->text() == "Alex needs Opponents collide to win");
    guest.receive(duel);
    guest.render(plugin, false);
    CHECK(last->property("state") == "duelTop");
    CHECK(!label("markRival4_5")->isHidden() &&
          !label("markTop4_5")->isHidden());
    duel["card"] = squares;
    local["progress"] = almost;
    duel["players"] = QJsonArray{local, opponent};
    duel["mode"] = "lockout";
    QJsonObject tied;
    for (int i = 0; i < 24; ++i)
      tied[QString::number(i)] = i % 2;
    duel["owners"] = tied;
    b.receive(duel);
    b.render(plugin, false);
    CHECK(!title->isHidden() && title->text() == "SUDDEN DEATH");
    CHECK(stripe->isHidden() && flag->isHidden() && label("markTop4_5")->isHidden());
    CHECK(label("duel")->isHidden());
    CHECK(last->property("state") == "claimPoint");
    CHECK(!b.activity.isActive());
    auto loss = solo;
    loss["mode"] = "versus";
    loss["players"] = QJsonArray{me, rival};
    loss["winner"] = "Alex";
    loss["rematchBy"] = -1;
    b.receive(state);
    b.receive(loss);
    b.render(plugin);
    CHECK(plugin.findChild<QLabel *>("victory")->isHidden());
    CHECK(plugin.findChild<QLabel *>("footer")->text().contains("Alex won"));
    CHECK(cell->property("state") == "rival");
    CHECK(b.impact.isActive());
    CHECK(b.celebration.isActive() &&
          b.celebration.interval() - b.impact.interval() == 8000);
    b.impact.stop();
    b.render(plugin);
    auto *defeat = plugin.findChild<QLabel *>("defeat");
    auto *recap = plugin.findChild<QLabel *>("recap");
    CHECK(!defeat->isHidden() && !recap->text().contains("one square"));
    CHECK(plugin.findChild<QLabel *>("champion")->text().contains("Alex wins"));
    auto close = me;
    diagonal[24] = 0;
    close["progress"] = diagonal;
    loss["players"] = QJsonArray{close, rival};
    b.receive(loss);
    b.render(plugin);
    CHECK(recap->text().contains("one square"));
    b.render(plugin, false);
    CHECK(defeat->isHidden());
    b.rematch();
    b.rematch();
    b.receive(loss);
    CHECK(b.pending.size() == 1 && b.pending.head().value("type") == "rematch");
    b.receive({{"type", "ack"}, {"seq", 3}});
    loss["rematchBy"] = 0;
    b.receive(loss);
    CHECK(b.requestedRematch());
    b.rematch();
    CHECK(b.pending.size() == 1 && !b.pending.head().value("checked").toBool());
    b.receive({{"type", "ack"}, {"seq", 4}});
    loss["rematchBy"] = -1;
    loss["mode"] = "lockout";
    QJsonObject owners;
    for (int i = 0; i < 13; ++i)
      owners[QString::number(i)] = 1;
    loss["owners"] = owners;
    b.receive(loss);
    b.render(plugin);
    CHECK(plugin.findChild<QLabel *>("footer")->text().contains("13 squares"));
    CHECK(cell->property("state") == "rival");
    CHECK(!recap->text().contains("one square"));
    for (int i = 13; i < 25; ++i)
      owners[QString::number(i)] = 0;
    loss["owners"] = owners;
    b.receive(loss);
    b.render(plugin);
    CHECK(recap->text().contains("one square"));
    b.match = "previous";
    state["mode"] = "lockout";
    state["owners"] = QJsonObject{{"0", 1}};
    b.receive(state);
    b.render(plugin);
    CHECK(b.match.isEmpty() && !b.celebration.isActive() && defeat->isHidden());
    CHECK(cell->property("state") == "locked");
    CHECK(plugin.error.isEmpty());

    auto tracked = squares;
    const QStringList kinds{"firstGoal", "fastGoal", "epicSave", "demolished",
                            "comeback",  "crossbar", "slowFinish", "shutout",
                            "myOwnGoal", "myTurtle", "myLowFive", "leadSevenOne"};
    for (int i = 0; i < kinds.size(); ++i)
      tracked[i] = QJsonObject{{"label", kinds[i]},
                               {"stat", "manual"},
                               {"detect", kinds[i]},
                               {"target", 1}};
    state["card"] = tracked;
    b.receive(state);
    api.player = "Steam|123|0";
    Events events;
    auto send = [&](QString name, QJsonObject data = {}) {
      data["MatchGuid"] = "private-match-id";
      profile.observe(name, data);
      b.observe(profile, events.process(api, name, data));
    };
    send("MatchCreated");
    send("MatchInitialized");
    send("RoundStarted");
    QJsonObject player{{"Name", "Andy"},
                       {"TeamNum", 0},
                       {"PrimaryId", api.player},
                       {"Goals", 2}};
    QJsonObject game{
        {"PlaylistId", 13}, {"bReplay", false}, {"bOvertime", true}};
    auto tick = [&] {
      send("UpdateState", {{"Game", game}, {"Players", QJsonArray{player}}});
    };
    tick();
    tick();
    CHECK(b.pending.size() == 1);
    auto data = b.pending.head();
    CHECK(data.value("stats").toObject().value("goals") == 2);
    CHECK(data.value("stats").toObject().value("overtime").toBool());
    CHECK(!QJsonDocument(data).toJson().contains("private-match-id"));
    CHECK(!QJsonDocument(data).toJson().contains("Steam"));
    game["bReplay"] = true;
    player["Goals"] = 7;
    tick();
    CHECK(b.pending.size() == 1);
    game["bReplay"] = false;
    player["Goals"] = 2;
    tick();
    send("StatfeedEvent",
         {{"EventName", "EpicSave"},
          {"MainTarget", QJsonObject{{"PrimaryId", "Steam|456|0"}}}});
    CHECK(b.detected.isEmpty());
    send("StatfeedEvent", {{"EventName", "EpicSave"}, {"MainTarget", player}});
    send("StatfeedEvent", {{"EventName", "EpicSave"}, {"MainTarget", player}});
    CHECK(b.detected == QJsonArray{2});
    game["bOvertime"] = false;
    tick();
    send("GoalScored", {{"Scorer", player}, {"GoalSpeed", 105}});
    CHECK(b.detected.contains(0) && b.detected.contains(1));
    send("StatfeedEvent",
         {{"EventName", "Demolish"}, {"SecondaryTarget", player}});
    CHECK(b.detected.contains(3));
    auto score = [&](int blue, int orange) {
      game["Teams"] = QJsonArray{QJsonObject{{"TeamNum", 1}, {"Score", orange}},
                                 QJsonObject{{"TeamNum", 0}, {"Score", blue}}};
      tick();
    };
    score(0, 2);
    score(2, 2);
    CHECK(b.detected.contains(4));
    send("CrossbarHit", {{"BallLastTouch", QJsonObject{{"Player", player}}}});
    CHECK(b.detected.contains(5));
    send("GoalScored", {{"Scorer", player}, {"GoalSpeed", 20}});
    send("GoalScored", {{"Scorer", QJsonObject{{"PrimaryId", "Steam|456|0"}}},
                        {"GoalSpeed", 19}});
    CHECK(!b.detected.contains(6));
    send("GoalScored", {{"Scorer", player}, {"GoalSpeed", 19}});
    CHECK(b.detected.contains(6));
    QJsonObject otherPlayer{{"PrimaryId", "Steam|456|0"}};
    for (auto name : {"OwnGoal", "TurtleGoal", "LowFive"})
      send("StatfeedEvent", {{"EventName", name}, {"MainTarget", otherPlayer}});
    score(1, 7);
    CHECK(b.detected.size() == 7);
    send("StatfeedEvent", {{"EventName", "OwnGoal"}, {"MainTarget", player}});
    CHECK(b.detected.contains(8));
    send("StatfeedEvent", {{"EventName", "TurtleGoal"}, {"MainTarget", player}});
    CHECK(b.detected.contains(9));
    send("StatfeedEvent", {{"EventName", "LowFive"}, {"MainTarget", otherPlayer},
                           {"SecondaryTarget", player}});
    CHECK(b.detected.contains(10));
    score(7, 1);
    CHECK(b.detected.contains(11));
    CHECK(b.pending.last().value("detected").toArray().size() == 11);
    CHECK(!QJsonDocument(b.pending.last()).toJson().contains("Steam"));
    send("MatchEnded", {{"WinnerTeamNum", 0}});
    CHECK(!b.detected.contains(7));
    CHECK(b.pending.size() == 2 &&
          b.pending.last().value("stats").toObject().value("won").toBool());
    b.leave();
    CHECK(!b.active() && b.pending.isEmpty() && !b.playing());
  }
};

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setApplicationVersion(RLO_VERSION);
  BingoTest::automaticPlays();
  BingoTest::run();
  if (auto bridge = qEnvironmentVariable("TEST_BINGO_BRIDGE");
      !bridge.isEmpty())
    BingoTest::integration(bridge);
}
