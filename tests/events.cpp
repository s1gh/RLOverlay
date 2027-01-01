#include "events.h"
#include "check.h"
#include <QCoreApplication>
#include <QThread>

static void testBoostChanges() {
  Api api;
  Events events;
  api.player = "Steam|123|0";
  auto send = [&](QString name, QJsonObject packet = {}) {
    packet["MatchGuid"] = "boost";
    return events.process(api, name, packet);
  };
  send("RoundStarted");
  QJsonObject me{{"PrimaryId", api.player}, {"TeamNum", 0}};
  QJsonObject other{{"PrimaryId", "Epic|321|0"}, {"TeamNum", 1}};
  QStringList changes;
  auto tick = [&](int value, int opponent = -1) {
    auto set = [](QJsonObject &p, int n) {
      if (n < 0)
        p.remove("Boost");
      else
        p["Boost"] = n;
    };
    set(me, value);
    set(other, opponent);
    api.me = me;
    api.state = {{"Game", QJsonObject{{"PlaylistId", 6}}},
                 {"Players", QJsonArray{me, other}},
                 {"MatchGuid", "boost"}};
    changes.clear();
    for (const auto &e : send("UpdateState", api.state)) {
      if (!e.name.startsWith("Boost"))
        continue;
      const auto player = e.data.value("player").toObject();
      CHECK(player.value("isMe").toBool());
      CHECK(player.value("boost") == (value < 0 ? 0 : value));
      changes << e.name + (e.data.contains("amount")
                               ? QString::number(e.data.value("amount").toInt())
                               : QString());
    }
    return changes.join(",");
  };
  CHECK(tick(33).isEmpty());
  CHECK(tick(21) == "BoostConsumed12");
  CHECK(tick(33) == "BoostGained12"); // A small pad can also leave 33.
  CHECK(tick(95) == "BoostGained62");
  CHECK(tick(100) == "BoostGained5,BoostFull");
  CHECK(tick(100).isEmpty());
  for (auto [length, next] : {std::pair{97, 12},
                              {26, 12},
                              {107, 100},
                              {2, 11},
                              {143, 12},
                              {280, -1}}) {
    tick(1, 1);
    CHECK(tick(-1) == "BoostConsumed1,BoostDepleted");
    CHECK(!api.me.contains("Boost"));
    CHECK(!api.state.value("Players").toArray().first().toObject().contains(
        "Boost"));
    CHECK(Events::player(api, me)["boost"] == 0);
    CHECK(!Events::player(api, other).contains("boost"));
    for (int i = 1; i < length; ++i)
      CHECK(tick(-1).isEmpty());
    if (next >= 0)
      CHECK(tick(next) == (next == 100
                               ? "BoostGained100,BoostFull"
                               : "BoostGained" + QString::number(next)));
  }
  send("CountdownBegin");
  CHECK(tick(33).isEmpty());
  send("RoundStarted");
  CHECK(tick(33).isEmpty());
  CHECK(tick(21) == "BoostConsumed12");
  send("StatfeedEvent", {{"EventName", "Demolish"},
                         {"MainTarget", other},
                         {"SecondaryTarget", me}});
  CHECK(tick(21).isEmpty());
  CHECK(tick(33).isEmpty());
  CHECK(tick(45) == "BoostGained12");
  CHECK(tick(-1).isEmpty());
  CHECK(!Events::player(api, me).contains("boost"));
  CHECK(tick(1).isEmpty());
  me["bDemolished"] = true;
  CHECK(tick(-1).isEmpty());
  me.remove("bDemolished");
  CHECK(tick(33).isEmpty());
  tick(1);
  send("GoalReplayStart");
  CHECK(tick(-1).isEmpty());
  send("GoalReplayEnd");
  CHECK(tick(33).isEmpty());
  tick(1);
  send("IdentityChanged");
  CHECK(tick(-1).isEmpty());
  CHECK(!Events::player(api, me).contains("boost"));
  tick(1);
  CHECK(tick(101).isEmpty());
  CHECK(!Events::player(api, me).contains("boost"));
  CHECK(tick(-1).isEmpty());
  CHECK(tick(12).isEmpty());
}

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  testBoostChanges();
  Profile profile(":memory:");
  auto &api = profile.api;
  api.player = "Steam|123|0";
  Events events;
  QSet<QString> seen;
  QJsonObject result, touch;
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
      if (e.name == "BallTouch")
        touch = e.data;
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
  me["Touches"] = 7;
  CHECK(!tick(0, 0).contains("BallTouch"));
  me["Touches"] = 11;
  CHECK(tick(0, 0) == "StateUpdated,BallTouch,PlayerStatsChanged");
  CHECK(touch["amount"] == 4 && touch["player"].toObject()["isMe"].toBool());
  CHECK(tick(0, 0) == "StateUpdated");
  me["Touches"] = 0;
  CHECK(tick(0, 0) == "StateUpdated,PlayerStatsChanged");
  me.remove("Touches");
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
  CHECK(tick(0, 0) == "StateUpdated,BoostGained,BoostFull");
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
        "LowFive",    "HighFive",      "Goal",        "Win"})
    CHECK(send("StatfeedEvent", {{"EventName", stat}, {"MainTarget", me}}) ==
          stat);
  for (QString name : {"ClockUpdatedSeconds", "PlayerJoined", "PlayerLeft",
                       "BoostPickup", "CrossbarHit"})
    CHECK(!send(name).isEmpty());
  auto contact = [&](const QJsonObject &who, int speed) {
    return send("CrossbarHit",
                {{"BallSpeed", speed},
                 {"BallLastTouch", QJsonObject{{"Player", who}}}});
  };
  CHECK(contact(me, 60) == "CrossbarContact,CrossbarHit");
  CHECK(contact(me, 60) == "CrossbarContact");
  CHECK(contact(me, 59) == "CrossbarContact");
  CHECK(contact(other, 55) == "CrossbarContact,CrossbarHit");
  send("BallHit");
  CHECK(contact(other, 55) == "CrossbarContact,CrossbarHit");
  QThread::msleep(120);
  CHECK(contact(other, 55) == "CrossbarContact,CrossbarHit");
  CHECK(send("GoalScored") == "GoalScored,FirstGoal");
  CHECK(send("GoalScored") == "GoalScored");
  CHECK(send("GoalReplayStart") == "GoalReplayStarted" && phase == "replay");
  CHECK(contact(me, 60).isEmpty());
  CHECK(send("GoalScored").isEmpty());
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

  guid = "touches";
  QJsonObject touchBot{
      {"Name", "Bot"}, {"PrimaryId", "Unknown|0|0"}, {"TeamNum", 1}};
  auto botTick = [&](int count, bool duplicate, bool replay) {
    touchBot["Touches"] = count;
    QJsonArray roster{touchBot};
    if (duplicate)
      roster.append(touchBot);
    return send("UpdateState", {{"Game", QJsonObject{{"bReplay", replay}}},
                                {"Players", roster}});
  };
  CHECK(!botTick(3, false, false).contains("BallTouch"));
  CHECK(botTick(4, false, false).contains("BallTouch"));
  CHECK(touch["amount"] == 1 && touch["player"].toObject()["isBot"].toBool());
  CHECK(!botTick(6, true, false).contains("BallTouch"));
  CHECK(!botTick(7, false, false).contains("BallTouch"));
  CHECK(!botTick(0, false, true).contains("BallTouch"));
  CHECK(!botTick(8, false, false).contains("BallTouch"));
  send("MatchDestroyed");

  guid = "overtime-result";
  game = {{"PlaylistId", 6},
          {"bOvertime", true},
          {"Ball", QJsonObject{{"Speed", 128}}}};
  tick(0, 0);
  auto ball = events.updates(api);
  CHECK(ball.first().data.value("ball").toObject().value("speed") == 128);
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

  // Never infer a single shooter from a contested collision or two shots.
  Api isolated;
  Events plays;
  auto packet = [&](QString name, QJsonObject data = {}) {
    auto batch = plays.process(isolated, name, data);
    CHECK(!batch.isEmpty());
    return batch.last().data;
  };
  auto award = [&](QString name, QJsonObject who) {
    return packet("StatfeedEvent", {{"EventName", name}, {"MainTarget", who}});
  };
  packet("BallHit", {{"Players", QJsonArray{me, other}},
                     {"Ball", QJsonObject{{"PostHitSpeed", 90}}}});
  CHECK(!award("Shot", me).contains("ball"));
  award("Shot", me);
  CHECK(!award("Save", other).contains("shot"));
  award("Shot", me);
  CHECK(!award("EpicSave", me).contains("shot"));
  award("Shot", me);
  packet("RoundStarted");
  CHECK(!award("Save", other).contains("shot"));
  award("AerialGoal", me);
  auto unknown = packet("GoalScored");
  CHECK(!unknown.contains("scorer") && !unknown.contains("scoringTeam"));
  CHECK(unknown["ball"].toObject().isEmpty());
  CHECK(unknown["modifiers"].toObject().isEmpty());
  packet("RoundStarted");
  CHECK(!packet("GoalReplayStart").contains("goal"));
  packet("GoalReplayEnd");
  auto pickup = packet(
      "BoostPickup", {{"Location", QJsonObject{{"X", 0}, {"Y", 1}, {"Z", 2}}}});
  CHECK(pickup["location"].toObject()["x"] == 0);
  CHECK(pickup["location"].toObject()["z"] == 2);

  // A second shot needs a fresh impact, even after a save consumed the first.
  auto hitBall = [&](int speed) {
    packet("BallHit", {{"Players", QJsonArray{me}},
                       {"Ball", QJsonObject{{"PostHitSpeed", speed}}}});
  };
  hitBall(70);
  CHECK(award("Shot", me)["ball"].toObject()["speed"] == 70);
  CHECK(award("Save", other)["shot"].toObject()["ball"].toObject()["speed"] ==
        70);
  CHECK(!award("Shot", me).contains("ball"));
  hitBall(90);
  CHECK(award("Shot", me)["ball"].toObject()["speed"] == 90);
  CHECK(!award("Save", other).contains("shot"));

  // A name by itself is insufficient, and a late award cannot attach to a new
  // round.
  QJsonObject ref{{"Name", "Scout"}, {"TeamNum", 1}, {"Shortcut", 4}};
  award("LongGoal", QJsonObject{{"Name", "Scout"}});
  CHECK(packet("GoalScored", {{"Scorer", ref}})["modifiers"]
            .toObject()
            .isEmpty());
  packet("RoundStarted");
  award("AerialGoal", ref);
  QThread::msleep(Events::goalWindowMs + 20);
  CHECK(packet("GoalScored", {{"Scorer", ref}})["modifiers"]
            .toObject()
            .isEmpty());
  CHECK(!packet("MatchEnded", {{"WinnerTeamNum", 255}}).contains("winner"));
}
