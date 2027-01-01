#include "bingo.h"
#include "check.h"
#include "events.h"
#include "plugin.h"
#include <QApplication>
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
    server.closeWriteChannel();
    CHECK(server.waitForFinished(3000));
  }
  static void run() {
    Bingo b;
    b.enter("ws://example.com", "A", "coop", {});
    CHECK(!b.active());
    b.enter("wss://example.com", "A", "join", "123");
    CHECK(!b.active());
    b.opening = {{"type", "create"}};
    QJsonObject session{{"type", "session"},
                        {"id", 0},
                        {"seq", 0},
                        {"code", "ABC234"},
                        {"token", "secret"}};
    b.receive(session);
    CHECK(b.host() && b.opening.value("type") == "resume");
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
    solo["winner"] = "Sam";
    b.receive(solo);
    b.render(plugin);
    CHECK(plugin.findChild<QLabel *>("footer")->text().contains("Sam won"));
    state["mode"] = "lockout";
    state["owners"] = QJsonObject{{"0", 1}};
    b.receive(state);
    b.render(plugin);
    CHECK(cell->property("state") == "locked");
    CHECK(plugin.error.isEmpty());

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
    send("MatchEnded", {{"WinnerTeamNum", 0}});
    CHECK(b.pending.size() == 2 &&
          b.pending.last().value("stats").toObject().value("won").toBool());
    b.leave();
    CHECK(!b.active() && b.pending.isEmpty() && !b.playing());
  }
};

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  BingoTest::run();
  if (auto bridge = qEnvironmentVariable("TEST_BINGO_BRIDGE");
      !bridge.isEmpty())
    BingoTest::integration(bridge);
}
