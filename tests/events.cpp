#include "events.h"
#include <QCoreApplication>

#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("Failed at line %d: %s", __LINE__, #x);                           \
  } while (false)

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  Profile profile(":memory:");
  auto &api = profile.api;
  api.player = "Steam|123|0";
  Events events;
  QSet<QString> seen;
  QJsonObject result;
  QString phase = "none";
  QJsonObject me{{"Name", "Twin"}, {"PrimaryId", api.player}, {"TeamNum", 0}};
  QJsonObject other{
      {"Name", "Twin"}, {"PrimaryId", "Epic|321|0"}, {"TeamNum", 1}};
  QJsonObject game;
  QString guid = "a";
  auto send = [&](QString name, QJsonObject data = {}) {
    if (name != "Disconnected" && !data.contains("MatchGuid"))
      data["MatchGuid"] = guid;
    profile.observe(name, data);
    auto batch = events.process(api, name, data);
    QStringList names;
    for (const auto &e : batch) {
      CHECK(Events::names().contains(e.name));
      if (e.name == "MatchPhaseChanged") {
        CHECK(e.data["previousPhase"] == phase);
        CHECK(e.data["phase"] != phase);
        phase = e.data["phase"].toString();
        CHECK(Events::match(api)["phase"] == phase);
      } else
        names << e.name;
      seen.insert(e.name);
      if (e.name == "MatchEnded")
        result = e.data;
    }
    CHECK(api.phase == phase);
    return names.join(",");
  };
  auto tick = [&](int blue, int orange) {
    game["Teams"] = QJsonArray{QJsonObject{{"TeamNum", 1}, {"Score", orange}},
                               QJsonObject{{"TeamNum", 0}, {"Score", blue}}};
    return send("UpdateState",
                {{"Game", game}, {"Players", QJsonArray{me, other}}});
  };
  CHECK(send("Connected") == "Connected");
  CHECK(send("HistoryReset") == "HistoryReset");
  CHECK(send("IdentityChanged") == "IdentityChanged");
  CHECK(send("MatchCreated") == "MatchCreated");
  CHECK(phase == "lobby");
  CHECK(send("MatchInitialized") == "MatchStarted");
  CHECK(phase == "countdown");
  CHECK(send("CountdownBegin") == "CountdownStarted");
  CHECK(send("RoundStarted") == "RoundStarted");
  CHECK(phase == "live");
  CHECK(send("MatchPaused") == "MatchPaused" && phase == "paused");
  CHECK(send("MatchUnpaused") == "MatchResumed" && phase == "live");
  CHECK(tick(0, 0) == "StateUpdated,OpponentEncountered");
  CHECK(tick(0, 0) == "StateUpdated");
  CHECK(!Events::player(api, {{"Name", "Twin"}}).contains("id"));
  CHECK(
      Events::player(api, {{"Name", "Twin"}, {"TeamNum", 0}})["isMe"].toBool());
  CHECK(Events::player(api, other)["isOpponent"].toBool());
  CHECK(Events::player(api, other)["previousMatches"].toInt(-1) == 0);
  me["Shots"] = 1;
  me["Boost"] = 20;
  game["Ball"] = QJsonObject{{"TeamNum", 0}};
  CHECK(tick(0, 0) == "StateUpdated");
  me["Shots"] = 2;
  me["Boost"] = 0;
  game["Ball"] = QJsonObject{{"TeamNum", 1}};
  CHECK(tick(0, 0) == "StateUpdated,PossessionChanged,PlayerStatsChanged,"
                      "BoostConsumed,BoostDepleted");
  me["Boost"] = 100;
  CHECK(tick(0, 0) == "StateUpdated,BoostFull");
  me["bDemolished"] = true;
  CHECK(tick(0, 0) == "StateUpdated");
  me["bDemolished"] = false;
  me["Boost"] = 33;
  CHECK(tick(0, 0) == "StateUpdated,PlayerRespawned");
  me.remove("Boost");
  CHECK(tick(0, 0) == "StateUpdated");
  CHECK(send("BallHit") == "BallHit,FirstTouch");
  CHECK(send("BallHit") == "BallHit");
  CHECK(send("GoalScored", {{"MatchGuid", "old"}}).isEmpty());
  CHECK(send("StatfeedEvent", {{"EventName", "Demolish"}}) ==
        "PlayerDemolished");
  CHECK(send("StatfeedEvent", {{"EventName", "EpicSave"}}) == "EpicSave");
  CHECK(send("StatfeedEvent", {{"EventName", "MatchWon"}}) == "StatAwarded");
  for (QString stat :
       {"Shot",       "Save",          "Assist",      "Center",
        "Clear",      "BicycleHit",    "FlipReset",   "HatTrick",
        "AerialGoal", "BackwardsGoal", "BicycleGoal", "LongGoal",
        "TurtleGoal", "OvertimeGoal",  "PoolShot",    "HoopsSwishGoal",
        "OwnGoal",    "MVP",           "Playmaker",   "Savior",
        "LowFive",    "HighFive"})
    CHECK(send("StatfeedEvent", {{"EventName", stat}, {"MainTarget", me}}) ==
          stat);
  for (QString name : {"ClockUpdatedSeconds", "PlayerJoined", "PlayerLeft",
                       "BoostPickup", "CrossbarHit"})
    CHECK(!send(name).isEmpty());
  CHECK(send("GoalScored") == "GoalScored,FirstGoal");
  CHECK(send("GoalScored") == "GoalScored");
  CHECK(send("GoalReplayStart") == "GoalReplayStarted" && phase == "replay");
  CHECK(send("GoalReplayWillEnd") == "GoalReplayWillEnd");
  CHECK(send("GoalReplayEnd") == "GoalReplayEnded");
  CHECK(send("CountdownBegin") == "CountdownStarted");
  CHECK(send("RoundStarted") == "RoundStarted");
  CHECK(send("BallHit") == "BallHit,FirstTouch");
  QJsonObject demo{{"EventName", "Demolish"},
                   {"MainTarget", me},
                   {"SecondaryTarget", other}};
  CHECK(send("StatfeedEvent", demo) == "PlayerDemolished");
  CHECK(send("StatfeedEvent", demo) == "PlayerDemolished");
  CHECK(send("BallHit", {{"Players", QJsonArray{other}}}) == "BallHit");
  CHECK(tick(1, 0) == "StateUpdated,TeamScoreChanged,LeadChanged");
  game["bReplay"] = true;
  CHECK(tick(0, 0) == "StateUpdated");
  CHECK(send("GoalScored").isEmpty());
  CHECK(send("StatfeedEvent", {{"EventName", "AerialGoal"}}).isEmpty());
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 0}}).isEmpty());
  game["bReplay"] = false;
  CHECK(tick(1, 0) == "StateUpdated");
  CHECK(tick(1, 1) == "StateUpdated,TeamScoreChanged,ScoreEqualized");
  game["bOvertime"] = true;
  CHECK(tick(1, 1) == "StateUpdated,OvertimeStarted");
  CHECK(send("Disconnected") == "Disconnected" && phase == "none");
  CHECK(tick(1, 1) == "StateUpdated");
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 0}}) == "MatchEnded");
  CHECK(result["won"].toBool() && phase == "ended");
  CHECK(send("PodiumStart") == "PodiumStarted" && phase == "podium");
  CHECK(send("StatfeedEvent", {{"EventName", "MVP"}}) == "MVP");
  CHECK(send("MatchEnded").isEmpty());
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  CHECK(send("RoundStarted") == "MatchStarted,RoundStarted");
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 0}}) == "MatchEnded");
  CHECK(!result.contains("won"));
  guid = "b";
  tick(1, 2);
  CHECK(phase == "unknown");
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 1}}) == "MatchEnded");
  CHECK(result["won"].isBool() && !result["won"].toBool());
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  guid = "c";
  CHECK(send("RoundStarted") == "MatchStarted,RoundStarted");
  CHECK(send("MatchDestroyed", {{"MatchGuid", "old"}}).isEmpty());
  CHECK(send("MatchDestroyed") == "MatchAbandoned,MatchDestroyed" &&
        phase == "none");
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  CHECK(send("MatchCreated") == "MatchCreated");
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  send("MatchInitialized");
  send("Disconnected");
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  send("MatchInitialized");
  game["bHasWinner"] = true;
  tick(2, 1);
  CHECK(phase == "ended");
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  game = {};
  CHECK(send("ReplayCreated") == "ReplayCreated" && phase == "replay");
  CHECK(tick(0, 0) == "StateUpdated" && api.opponents.isEmpty());
  CHECK(send("GoalScored").isEmpty());
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  tick(2, 1);
  CHECK(phase == "unknown");
  send("RoundStarted");
  CHECK(send("GoalScored") == "GoalScored");
  send("MatchDestroyed");
  send("MatchInitialized");
  send("RoundStarted");
  tick(0, 0);
  tick(1, 0);
  send("CountdownBegin");
  send("RoundStarted");
  CHECK(send("GoalScored") == "GoalScored");
  send("MatchDestroyed");
  guid.clear();
  send("MatchInitialized");
  send("RoundStarted");
  CHECK(send("GoalScored") == "GoalScored,FirstGoal");
  CHECK(send("MatchDestroyed") == "MatchAbandoned,MatchDestroyed");
  CHECK(seen.size() == Events::names().size());
}
