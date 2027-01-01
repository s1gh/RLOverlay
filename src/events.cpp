#include "events.h"
#include <algorithm>
#include <cmath>

// Local callbacks belong to a single plugin and never enter events.watch.
const QStringList Events::localEvents = {"Loaded", "SettingsChanged",
                                         "MatchReset", "Preview", "BingoState"};
const QStringList Events::playerEvents = {
    "PlayerStatsChanged", "PlayerRespawned", "BoostGained", "BoostConsumed",
    "BoostDepleted",      "BoostFull",       "BallTouch"};

static const QStringList goalAwards = {
    "AerialGoal", "BackwardsGoal", "BicycleGoal", "LongGoal",
    "TurtleGoal", "OvertimeGoal",  "PoolShot",    "HoopsSwishGoal"};

const QList<Events::Group> &Events::groups() {
  auto award = [](QString name, QString detail) {
    return Description{name, detail, "Stat award", true};
  };
  static const QList<Group> catalog{
      {"match",
       "Kickoff, clock, match phases and results",
       {
           {"MatchCreated", "A new lobby opens"},
           {"MatchStarted", "First initialization or round start"},
           {"CountdownStarted", "Kickoff countdown begins"},
           {"RoundStarted", "Play begins after a countdown"},
           {"ClockUpdated", "The game sends a clock tick"},
           {"OvertimeStarted", "First live overtime snapshot"},
           {"MatchPaused", "The match pauses"},
           {"MatchResumed", "Play resumes after a pause"},
           {"MatchPhaseChanged", "The match enters a different phase"},
           {"MatchEnded", "The game reports the end of the match"},
           {"MatchResult", "Your win or loss is known",
            "Selected player + match ID"},
           {"PodiumStarted", "The podium appears"},
           {"MatchAbandoned", "A started match closes without a known result"},
           {"MatchDestroyed", "The match closes"},
       }},
      {"score",
       "Goals, score changes and leads",
       {
           {"GoalScored", "A goal is scored, with ball details and modifiers"},
           {"FirstGoal", "Opening goal of an observed match"},
           {"TeamScoreChanged", "Either team's score changes"},
           {"ScoreEqualized", "The score becomes tied"},
           {"LeadChanged", "A team takes the lead"},
       }},
      {"ball",
       "Hits, touches, possession and crossbar",
       {
           {"BallHit", "The game reports a ball collision"},
           {"FirstTouch", "First ball hit after kickoff"},
           {"BallTouch", "A player's credited touch count increases"},
           {"PossessionChanged", "The last touch changes teams"},
           {"CrossbarHit", "First crossbar contact in a group"},
           {"CrossbarContact", "Every live crossbar contact"},
       }},
      {"boost",
       "Pad pickups and changes to player boost",
       {
           {"BoostPickedUp", "A player collects a boost pad", "Spectator only"},
           {"BoostGained", "Boost increases between snapshots",
            "Needs boost data"},
           {"BoostConsumed", "Boost decreases between snapshots",
            "Needs boost data"},
           {"BoostDepleted", "Boost reaches zero", "Needs boost data"},
           {"BoostFull", "Boost reaches 100", "Needs boost data"},
       }},
      {"players",
       "Roster, opponents, demos and respawns",
       {
           {"PlayerJoined", "A player joins"},
           {"PlayerLeft", "A player leaves"},
           {"RosterChanged", "Initial roster or a change in team membership"},
           {"PlayerStatsChanged", "A player's match totals change"},
           {"OpponentsChanged",
            "Initial opponent list or a change in encounters"},
           {"OpponentEncountered", "First meeting with an opponent this match",
            "Selected player + match ID"},
           {"PlayerDemolished", "A vehicle is demolished", "Stat award"},
           {"PlayerRespawned", "A demolished player returns",
            "Needs demolition data"},
       }},
      {"plays",
       "Shots, saves, assists and mechanics",
       {
           award("Shot", "A shot is credited"),
           award("Save", "A save is credited"),
           award("EpicSave", "An epic save is credited"),
           award("Assist", "An assist is credited"),
           award("Center", "A player centers the ball"),
           award("Clear", "A player clears the ball"),
           award("BicycleHit", "A player makes a bicycle hit"),
           award("FlipReset", "A player earns a flip reset"),
       }},
      {"modifiers",
       "Goal types such as aerials and long goals",
       {
           award("AerialGoal", "Aerial goal"),
           award("BackwardsGoal", "Backwards goal"),
           award("BicycleGoal", "Bicycle goal"),
           award("LongGoal", "Long goal"),
           award("TurtleGoal", "Turtle goal"),
           award("OvertimeGoal", "Overtime goal"),
           award("PoolShot", "Pool shot"),
           award("HoopsSwishGoal", "Swish in Hoops"),
       }},
      {"awards",
       "Goal credit, wins and milestones",
       {
           award("Goal", "A player receives goal credit"),
           award("OwnGoal", "A player receives an own goal award"),
           award("Win", "A player receives win credit"),
           award("HatTrick", "Hat trick"),
           award("MVP", "Most valuable player"),
           award("Playmaker", "Playmaker"),
           award("Savior", "Savior"),
           award("HighFive", "High five"),
           award("LowFive", "Low five"),
           {"StatAwarded", "An award has no dedicated event", "Stat award"},
       }},
      {"replay",
       "Goal replays and saved replays",
       {
           {"GoalReplayStarted", "A goal replay begins"},
           {"GoalReplayWillEnd", "A goal replay is about to finish"},
           {"GoalReplayEnded", "A goal replay finishes"},
           {"ReplayCreated", "A replay loads from Match History",
            "Saved replay"},
       }},
      {"state",
       "Snapshots, team shots and connection",
       {
           {"StateUpdated", "Every game snapshot, including ball speed"},
           {"MatchChanged", "Match details or the whole-second clock change"},
           {"TeamShotsChanged",
            "Initial shot totals or a change for either team"},
           {"Connected", "Stats API connection opens"},
           {"Disconnected", "Stats API connection closes"},
           {"IdentityChanged", "Selected account changes"},
           {"HistoryReset", "Encounter history is cleared"},
       }},
  };
  return catalog;
}

const QStringList &Events::names() {
  static const QStringList names = [] {
    QStringList all;
    for (const auto &group : groups())
      for (const auto &event : group.events)
        all.append(event.name);
    return all;
  }();
  return names;
}

QString Events::awardName(const QString &stat) {
  if (stat == "Demolish")
    return "PlayerDemolished";
  static const QSet<QString> stats = [] {
    QSet<QString> result;
    for (const auto &group : groups())
      for (const auto &event : group.events)
        if (event.stat)
          result.insert(event.name);
    return result;
  }();
  return stats.contains(stat) ? stat : "StatAwarded";
}

static QJsonValue botFlag(const QJsonObject &player) {
  const auto flag = player.value("bBot");
  // Named bots in private matches can share this placeholder without bBot.
  if (!flag.isBool() && player.value("PrimaryId").toString() == "Unknown|0|0" &&
      !player.value("Name").toString().isEmpty())
    return true;
  return flag;
}

static QString botKey(int team, const QString &name) {
  if ((team != 0 && team != 1) || name.trimmed().isEmpty())
    return {};
  return "bot|" + QString::number(team) + "|" + name;
}

QString Events::comparisonKey(const QJsonObject &player) {
  const auto id = player.value("PrimaryId").toString();
  if (Profile::valid(id))
    return id;
  if (!botFlag(player).toBool())
    return {};
  return botKey(player.value("TeamNum").toInt(-1),
                player.value("Name").toString());
}

static QJsonObject describe(const Api &api, const QJsonObject &p) {
  const auto id = p["PrimaryId"].toString();
  const int team = p["TeamNum"].toInt(-1), mine = api.me["TeamNum"].toInt(-1);
  QJsonObject out{{"name", p["Name"]},
                  {"team", team == 0 || team == 1 ? QJsonValue(team)
                                                  : QJsonValue::Undefined},
                  {"shots", p["Shots"]},
                  {"goals", p["Goals"]},
                  {"saves", p["Saves"]},
                  {"assists", p["Assists"]},
                  {"touches", p["Touches"]},
                  {"demos", p["Demos"]},
                  {"score", p["Score"]},
                  {"shortcut", p["Shortcut"]},
                  {"speed", p["Speed"]},
                  {"isSupersonic", p["bSupersonic"]},
                  {"isBoosting", p["bBoosting"]},
                  {"isOnGround", p["bOnGround"]},
                  {"isOnWall", p["bOnWall"]},
                  {"isDemolished", p["bDemolished"]},
                  {"isBot", botFlag(p)}};
  const int boost = p["Boost"].toInt(-1);
  if (boost >= 0 && boost <= 100)
    out["boost"] = boost;
  if (Profile::valid(id)) {
    if (api.inferredZeroBoost && id == api.player && !p.contains("Boost"))
      out["boost"] = 0;
    out["id"] = id;
    out["platform"] = id.section('|', 0, 0);
    out["previousMatches"] = api.opponents.value(id);
    if (!api.player.isEmpty())
      out["isMe"] = id == api.player;
  }
  if (!api.player.isEmpty() &&
      (out.contains("id") || out.value("isBot").toBool()) &&
      (mine == 0 || mine == 1) && (team == 0 || team == 1)) {
    out["isTeammate"] = team == mine && id != api.player;
    out["isOpponent"] = team != mine && id != api.player;
  }
  return out;
}

QJsonObject Events::player(const Api &api, QJsonObject ref) {
  if (ref.isEmpty())
    return {};
  if (ref.contains("PlayerName"))
    ref["Name"] = ref.value("PlayerName");
  const auto id = ref.value("PrimaryId").toString();
  const auto name = ref.value("Name").toString();
  const bool knownId = Profile::valid(id);
  QJsonObject found;
  for (auto entry : api.state["Players"].toArray()) {
    auto p = entry.toObject();
    if (knownId) {
      if (id != p.value("PrimaryId").toString())
        continue;
    } else {
      if (name.isEmpty() || name != p.value("Name").toString())
        continue;
      if (ref.contains("TeamNum") && ref.value("TeamNum") != p.value("TeamNum"))
        continue;
      if (ref.contains("Shortcut") && p.contains("Shortcut") &&
          ref.value("Shortcut") != p.value("Shortcut"))
        continue;
    }
    if (!found.isEmpty())
      return describe(api, ref);
    found = p;
  }
  if (!found.isEmpty() && !found.contains("Shortcut") &&
      ref.contains("Shortcut"))
    found["Shortcut"] = ref.value("Shortcut");
  return describe(api, found.isEmpty() ? ref : found);
}

// A display name alone is not a player identity.
static bool samePlayer(const QJsonObject &a, const QJsonObject &b) {
  if (a.contains("id") && b.contains("id"))
    return a["id"] == b["id"];
  return a["shortcut"].isDouble() && a["shortcut"] == b["shortcut"] &&
         a["team"].isDouble() && a["team"] == b["team"] &&
         !a["name"].toString().isEmpty() && a["name"] == b["name"];
}

static QJsonValue vector3(const QJsonValue &position) {
  const auto xyz = position.toObject();
  if (!xyz["X"].isDouble() || !xyz["Y"].isDouble() || !xyz["Z"].isDouble())
    return QJsonValue::Undefined;
  return QJsonObject{{"x", xyz["X"]}, {"y", xyz["Y"]}, {"z", xyz["Z"]}};
}

static QJsonObject ballData(const Api &api, const QJsonValue &speed,
                            const QJsonValue &position,
                            const QJsonValue &last = {}) {
  QJsonObject ball;
  if (speed.isDouble() && speed.toDouble() >= 0)
    ball["speed"] = speed;
  if (position.isObject())
    ball["location"] = vector3(position);
  if (!last.isObject())
    return ball;
  const auto ref = last.toObject();
  QJsonObject touch;
  auto who = Events::player(api, ref["Player"].toObject());
  if (!who.isEmpty())
    touch["player"] = who;
  if (ref["Speed"].isDouble() && ref["Speed"].toDouble() >= 0)
    touch["speed"] = ref["Speed"];
  if (!touch.isEmpty())
    ball["lastTouch"] = touch;
  return ball;
}

void Events::completeGoal(Event &event) const {
  if (goal.data.isEmpty())
    return;
  if (event.name == "Assist") {
    if (samePlayer(event.data.value("player").toObject(),
                   goal.data.value("assister").toObject()))
      event.data["goal"] = goal.data;
  } else if (event.name == "GoalScored" || event.name == "FirstGoal") {
    event.data["modifiers"] = goal.data.value("modifiers");
  }
}

QJsonArray Events::players(const Api &api) {
  QJsonArray roster;
  for (auto entry : api.state["Players"].toArray())
    roster.append(describe(api, entry.toObject()));
  return roster;
}

static QString snapshotMode(const QJsonObject &data, const QJsonObject &game,
                            bool savedReplay, bool inMatch) {
  if (savedReplay)
    return "replay";
  // Observed in UpdateState. Both practice modes can send normal kickoffs.
  const int playlist = game["PlaylistId"].toInt(-1);
  if (playlist == 9)
    return "freeplay";
  if (playlist == 21)
    return "training";
  // bReplay can arrive one packet before GoalReplayStart.
  if (game["bReplay"].toBool())
    return inMatch ? "match" : "replay";
  // A partial snapshot (for example, just ball speed) does not end an
  // established match. Explicit practice and replay signals take priority.
  if (inMatch || playlist == 6 || !data["MatchGuid"].toString().isEmpty() ||
      (game["TimeSeconds"].isDouble() && game["Teams"].toArray().size() >= 2))
    return "match";
  return "unknown";
}

static bool spectatorView(const Api &api) {
  // Choose Team can drop spectator fields while the match keeps running.
  if (api.spectating && !api.player.isEmpty())
    return true;
  const auto players = api.state.value("Players").toArray();
  for (const auto &entry : players) {
    const auto player = entry.toObject();
    // From live play, the selected player leaves the field before choosing
    // another team. An empty snapshot or an unknown account isn't enough.
    const int side = player["TeamNum"].toInt(-1);
    if (api.onTeam && (side == 0 || side == 1))
      return true;
    // These fields are spectator-only. A false value still counts.
    if (player["bHasCar"].isBool() || player["bOnGround"].isBool())
      return true;
  }
  return false;
}

QJsonObject Events::match(const Api &api) {
  const auto game = api.state["Game"].toObject();
  QJsonObject result{{"phase", api.phase},
                     {"mode", api.mode},
                     {"playlistId", game["PlaylistId"]},
                     {"isSavedReplay", api.historyReplay},
                     {"isSpectating", api.spectating},
                     {"matchId", api.state.value("MatchGuid")},
                     {"seconds", game["TimeSeconds"]},
                     {"isOvertime", game["bOvertime"]},
                     {"isReplay", game["bReplay"]}};
  if (!api.player.isEmpty())
    result["isOnTeam"] = api.onTeam;
  // Background highlights on the rematch screen are not gameplay replays.
  if (api.phase == "ended" || api.phase == "podium")
    result["isReplay"] = false;
  // Winner is a team name in snapshots, but a team index in MatchEnded.
  const auto winner =
      game["bHasWinner"].toBool() ? game["Winner"].toString() : QString{};
  QJsonObject points;
  for (auto entry : game["Teams"].toArray()) {
    const auto team = entry.toObject();
    int side = team["TeamNum"].toInt(-1);
    if (side != 0 && side != 1)
      continue;
    if (!winner.isEmpty() && winner == team["Name"].toString())
      result["winner"] =
          result.contains("winner") ? QJsonValue::Undefined : QJsonValue(side);
    if (team["Score"].isDouble())
      points[side == 0 ? "blue" : "orange"] = team["Score"];
  }
  if (points.size() == 2)
    result["score"] = points;
  return result;
}

QList<Event> Events::process(Api &api, const QString &name,
                             const QJsonObject &d, bool trackPlayers,
                             bool trackRoster) {
  auto batch = processPacket(api, name, d, trackPlayers, trackRoster);
  if (!resultSent && !guid.isEmpty() && api.mode == "match" &&
      !api.historyReplay && !api.spectating &&
      (name == "UpdateState" || name == "MatchEnded" || name == "GoalScored"))
    appendResult(api, batch);
  return batch;
}

// A result can arrive through several packets in either order. Only a known
// winning team and an identified local player can produce a personal result.
void Events::appendResult(const Api &api, QList<Event> &batch) {
  const int mine = api.me.value("TeamNum").toInt(-1);
  if (api.player.isEmpty() || (mine != 0 && mine != 1))
    return;
  int winner = -1;
  for (const auto &item : std::as_const(batch)) {
    if (item.name == "MatchEnded" || item.name == "MatchChanged")
      winner = item.data.value("winner").toInt(-1);
    else if (item.name == "GoalScored" &&
             item.data.value("isOvertime").toBool())
      winner = item.data.value("scorer").toObject().value("team").toInt(-1);
  }
  if (winner != 0 && winner != 1)
    return;
  resultSent = true;
  batch.append(
      {"MatchResult",
       {{"matchId", guid}, {"winner", winner}, {"won", mine == winner}}});
}

QList<Event> Events::processPacket(Api &api, const QString &name,
                                   const QJsonObject &d, bool trackPlayers,
                                   bool trackRoster) {
  QList<Event> out;
  auto id = d["MatchGuid"].toString();
  if (name == "HistoryReset")
    return {{name, {{"id", api.player}}}};
  if (name == "IdentityChanged") {
    resetBoost(api);
    hit = shot = goal = {};
    modifiers.clear();
    const int team = api.me.value("TeamNum").toInt(-1);
    api.onTeam = team == 0 || team == 1;
    api.spectating = !api.onTeam && api.mode == "match" && spectatorView(api);
    encountered.clear();
    return {{name, {{"id", d["PrimaryId"]}}}};
  }
  if (name == "Connected")
    return {{name, {}}};
  // Pressing Play can leave a winning highlight running until teardown.
  // Keep the final roster, player role and stats even if the clip has a new ID.
  if (name == "UpdateState" && !api.historyReplay &&
      (api.phase == "ended" || api.phase == "podium")) {
    const auto game = d.value("Game").toObject();
    if (game["bReplay"].toBool() && game["bHasWinner"].toBool()) {
      ended = true;
      if (!id.isEmpty())
        guid = id;
    }
  }
  const bool acceptsNewId = name == "MatchCreated" || name == "ReplayCreated" ||
                            name == "UpdateState" ||
                            name == "MatchInitialized" || guid.isEmpty();
  if (!id.isEmpty() && id != guid && !acceptsNewId)
    return {};
  const bool changedId = !id.isEmpty() && id != guid;
  if (name == "ReplayCreated" || changedId ||
      (name == "MatchCreated" && id.isEmpty())) {
    // The first snapshot can supply an ID that the start events omitted.
    auto starts =
        guid.isEmpty() && name != "ReplayCreated" && name != "MatchCreated"
            ? observedStarts
            : QStringList{};
    *this = {};
    observedStarts = std::move(starts);
    guid = id;
  }
  if (changedId || name == "MatchCreated" || name == "MatchDestroyed" ||
      name == "Disconnected" || name == "ReplayCreated") {
    // A reconnect can resume the same match. Keep the history private until
    // both the match ID and score confirm we did not miss another goal.
    if (name == "Disconnected" && !guid.isEmpty() &&
        !api.recentGoals.isEmpty()) {
      disconnectedGoals = api.recentGoals;
      disconnectedScore = lastMatch.value("score").toObject();
    } else if (name != "Disconnected") {
      disconnectedGoals = {};
      disconnectedScore = {};
    }
    api.recentGoals = {};
    api.spectating = api.onTeam = false;
    resetBoost(api);
  }
  if (name == "CountdownBegin" || name == "RoundStarted" ||
      name == "MatchInitialized" || name == "GoalReplayStart" ||
      name == "GoalReplayEnd" || name == "MatchEnded" || name == "PodiumStart")
    resetBoost(api);
  if (name == "Disconnected" || name == "MatchCreated" ||
      name == "CountdownBegin" || name == "RoundStarted" ||
      name == "GoalReplayStart" || name == "GoalReplayEnd")
    crossbar.invalidate();
  if (name == "Disconnected" || name == "MatchCreated" ||
      name == "RoundStarted" || name == "CountdownBegin" ||
      name == "GoalReplayEnd" || name == "MatchInitialized") {
    hit = shot = goal = {};
    modifiers.clear();
  }
  auto add = [&](QString event, QJsonObject payload = {}) {
    if (!guid.isEmpty())
      payload["matchId"] = guid;
    out.append({event, payload});
  };
  auto phase = [&](const QString &next) {
    if (api.phase == next)
      return;
    add("MatchPhaseChanged", {{"previousPhase", api.phase}, {"phase", next}});
    api.phase = next;
  };
  if (name == "Disconnected") {
    api.mode = "unknown";
    goalReplay = false;
    observedStarts.clear();
    previous.clear();
    possession = -1;
    score = {};
    lastMatch = {};
    kickoff = replay = canAbandon = firstGoal = false;
    phase("none");
    out.append({name, {}});
    return out;
  }
  if (name == "MatchDestroyed") {
    api.mode = "menu";
    if (canAbandon && !ended)
      add("MatchAbandoned");
    phase("none");
    add(name);
    *this = {};
    return out;
  }
  if (name == "UpdateState") {
    const auto game = d["Game"].toObject();
    if (!disconnectedGoals.isEmpty()) {
      if (!id.isEmpty() && id == guid && !disconnectedScore.isEmpty() &&
          disconnectedScore == match(api).value("score").toObject())
        api.recentGoals = disconnectedGoals;
      disconnectedGoals = {};
      disconnectedScore = {};
    }
    // Another packet may have supplied the ID before the first snapshot.
    if (lastMatch.isEmpty() && !guid.isEmpty() && guid == api.finishedId &&
        observedStarts.isEmpty() && !api.historyReplay) {
      ended = true;
      api.mode = "match";
      api.spectating = api.finishedSpectating;
      api.onTeam = !api.spectating && !api.me.isEmpty();
      phase("ended");
    }
    if (!ended) {
      const bool inMatch = goalReplay || (!changedId && api.mode == "match");
      api.mode = snapshotMode(d, game, api.historyReplay, inMatch);
    }
    replay = api.historyReplay || game["bReplay"].toBool(replay);
    // Replay cameras and post-match highlights don't change our live role.
    if (!ended && !replay && !goalReplay &&
        !d.value("Players").toArray().isEmpty()) {
      const int team = api.me.value("TeamNum").toInt(-1);
      const bool joined = team == 0 || team == 1;
      api.spectating = !joined && api.mode == "match" && spectatorView(api);
      api.onTeam = joined;
    }
    if (!api.historyReplay && game["bHasWinner"].toBool()) {
      canAbandon = false;
      if (changedId || api.phase != "podium")
        phase("ended");
    } else if (!ended && (changedId || api.phase != "paused")) {
      if (replay)
        phase("replay");
      else if (changedId || api.phase == "none" || api.phase == "replay")
        phase("unknown");
    }
    updateBoost(api);
    out.append(snapshot(api, trackPlayers, trackRoster));
    return out;
  }
  // A highlight loop can send the same playback events as a live goal.
  if (ended && name.startsWith("GoalReplay") &&
      (!goalReplay || name == "GoalReplayStart"))
    return out;
  // Keep each observed start signal once, even across repeated kickoffs.
  if (name == "MatchCreated" || name == "ReplayCreated")
    observedStarts = {name};
  else if (!api.historyReplay &&
           (name == "MatchInitialized" || name == "CountdownBegin" ||
            name == "RoundStarted") &&
           !observedStarts.contains(name))
    observedStarts.append(name);
  if (name == "ReplayCreated") {
    api.mode = "replay";
    replay = true;
    phase("replay");
    add(name, {{"fileName", d["FileName"]}, {"date", d["Date"]}});
  } else if (api.historyReplay) {
    return out;
  } else if (name == "MatchCreated") {
    api.mode = "unknown";
    goalReplay = false;
    lastMatch = {};
    phase("lobby");
    add(name);
  } else if (name == "MatchPaused") {
    // A paused highlight is still post-match, so keep the final HUD.
    if (!ended && api.phase != "paused") {
      beforePause = api.phase;
      phase("paused");
    }
    add(name);
  } else if (name == "MatchUnpaused") {
    if (api.phase == "paused")
      phase(beforePause);
    add("MatchResumed");
  } else if (name == "CountdownBegin") {
    goalReplay = replay = false;
    phase("countdown");
    add("CountdownStarted");
  } else if (name == "PodiumStart") {
    ended = true;
    replay = false;
    phase("podium");
    add("PodiumStarted");
  } else if (name == "GoalReplayStart") {
    previous.clear();
    possession = -1;
    goalReplay = replay = true;
    if (api.mode == "replay")
      api.mode = "match";
    phase("replay");
    QJsonObject replayData;
    if (goal.fresh(10000))
      replayData["goal"] = goal.data;
    add("GoalReplayStarted", replayData);
  } else if (name == "GoalReplayWillEnd") {
    add(name);
  } else if (name == "GoalReplayEnd") {
    goalReplay = replay = false;
    if (api.phase == "replay")
      phase(ended ? "ended" : "unknown");
    add("GoalReplayEnded");
  } else if (name == "ClockUpdatedSeconds")
    add("ClockUpdated",
        {{"seconds", d["TimeSeconds"]}, {"isOvertime", d["bOvertime"]}});
  else if (name == "MatchInitialized" || name == "RoundStarted") {
    if (api.state.isEmpty())
      api.mode = "unknown";
    goalReplay = false;
    phase(name == "MatchInitialized" ? "countdown" : "live");
    // If a goal packet was missed, a later kickoff must not re-label the next
    // goal.
    if (started && name == "RoundStarted" &&
        (score.value("blue").toInt() > 0 || score.value("orange").toInt() > 0))
      firstGoal = false;
    if (!started) {
      firstGoal =
          name == "MatchInitialized" || (score.value("blue").toInt(-1) == 0 &&
                                         score.value("orange").toInt(-1) == 0);
      canAbandon = true;
      started = true;
      add("MatchStarted");
    }
    if (name == "RoundStarted") {
      kickoff = true;
      replay = false;
      add(name);
    }
  } else if (name == "MatchEnded" && !ended &&
             (goalReplay || (!replay && !d["bReplay"].toBool()))) {
    ended = true;
    phase("ended");
    QJsonObject result;
    if (!score.isEmpty())
      result["score"] = score;
    const int winner = d["WinnerTeamNum"].toInt(-1);
    const int mine = api.me.value("TeamNum").toInt(-1);
    if (winner == 0 || winner == 1) {
      result["winner"] = winner;
      for (const auto &entry :
           api.state.value("Game").toObject().value("Teams").toArray()) {
        const auto team = entry.toObject();
        if (team["TeamNum"].toInt(-1) == winner &&
            !team["Name"].toString().isEmpty())
          result["winnerName"] = team["Name"];
      }
    }
    if (!api.spectating && (winner == 0 || winner == 1) &&
        (mine == 0 || mine == 1))
      result["won"] = mine == winner;
    add(name, result);
  } else if (name == "PlayerJoined" || name == "PlayerLeft") {
    add(name, {{"player", player(api, d)}});
  } else if (!replay && !goalReplay && (!ended || name == "StatfeedEvent") &&
             !d["bReplay"].toBool()) {
    if (name == "GoalScored") {
      crossbar.invalidate();
      QJsonObject scored{
          {"ball", ballData(api, d["GoalSpeed"], d["ImpactLocation"],
                            d["BallLastTouch"])},
          {"roundSeconds", d["GoalTime"]},
          {"isOvertime",
           api.state.value("Game").toObject().value("bOvertime")}};
      const auto scorer = player(api, d["Scorer"].toObject());
      if (!scorer.isEmpty())
        scored["scorer"] = scorer;
      const int team = scorer.value("team").toInt(-1);
      if (team == 0 || team == 1) {
        scored["scoringTeam"] = team;
        scored["concedingTeam"] = 1 - team;
      }
      const auto assister = player(api, d["Assister"].toObject());
      if (!assister.isEmpty())
        scored["assister"] = assister;
      QJsonObject flags;
      for (auto it = modifiers.cbegin(); it != modifiers.cend(); ++it)
        if (it->fresh(goalWindowMs) && samePlayer(it->data, scorer))
          flags[it.key()] = true;
      modifiers.clear();
      scored["modifiers"] = flags;
      if (!guid.isEmpty())
        scored["matchId"] = guid;
      // Cache only presentation data, independently of enabled plugins.
      const auto seconds =
          api.state.value("Game").toObject().value("TimeSeconds");
      if (seconds.isDouble() && !api.historyReplay) {
        if (api.recentGoals.size() >= 32)
          api.recentGoals.removeFirst();
        api.recentGoals.append(QJsonObject{
            {"seconds", seconds},
            {"isOvertime", scored.value("isOvertime")},
            {"scoringTeam", scored.value("scoringTeam")},
            {"name", scorer.value("name")},
            {"speed", scored.value("ball").toObject().value("speed")}});
      }
      goal.set(scored);
      hit = shot = {};
      add(name, scored);
      if (firstGoal) {
        firstGoal = false;
        add("FirstGoal", scored);
      }
    } else if (name == "BallHit") {
      crossbar.invalidate();
      QJsonArray people;
      for (auto ref : d["Players"].toArray())
        people.append(player(api, ref.toObject()));
      const auto rawBall = d["Ball"].toObject();
      auto ball = ballData(api, rawBall["PostHitSpeed"], rawBall["Location"]);
      if (rawBall["PreHitSpeed"].isDouble())
        ball["previousSpeed"] = rawBall["PreHitSpeed"];
      const QJsonObject collision{{"players", people}, {"ball", ball}};
      hitUsedForShot = false;
      // Multi-player collisions have no single attributable hitter.
      if (people.size() == 1)
        hit.set({{"player", people.first()}, {"ball", ball}});
      else
        hit = {};
      add(name, collision);
      if (kickoff) {
        kickoff = false;
        add("FirstTouch", collision);
      }
    } else if (name == "CrossbarHit") {
      const auto ball =
          ballData(api, d["BallSpeed"], d["BallLocation"], d["BallLastTouch"]);
      const auto last =
          ball.value("lastTouch").toObject().value("player").toObject();
      const QJsonObject contact{{"ball", ball},
                                {"impactForce", d["ImpactForce"]}};
      add("CrossbarContact", contact);
      // Sustained contact can produce a packet every physics tick. Measure
      // from the last contact, and let an intervening ball hit start a new run.
      const auto key = last.value("id").toString(
          QString::number(last.value("team").toInt(-1)) + ":" +
          last.value("name").toString());
      if (!crossbar.isValid() || crossbar.elapsed() > 100 ||
          key != crossbarPlayer)
        add("CrossbarHit", contact);
      crossbarPlayer = key;
      crossbar.start();
    } else if (name == "BoostPickup") {
      add("BoostPickedUp", {{"player", player(api, d["Player"].toObject())},
                            {"location", vector3(d["Location"])},
                            {"amount", d["BoostAmount"]},
                            {"type", d["BoostType"]}});
    } else if (name == "StatfeedEvent") {
      auto stat = d["EventName"].toString();
      auto main = player(api, d["MainTarget"].toObject());
      auto other = player(api, d["SecondaryTarget"].toObject());
      if (stat == "Demolish") {
        QJsonObject demo{{"attacker", main}, {"victim", other}};
        if ((main.contains("id") && other.contains("id")) ||
            (main.contains("shortcut") && other.contains("shortcut") &&
             main.contains("name") && other.contains("name") &&
             main.contains("team") && other.contains("team"))) {
          const bool self = samePlayer(main, other);
          demo["isSelfDemo"] = self;
          if (main.contains("team") && other.contains("team"))
            demo["isTeamDemo"] = !self && main["team"] == other["team"];
        }
        if (other.value("isMe").toBool()) {
          lowBoostTeam = -1;
          api.inferredZeroBoost = false;
        }
        auto victim = other.value("id").toString();
        if (victim.isEmpty() && other.value("isBot").toBool())
          victim = botKey(other.value("team").toInt(-1),
                          other.value("name").toString());
        // The statfeed can precede the respawn snapshot by several seconds.
        // Hold the baseline while the feed still shows the pre-demo amount.
        const int prior = previous.value(victim).value("Boost").toInt(-1);
        if (prior >= 0 && prior <= 100 && prior != 33)
          demoVictims.insert(victim);
        add("PlayerDemolished", demo);
      } else {
        QJsonObject award{{"stat", stat}, {"player", main}};
        if (!other.isEmpty())
          award["other"] = other;
        if (goalAwards.contains(stat)) {
          if (goal.fresh(goalWindowMs) &&
              samePlayer(main, goal.data.value("scorer").toObject())) {
            auto flags = goal.data.value("modifiers").toObject();
            flags[stat] = true;
            goal.data["modifiers"] = flags;
          } else {
            modifiers[stat].set(main);
          }
        } else if (stat == "Assist" && goal.fresh(goalWindowMs) &&
                   samePlayer(main, goal.data.value("assister").toObject())) {
          award["goal"] = goal.data;
        } else if (stat == "Shot") {
          if (!hitUsedForShot && hit.fresh(2000) &&
              samePlayer(main, hit.data.value("player").toObject())) {
            award["ball"] = hit.data.value("ball");
            hitUsedForShot = true;
          }
          // Two unresolved shots in the same interval make a save ambiguous.
          if (shot.fresh(2000))
            shot.set({});
          else
            shot.set(award);
        } else if (stat == "Save" || stat == "EpicSave") {
          const int attacking =
              shot.data.value("player").toObject().value("team").toInt(-1);
          if (shot.fresh(2000) && attacking >= 0 &&
              main.value("team").toInt(-1) == 1 - attacking)
            award["shot"] = shot.data;
          shot = {};
        }
        add(awardName(stat), award);
      }
    }
  }
  return out;
}

// A fresh instance supplies the same initial values to a newly loaded plugin.
QList<Event> Events::updates(const Api &api, bool trackRoster) {
  auto state = match(api);
  if (ended && replay && lastMatch.contains("matchId"))
    state["matchId"] = lastMatch.value("matchId");
  else if (!guid.isEmpty())
    state["matchId"] = guid;
  // Keep the full snapshot first. Only MatchChanged rounds the clock.
  QList<Event> out{{"StateUpdated", state}};
  // High-frequency ball motion belongs to StateUpdated only. Including it
  // in the comparison below would turn MatchChanged into a per-frame event.
  const auto rawBall =
      api.state.value("Game").toObject().value("Ball").toObject();
  auto ball = ballData(api, rawBall.value("Speed"), {});
  const int team = rawBall["TeamNum"].toInt(-1);
  if (team == 0 || team == 1)
    ball["team"] = team;
  out.first().data["ball"] = ball;
  const bool first = lastMatch.isEmpty();
  const auto seconds = state.value("seconds");
  if (seconds.isDouble() &&
      seconds.toDouble() != std::floor(seconds.toDouble()))
    state["seconds"] = std::floor(seconds.toDouble());
  if (state != lastMatch) {
    out.append({"MatchChanged", state});
    lastMatch = state;
  }

  // Keep final shot totals and the roster while the clip plays.
  if (ended && replay)
    return out;

  // Include bots and players without a persistent account ID.
  qint64 blue = 0, orange = 0;
  const auto players = api.state.value("Players").toArray();
  QList<Member> roster;
  for (const auto &entry : players) {
    const auto player = entry.toObject();
    const int team = player.value("TeamNum").toInt(-1);
    if (trackRoster && (team == 0 || team == 1))
      roster.append(Member{player["PrimaryId"].toString(),
                           player["Name"].toString(), team,
                           botFlag(player).toBool()});
    if (team == 0)
      blue += player.value("Shots").toInt();
    else if (team == 1)
      orange += player.value("Shots").toInt();
  }
  // Goal replays rewind the counters. A saved replay is its own timeline.
  // Refresh on resume even for widgets loaded in the middle of a replay.
  if (api.mode == "match" &&
      (replay || goalReplay || state.value("isReplay").toBool())) {
    resumeShots = true;
  } else if (first || resumeShots || blue != blueShots ||
             orange != orangeShots) {
    resumeShots = false;
    blueShots = blue;
    orangeShots = orange;
    out.append({"TeamShotsChanged",
                {{"blue", blue},
                 {"orange", orange},
                 {"matchId", state.value("matchId")}}});
  }
  // A widget loaded during replay needs the first live roster on return.
  if (replay || api.historyReplay || state.value("isReplay").toBool()) {
    lastOpponents.reset();
    lastRoster.reset();
  } else {
    if (first || api.opponents != lastOpponents) {
      lastOpponents = api.opponents;
      out.append({"OpponentsChanged", {{"matchId", state.value("matchId")}}});
    }
    // Scoreboard order and changing stats do not change the lobby.
    if (trackRoster) {
      std::sort(roster.begin(), roster.end());
      if (first || roster != lastRoster) {
        lastRoster = std::move(roster);
        out.append({"RosterChanged", {{"matchId", state.value("matchId")}}});
      }
    } else {
      lastRoster.reset();
    }
  }
  return out;
}

QList<Event> Events::snapshot(const Api &api, bool trackPlayers,
                              bool trackRoster) {
  auto out = updates(api, trackRoster);
  auto add = [&](QString name, QJsonObject payload) {
    if (!guid.isEmpty())
      payload["matchId"] = guid;
    out.append({name, payload});
  };
  const auto state = out.first().data;
  const auto game = api.state.value("Game").toObject();

  if (replay || goalReplay || ended) {
    demoVictims.clear();
    hit = shot = {};
    modifiers.clear();
    crossbar.invalidate();
    previous.clear();
    possession = -1;
    return out;
  }
  auto next = state.value("score").toObject();
  if (!next.isEmpty() && !score.isEmpty() && score != next) {
    QJsonObject change{{"score", next}, {"previousScore", score}};
    add("TeamScoreChanged", change);
    int before = score.value("blue").toInt() - score.value("orange").toInt();
    int after = next.value("blue").toInt() - next.value("orange").toInt();
    if (after == 0 && before != 0)
      add("ScoreEqualized", change);
    if ((after > 0 && before <= 0) || (after < 0 && before >= 0)) {
      change["team"] = after > 0 ? 0 : 1;
      add("LeadChanged", change);
    }
  }
  if (!next.isEmpty()) {
    if (next.value("blue").toInt() + next.value("orange").toInt() > 1)
      firstGoal = false;
    score = next;
  }
  if (!overtime && game["bOvertime"].toBool()) {
    overtime = true;
    add("OvertimeStarted", state);
  }
  for (auto it = api.opponents.begin(); it != api.opponents.end(); ++it) {
    if (encountered.contains(it.key()))
      continue;
    encountered.insert(it.key());
    add("OpponentEncountered",
        {{"player", player(api, {{"PrimaryId", it.key()}})}});
  }

  int side = game["Ball"].toObject().value("TeamNum").toInt(-1);
  if (side != 0 && side != 1)
    side = -1;
  if (side >= 0 && possession >= 0 && side != possession) {
    QJsonObject change{{"team", side}, {"previousTeam", possession}};
    if (hit.fresh(250) &&
        hit.data.value("player").toObject().value("team").toInt(-1) == side)
      change["touch"] = hit.data;
    add("PossessionChanged", change);
  }
  possession = side;
  if (trackPlayers)
    playerChanges(api, out);
  else {
    previous.clear();
    demoVictims.clear();
  }
  return out;
}

void Events::resetBoost(Api &api) {
  demoVictims.clear();
  lowBoostTeam = -1;
  api.inferredZeroBoost = false;
  // Preserve other stats when a kickoff resets boost.
  for (auto &player : previous)
    player.remove("Boost");
}

void Events::updateBoost(Api &api) {
  // Live matches can omit Boost throughout an empty tank. Only extend a
  // local reading of 1 across consecutive omissions on the same team.
  const auto &me = api.me;
  const int team = me.value("TeamNum").toInt(-1);
  const bool playing = api.mode == "match" && api.onTeam && !replay &&
                       !demoVictims.contains(api.player) && !goalReplay &&
                       !ended && (team == 0 || team == 1) &&
                       (api.phase == "live" || api.phase == "unknown") &&
                       !me.value("bDemolished").toBool() &&
                       me.value("bHasCar").toBool(true);
  api.inferredZeroBoost =
      playing && lowBoostTeam == team && !me.contains("Boost");
  lowBoostTeam =
      playing && (me.value("Boost").toInt(-1) == 1 || api.inferredZeroBoost)
          ? team
          : -1;
}

void Events::playerChanges(const Api &api, QList<Event> &out) {
  QHash<QString, QJsonObject> current;
  for (auto entry : api.state["Players"].toArray()) {
    auto p = entry.toObject();
    const auto id = comparisonKey(p);
    if (id.isEmpty())
      continue;
    if (api.inferredZeroBoost && id == api.player)
      p["Boost"] = 0;
    // A duplicate invalidates the whole key, even if only one row has boost.
    if (current.contains(id))
      current[id] = {};
    else
      current.insert(id, p);
  }
  for (auto it = current.cbegin(); it != current.cend(); ++it) {
    const auto before = previous.value(it.key());
    const auto &now = it.value();
    if (before.isEmpty() || now.isEmpty()) {
      demoVictims.remove(it.key());
      continue;
    }
    if (before == now)
      continue;
    auto add = [&](QString name, QJsonObject data = {}) {
      data["player"] = describe(api, now);
      if (!guid.isEmpty())
        data["matchId"] = guid;
      out.append({name, data});
    };
    const int oldTouches = before.value("Touches").toInt(-1);
    const int touches = now.value("Touches").toInt(-1);
    if (oldTouches >= 0 && touches > oldTouches)
      add("BallTouch", {{"amount", touches - oldTouches}});
    if (Profile::valid(now.value("PrimaryId").toString())) {
      QJsonObject delta;
      for (QString field : {"Score", "Goals", "Assists", "Shots", "Saves",
                            "Touches", "Demos"}) {
        auto old = before[field], value = now[field];
        if (!old.isDouble() || !value.isDouble() || old == value)
          continue;
        field[0] = field[0].toLower();
        delta[field] = value.toInt() - old.toInt();
      }
      if (!delta.isEmpty())
        add("PlayerStatsChanged", {{"delta", delta}});
      if (before["bDemolished"].toBool() && now["bDemolished"].isBool() &&
          !now["bDemolished"].toBool())
        add("PlayerRespawned");
    }
    if (demoVictims.contains(it.key())) {
      if (before["Boost"] != now["Boost"] || now["bDemolished"].toBool() ||
          !now["bHasCar"].toBool(true))
        demoVictims.remove(it.key());
      continue;
    }
    if (api.phase == "countdown" || api.phase == "lobby" ||
        before["bDemolished"].toBool() || now["bDemolished"].toBool())
      continue;
    if (before["TeamNum"] != now["TeamNum"] ||
        !before["bHasCar"].toBool(true) || !now["bHasCar"].toBool(true))
      continue;
    int was = before["Boost"].toInt(-1), boost = now["Boost"].toInt(-1);
    if (was < 0 || boost < 0 || was > 100 || boost > 100 || was == boost)
      continue;
    if (boost < was)
      add("BoostConsumed", {{"amount", was - boost}});
    else
      add("BoostGained", {{"amount", boost - was}});
    if (boost == 0)
      add("BoostDepleted");
    if (boost == 100)
      add("BoostFull");
  }
  previous.swap(current);
}
