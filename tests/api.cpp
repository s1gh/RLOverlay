#include "api.h"
#include "check.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QTest>

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  CHECK(Api::decode(R"({"event":"replaywillend","data":"{}"})").name ==
        "GoalReplayWillEnd");
  CHECK(Api::decode(R"({"Event":"UpdateState","Data":[]})").name.isEmpty());
  CHECK(
      Api::decode(R"({"Event":"UpdateState","Data":"broken"})").name.isEmpty());
  CHECK(Api::decode(R"({"Event":"IdentityChanged","Data":{}})").name.isEmpty());
  QTemporaryDir dir;
  CHECK(dir.isValid());
  auto file = dir.filePath("profile.sqlite");
  QJsonObject me{
      {"Name", "Twin"}, {"PrimaryId", "Steam|123|1"}, {"TeamNum", 0}};
  QJsonObject rival{
      {"Name", "Twin"}, {"PrimaryId", "Epic|456|0"}, {"TeamNum", 1}};
  QJsonObject other{{"PrimaryId", "Steam|123|0"}, {"TeamNum", 0}};
  QJsonObject bot{{"PrimaryId", "Unknown|0|0"}, {"TeamNum", 1}};
  QJsonObject data{{"MatchGuid", "one"},
                   {"Players", QJsonArray{bot, me, rival, other}}};
  // A selection saved before display names were persisted must survive upgrade.
  const auto legacy = dir.filePath("legacy.sqlite");
  {
    auto db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(legacy);
    CHECK(db.open());
    QSqlQuery q(db);
    CHECK(q.exec("CREATE TABLE identity(slot INTEGER PRIMARY KEY, player TEXT "
                 "NOT NULL)"));
    CHECK(q.exec("INSERT INTO identity VALUES(1,'Steam|123|1')"));
  }
  QSqlDatabase::removeDatabase("qt_sql_default_connection");
  {
    Profile p(legacy);
    CHECK(p.api.player == "Steam|123|1" && p.playerName().isEmpty());
    p.observe("UpdateState", data);
    CHECK(p.playerName() == "Twin");
    auto renamed = me;
    renamed["Name"] = "Alex";
    p.observe("UpdateState", {{"Players", QJsonArray{renamed}}});
  }
  QSqlDatabase::removeDatabase("qt_sql_default_connection");
  {
    Profile p(legacy);
    CHECK(p.playerName() == "Alex" && p.api.me.isEmpty());
    CHECK(p.selectAccount({}).isEmpty());
  }
  QSqlDatabase::removeDatabase("qt_sql_default_connection");
  {
    Profile p(legacy);
    CHECK(p.api.player.isEmpty() && p.playerName().isEmpty());
  }
  QSqlDatabase::removeDatabase("qt_sql_default_connection");
  {
    Profile p(file);
    CHECK(p.console("player.list").contains("Free Play"));
    CHECK(p.console("player.status").contains("Free Play"));
    CHECK(p.playerStatus(true).isEmpty());
    p.observe("UpdateState", data);
    CHECK(p.api.me.isEmpty() && p.api.opponents.isEmpty());
    auto ambiguous = data;
    auto markedBot = rival;
    markedBot["bBot"] = true;
    ambiguous["Players"] = QJsonArray{me, me, markedBot, other};
    p.observe("UpdateState", ambiguous);
    CHECK(p.accounts().size() == 1 &&
          p.accounts().first().first == "Steam|123|0");
    CHECK(!p.selectAccount("Steam|123|1").isEmpty());
    CHECK(!p.selectAccount("Epic|456|0").isEmpty());
    p.observe("ReplayCreated", {{"MatchGuid", "one"}});
    p.observe("UpdateState", data);
    CHECK(p.accounts().isEmpty() &&
          p.console("player.list").contains("replay"));
    CHECK(!p.selectAccount("Steam|123|1").isEmpty());
    p.observe("MatchCreated", {});
    p.observe("UpdateState", data);
    CHECK(p.playerChoices().contains(""));
    CHECK(p.accounts().size() == 3);
    CHECK(!p.selectAccount("Unknown|0|0").isEmpty());
    CHECK(!p.console("player.list").contains("Unknown"));
    CHECK(p.playerChoices().size() == 3);
    CHECK(p.playerChoices()["1"].contains("Steam|123|1"));
    CHECK(p.playerChoices()["2"].contains("Epic|456|0"));
    p.observe("UpdateState", ambiguous);
    CHECK(!p.playerChoices().contains("1") && !p.playerChoices().contains("2"));
    p.console("player.select 1");
    CHECK(p.api.player.isEmpty());
    p.observe("UpdateState", data);
    CHECK(p.console("player.select 1") == "Playing as Twin (Steam).");
    CHECK(p.playerStatus(true).isEmpty());
    CHECK(p.api.me == me && p.api.opponents.size() == 1);
    CHECK(p.api.opponents["Epic|456|0"].toInt(-1) == 0);
    {
      auto otherDb = QSqlDatabase::addDatabase("QSQLITE", "locking-writer");
      otherDb.setDatabaseName(file);
      CHECK(otherDb.open());
      QSqlQuery lock(otherDb);
      CHECK(lock.exec("BEGIN IMMEDIATE"));
      auto guest = rival;
      guest["PrimaryId"] = "Epic|789|0";
      auto joined = data;
      auto renamed = me;
      renamed["Name"] = "Changed under lock";
      joined["Players"] = QJsonArray{renamed, guest};
      QSqlQuery timeout;
      CHECK(timeout.exec("PRAGMA busy_timeout=1500"));
      timeout.finish();
      QElapsedTimer elapsed;
      elapsed.start();
      p.observe("UpdateState", joined);
      CHECK(p.playerName() == "Changed under lock");
      p.api.mode = "match";
      p.api.spectating = true;
      CHECK(p.rememberFinish());
      QCoreApplication::processEvents();
      CHECK(elapsed.elapsed() < 500 && p.api.opponents.isEmpty());
      CHECK(timeout.exec("PRAGMA busy_timeout") && timeout.next());
      CHECK(timeout.value(0).toInt() == 1500);
      timeout.finish();
      CHECK(lock.exec("ROLLBACK"));
      CHECK(QTest::qWaitFor(
          [&] {
            QSqlQuery check(otherDb);
            return check.exec("SELECT display_name,match_id FROM "
                              "identity,last_finish") &&
                   check.next() &&
                   check.value(0).toString() == "Changed under lock" &&
                   check.value(1).toString() == "one";
          },
          2000));
      p.observe("UpdateState", joined);
      CHECK(p.api.opponents["Epic|789|0"].toInt(-1) == 0);
    }
    QSqlDatabase::removeDatabase("locking-writer");
    auto missing = data;
    missing["Players"] = QJsonArray{rival, other};
    p.observe("UpdateState", missing);
    CHECK(p.api.me.isEmpty() && p.api.player == "Steam|123|1");
    const auto absent = p.playerStatus(true);
    CHECK(absent.contains("isn't in the current roster") &&
          !absent.contains("123"));
    p.observe("UpdateState", missing);
    CHECK(p.playerStatus(true).isEmpty());
    CHECK(p.console("player.status") == absent);
    p.observe("UpdateState", ambiguous);
    CHECK(p.api.me.isEmpty());
    p.observe("UpdateState", data);
    CHECK(p.api.me == me);
    CHECK(p.playerStatus(true) == "Playing as Twin (Steam).");
    p.api.mode = "match";
    p.api.spectating = true;
    CHECK(!p.rememberFinish());
    p.observe("Disconnected", {});
    CHECK(p.console("player.status").contains("Waiting for game data"));
    CHECK(p.api.me.isEmpty());
  }
  QSqlDatabase::removeDatabase("qt_sql_default_connection");
  Profile p(file);
  CHECK(p.api.finishedId == "one" && p.api.finishedSpectating);
  CHECK(p.playerName() == "Twin" && p.api.me.isEmpty());
  p.observe("UpdateState", data);
  p.api.mode = "match";
  CHECK(!p.rememberFinish());
  p.observe("Disconnected", {});
  CHECK(p.api.player == "Steam|123|1");
  const auto waiting = p.console("player.status");
  CHECK(waiting == "Account saved. Waiting for game data.");
  CHECK(p.playerStatus(true).isEmpty());
  p.observe("UpdateState", {{"Players", QJsonArray{bot}}});
  CHECK(p.playerStatus(true).isEmpty() &&
        p.console("player.status") == waiting);
  p.observe("UpdateState", data);
  CHECK(p.playerStatus(true) == "Playing as Twin (Steam).");
  p.observe("UpdateState", data);
  CHECK(p.playerStatus(true).isEmpty());
  CHECK(p.console("player.status") == "Playing as Twin (Steam).");
  p.observe("UpdateState", {{"Players", QJsonArray{}}});
  CHECK(p.playerStatus(true).isEmpty());
  p.observe("UpdateState", data);
  CHECK(p.playerStatus(true).isEmpty());
  CHECK(p.api.opponents["Epic|456|0"].toInt(-1) == 0);
  data["MatchGuid"] = "goal-replay";
  data["Game"] = QJsonObject{{"bReplay", true}};
  p.observe("UpdateState", data);
  CHECK(p.api.opponents.isEmpty());
  CHECK(p.accounts().isEmpty());
  CHECK(!p.selectAccount("Epic|456|0").isEmpty());
  CHECK(p.api.player == "Steam|123|1");
  data.remove("Game");
  data["MatchGuid"] = "two";
  me["Name"] = "Renamed";
  data["Players"] = QJsonArray{rival, me};
  p.observe("UpdateState", data);
  CHECK(p.api.me == me && p.api.opponents["Epic|456|0"].toInt(-1) == 1);
  // Both players have history. Clearing one must not clear the other.
  p.console("player.list");
  p.console("player.select 1");
  CHECK(p.api.player == "Epic|456|0");
  p.observe("UpdateState", data);
  data["MatchGuid"] = "three";
  p.observe("UpdateState", data);
  CHECK(p.api.opponents["Steam|123|1"].toInt(-1) == 1);
  p.console("player.list");
  p.console("player.select 2");
  CHECK(p.resetHistory());
  CHECK(p.api.player == "Steam|123|1" &&
        p.api.opponents["Epic|456|0"].toInt(-1) == 0);
  p.console("player.list");
  p.console("player.select 1");
  CHECK(p.api.opponents["Steam|123|1"].toInt(-1) == 1);
  p.console("player.clear");
  CHECK(p.playerName().isEmpty());
  CHECK(!p.resetHistory());
  CHECK(p.api.me.isEmpty() && p.api.player.isEmpty());
  CHECK(p.playerStatus(true).isEmpty());
  CHECK(p.console("player.status").startsWith("No player selected"));
  CHECK(p.resetAll());
  CHECK(p.api.finishedId.isEmpty());
  p.console("player.list");
  p.console("player.select 1");
  CHECK(p.api.opponents["Steam|123|1"].toInt(-1) == 0);
  p.observe("ReplayCreated", {});
  p.observe("UpdateState", data);
  CHECK(p.playerStatus(true).isEmpty());
  CHECK(p.console("player.status").contains("Watching a replay"));
  p.observe("MatchDestroyed", {});
  CHECK(p.playerName() == "Twin" && p.api.me.isEmpty());
  CHECK(p.console("player.status") == waiting);
  p.observe("UpdateState", data);
  CHECK(p.playerStatus(true) == "Playing as Twin (Epic).");
  QJsonObject sent;
  p.api.transmit = [&](const QByteArray &wire) {
    sent = QJsonDocument::fromJson(wire).object();
    return true;
  };
  QFile sdk("sdk/rloverlay.lua");
  CHECK(sdk.open(QIODevice::ReadOnly));
  const auto declarations = QString::fromUtf8(sdk.readAll());
  auto check = [&](QString name, QJsonObject args) {
    CHECK(
        declarations.contains("@overload fun(name: \"" + name + "\", args: "));
    CHECK(p.api.command(name, args).isEmpty());
    CHECK(sent["Command"] == name && sent["Data"].toObject() == args);
    CHECK(!p.api.command(name, {}).isEmpty());
  };
  check("ChangePOV", {{"Focus", "1"}, {"Perspective", "Fly"}});
  check("LoadReplay", {{"Path", "game.replay"}});
  check("SeekReplay", {{"TimeSeconds", 2.5}});
  check("SetGameSpeed", {{"Speed", 0.5}});
  check("SetHUDVisibility", {{"bVisible", false}});
  check("SetMatchPaused", {{"bPaused", true}});
  CHECK(!p.api.command("SetGameSpeed", {{"Speed", -1}}).isEmpty());
  CHECK(!p.api.command("ChangePOV", {{"Focus", "bogus"}}).isEmpty());
  CHECK(!p.api.command("SeekReplay", {{"Frame", 2.5}}).isEmpty());
}
