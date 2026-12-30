#include "api.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("Failed at line %d: %s", __LINE__, #x);                           \
  } while (false)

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
  {
    Profile p(file);
    p.observe("UpdateState", data);
    CHECK(p.api.me.isEmpty() && p.api.opponents.isEmpty());
    CHECK(p.playerChoices().contains(""));
    CHECK(!p.console("player.list").contains("Unknown"));
    CHECK(p.playerChoices().size() == 3);
    CHECK(p.playerChoices()["1"].contains("Steam|123|1"));
    CHECK(p.playerChoices()["2"].contains("Epic|456|0"));
    p.console("player.select 1");
    CHECK(p.api.me == me && p.api.opponents.size() == 1);
    CHECK(p.api.opponents["Epic|456|0"].toInt(-1) == 0);
    p.observe("UpdateState", data);
    p.observe("Disconnected", {});
    CHECK(p.api.me.isEmpty());
  }
  QSqlDatabase::removeDatabase("qt_sql_default_connection");
  Profile p(file);
  CHECK(p.api.player == "Steam|123|1");
  p.observe("UpdateState", data);
  CHECK(p.api.opponents["Epic|456|0"].toInt(-1) == 0);
  data["MatchGuid"] = "goal-replay";
  data["Game"] = QJsonObject{{"bReplay", true}};
  p.observe("UpdateState", data);
  CHECK(p.api.opponents.isEmpty());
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
  CHECK(!p.resetHistory());
  CHECK(p.api.me.isEmpty() && p.api.player.isEmpty());
  CHECK(p.resetAll());
  p.console("player.list");
  p.console("player.select 1");
  CHECK(p.api.opponents["Steam|123|1"].toInt(-1) == 0);
  QJsonObject sent;
  p.api.transmit = [&](const QByteArray &wire) {
    sent = QJsonDocument::fromJson(wire).object();
    return true;
  };
  auto check = [&](QString name, QJsonObject args) {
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
