#include "events.h"
#include "check.h"
#include <QCoreApplication>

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
  CHECK(!Events::player(api, {{"TeamNum", 255}}).contains("team"));
  CHECK(Events::match(api)["mode"] == "unknown");
  guid.clear();
  game = {{"PlaylistId", 9}, {"TimeSeconds", 0}};
  tick(0, 0);
  CHECK(api.mode == "freeplay" && Events::match(api)["playlistId"] == 9);
  game["PlaylistId"] = 21;
  game["bReplay"] = true;
  CHECK(tick(0, 0).contains("MatchChanged"));
  CHECK(api.mode == "training");
  send("MatchDestroyed");
  CHECK(api.mode == "menu");
  game = {{"PlaylistId", 6}, {"TimeSeconds", 2}, {"bReplay", true}};
  guid = "playback";
  tick(1, 0);
  CHECK(api.mode == "replay" && !api.historyReplay);
  send("GoalReplayStart");
  tick(1, 0);
  CHECK(api.mode == "match" && api.phase == "replay");
  send("MatchDestroyed");
  game = {};
  guid = "a";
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
  CHECK(tick(0, 0) == "StateUpdated,MatchChanged,TeamShotsChanged,"
                      "OpponentsChanged,RosterChanged,OpponentEncountered");
  CHECK(tick(0, 0) == "StateUpdated");
  CHECK(!Events::player(api, {{"Name", "Twin"}}).contains("id"));
  CHECK(
      Events::player(api, {{"Name", "Twin"}, {"TeamNum", 0}})["isMe"].toBool());
  CHECK(Events::player(api, other)["isOpponent"].toBool());
  CHECK(Events::player(api, other)["platform"] == "Epic");
  CHECK(Events::player(api, other)["previousMatches"].toInt(-1) == 0);
  me["Shots"] = 1;
  me["Boost"] = 20;
  game["Ball"] = QJsonObject{{"TeamNum", 0}};
  CHECK(tick(0, 0) == "StateUpdated,TeamShotsChanged");
  me["Shots"] = 2;
  me["Boost"] = 0;
  game["Ball"] = QJsonObject{{"TeamNum", 1}};
  CHECK(tick(0, 0) ==
        "StateUpdated,TeamShotsChanged,PossessionChanged,PlayerStatsChanged,"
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
  CHECK(tick(1, 0) == "StateUpdated,MatchChanged,TeamScoreChanged,LeadChanged");
  game["bReplay"] = true;
  CHECK(tick(0, 0) == "StateUpdated,MatchChanged");
  CHECK(send("GoalScored").isEmpty());
  CHECK(send("StatfeedEvent", {{"EventName", "AerialGoal"}}).isEmpty());
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 0}}).isEmpty());
  game["bReplay"] = false;
  CHECK(tick(1, 0) == "StateUpdated,MatchChanged,TeamShotsChanged,"
                      "OpponentsChanged,RosterChanged");
  CHECK(tick(1, 1) ==
        "StateUpdated,MatchChanged,TeamScoreChanged,ScoreEqualized");
  game["bOvertime"] = true;
  CHECK(tick(1, 1) == "StateUpdated,MatchChanged,OvertimeStarted");
  CHECK(!events.startEvents().isEmpty());
  CHECK(send("Disconnected") == "Disconnected" && phase == "none");
  CHECK(events.startEvents().isEmpty());
  CHECK(api.mode == "unknown");
  CHECK(tick(1, 1) == "StateUpdated,MatchChanged,TeamShotsChanged,"
                      "OpponentsChanged,RosterChanged");
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 0}}) == "MatchEnded,MatchResult");
  CHECK(result["won"].toBool() && phase == "ended");
  game["bReplay"] = true;
  game["bHasWinner"] = true;
  tick(1, 1);
  CHECK(api.mode == "match" && phase == "ended" && api.onTeam);
  game["bHasWinner"] = false;
  CHECK(send("PodiumStart") == "PodiumStarted" && phase == "podium");
  CHECK(send("GoalReplayStart").isEmpty());
  game["bReplay"] = true;
  const auto liveShots = me.value("Shots");
  me["Shots"] = 9;
  CHECK(!tick(0, 0).contains("TeamShotsChanged"));
  CHECK(phase == "podium" && api.mode == "match");
  CHECK(!Events::match(api)["isReplay"].toBool());
  CHECK(api.state["Game"].toObject()["bReplay"].toBool());
  CHECK(send("GoalReplayEnd").isEmpty());
  game["bReplay"] = false;
  me["Shots"] = liveShots;
  CHECK(!tick(1, 1).contains("RosterChanged"));
  CHECK(phase == "podium");
  CHECK(send("StatfeedEvent", {{"EventName", "MVP"}}) == "MVP");
  CHECK(send("MatchEnded").isEmpty());
  CHECK(send("MatchDestroyed") == "MatchDestroyed");
  CHECK(send("RoundStarted") == "MatchStarted,RoundStarted");
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 0}}) == "MatchEnded");
  CHECK(!result.contains("won"));
  guid = "b";
  tick(1, 2);
  CHECK(phase == "unknown");
  CHECK(send("MatchEnded", {{"WinnerTeamNum", 1}}) == "MatchEnded,MatchResult");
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
  CHECK(events.startEvents() == QStringList{"ReplayCreated"});
  CHECK(api.mode == "replay" && api.historyReplay);
  CHECK(tick(0, 0) == "StateUpdated,MatchChanged,TeamShotsChanged" &&
        api.opponents.isEmpty());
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

  guid = "overtime-result";
  game = {{"PlaylistId", 6},
          {"bOvertime", true},
          {"Ball", QJsonObject{{"Speed", 128}}}};
  tick(0, 0);
  auto ball = events.updates(api);
  CHECK(ball.first().data.value("ballSpeed") == 128);
  CHECK(send("GoalScored", {{"Scorer", me}}).contains("MatchResult"));
  CHECK(!send("MatchEnded", {{"WinnerTeamNum", 0}}).contains("MatchResult"));
  send("MatchDestroyed");
  guid = "saved";
  send("ReplayCreated");
  game = {{"bReplay", true}};
  CHECK(tick(1, 0).contains("TeamShotsChanged"));
  CHECK(!send("MatchEnded", {{"WinnerTeamNum", 1}}).contains("MatchResult"));
  send("MatchDestroyed");

  // An account never seen on the field may simply be the wrong account.
  // Spectator fields count even when their values are false.
  guid = "spectator";
  game = {{"PlaylistId", 6}};
  QJsonObject watching{{"Game", game}, {"Players", QJsonArray{other}}};
  send("UpdateState", watching);
  CHECK(!api.spectating);
  other["bHasCar"] = false;
  watching["Players"] = QJsonArray{other};
  CHECK(send("UpdateState", watching).contains("MatchChanged"));
  CHECK(Events::match(api)["isSpectating"].toBool());
  QJsonObject choosing{{"Game", game}, {"Players", QJsonArray{}}};
  send("UpdateState", choosing);
  CHECK(api.spectating);
  send("GoalReplayStart");
  game["bReplay"] = true;
  tick(1, 0);
  CHECK(api.spectating);
  send("GoalReplayEnd");
  game["bReplay"] = false;
  tick(1, 0);
  CHECK(!api.spectating);
  send("UpdateState", choosing);
  CHECK(!api.spectating);
  other.remove("bHasCar");
  choosing["Players"] = QJsonArray{other};
  send("UpdateState", choosing);
  CHECK(api.spectating);
  send("MatchEnded", {{"WinnerTeamNum", 0}});
  CHECK(!result.contains("won"));
  send("MatchDestroyed");
  CHECK(!api.spectating);

  // A restart can land on either side of a post-match highlight loop.
  api.finishedId = guid;
  api.finishedSpectating = true;
  send("ClockUpdatedSeconds");
  game["bReplay"] = true;
  tick(2, 0);
  CHECK(phase == "ended" && api.spectating && !api.onTeam);
  game["bReplay"] = false;
  tick(2, 0);
  CHECK(phase == "ended" && api.spectating && !api.onTeam);
  send("ReplayCreated");
  tick(2, 0);
  CHECK(api.historyReplay && !api.spectating && api.mode == "replay");
  send("MatchDestroyed");

  // A fractional clock must not wake widgets on every packet.
  guid = "clock";
  game = {{"TimeSeconds", 51.9}};
  tick(0, 0);
  game["TimeSeconds"] = 51.1;
  CHECK(tick(0, 0) == "StateUpdated");
  game["TimeSeconds"] = 48.9;
  CHECK(tick(0, 0) == "StateUpdated,MatchChanged");
  // The snapshot catches a missed leave, even if a bot replaces the player.
  QJsonObject bot{{"TeamNum", 1}, {"Shots", 3}, {"bBot", true}};
  QJsonObject update{{"Game", game}, {"Players", QJsonArray{me, bot}}};
  CHECK(send("UpdateState", update) ==
        "StateUpdated,TeamShotsChanged,OpponentsChanged,RosterChanged");
  CHECK(send("UpdateState", update) == "StateUpdated");
  Events loaded;
  auto initial = loaded.updates(api);
  CHECK(initial.size() == 5 && initial[0].data["seconds"] == 48.9);
  CHECK(initial[1].data["seconds"] == 48);
  CHECK(initial[2].data["blue"] == 2 && initial[2].data["orange"] == 3);
  CHECK(initial[2].data["matchId"] == guid);
  CHECK(tick(0, 0) ==
        "StateUpdated,TeamShotsChanged,OpponentsChanged,RosterChanged");
}
