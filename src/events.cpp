#include "events.h"
#include <algorithm>
#include <cmath>

static const QStringList stats = {
    "Shot",           "Save",       "EpicSave",      "Assist",
    "Center",         "Clear",      "BicycleHit",    "FlipReset",
    "HatTrick",       "AerialGoal", "BackwardsGoal", "BicycleGoal",
    "LongGoal",       "TurtleGoal", "OvertimeGoal",  "PoolShot",
    "HoopsSwishGoal", "OwnGoal",    "MVP",           "Playmaker",
    "Savior",         "HighFive",   "LowFive"};

// Lifecycle callbacks belong to a single plugin and never enter events.watch.
const QStringList Events::localEvents = {"Loaded", "SettingsChanged",
                                         "MatchReset", "Preview", "BingoState"};

const QStringList Events::playerEvents = {"PlayerStatsChanged",
                                          "PlayerRespawned", "BoostConsumed",
                                          "BoostDepleted", "BoostFull"};

const QStringList &Events::names() {
  static const QStringList names =
      stats + playerEvents +
      QStringList{
          "Connected",         "Disconnected",      "IdentityChanged",
          "StateUpdated",      "MatchChanged",      "TeamShotsChanged",
          "OpponentsChanged",  "RosterChanged",     "ClockUpdated",
          "MatchCreated",      "MatchStarted",      "MatchEnded",
          "MatchResult",       "MatchDestroyed",    "MatchPaused",
          "MatchResumed",      "CountdownStarted",  "RoundStarted",
          "OvertimeStarted",   "GoalReplayStarted", "GoalReplayWillEnd",
          "GoalReplayEnded",   "ReplayCreated",     "PodiumStarted",
          "PlayerJoined",      "PlayerLeft",        "OpponentEncountered",
          "PlayerDemolished",  "BoostPickedUp",     "BallHit",
          "FirstTouch",        "CrossbarHit",       "GoalScored",
          "TeamScoreChanged",  "LeadChanged",       "ScoreEqualized",
          "StatAwarded",       "PossessionChanged", "FirstGoal",
          "MatchPhaseChanged", "MatchAbandoned",    "HistoryReset"};
  return names;
}

static QJsonValue botFlag(const QJsonObject &player) {
  const auto flag = player.value("bBot");
  // Named bots in private matches can share this placeholder without bBot.
  if (!flag.isBool() && player.value("PrimaryId").toString() == "Unknown|0|0" &&
      !player.value("Name").toString().isEmpty())
    return true;
  return flag;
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
                  {"boost", p["Boost"]},
                  {"isBot", botFlag(p)}};
  if (Profile::valid(id)) {
    out["id"] = id;
    out["platform"] = id.section('|', 0, 0);
    out["previousMatches"] = api.opponents.value(id);
    if (!api.player.isEmpty()) {
      out["isMe"] = id == api.player;
      if ((mine == 0 || mine == 1) && (team == 0 || team == 1)) {
        out["isTeammate"] = team == mine && id != api.player;
        out["isOpponent"] = team != mine && id != api.player;
      }
    }
  }
  return out;
}

QJsonObject Events::player(const Api &api, QJsonObject ref) {
  if (ref.contains("PlayerName"))
    ref["Name"] = ref.value("PlayerName");
  const auto id = ref.value("PrimaryId").toString();
  const auto name = ref.value("Name").toString();
  QJsonObject found;
  for (auto entry : api.state["Players"].toArray()) {
    auto p = entry.toObject();
    if (!id.isEmpty()) {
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
  return describe(api, found.isEmpty() ? ref : found);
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
      name == "Disconnected" || name == "ReplayCreated")
    api.spectating = api.onTeam = false;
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
    add("GoalReplayStarted");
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
    QJsonObject result{{"winner", d["WinnerTeamNum"]}};
    if (!score.isEmpty())
      result["score"] = score;
    const int winner = d["WinnerTeamNum"].toInt(-1);
    const int mine = api.me.value("TeamNum").toInt(-1);
    if (!api.spectating && (winner == 0 || winner == 1) &&
        (mine == 0 || mine == 1))
      result["won"] = mine == winner;
    add(name, result);
  } else if (name == "PlayerJoined" || name == "PlayerLeft") {
    add(name, {{"player", player(api, d)}});
  } else if (!replay && (!ended || name == "StatfeedEvent") &&
             !d["bReplay"].toBool()) {
    if (name == "GoalScored") {
      QJsonObject goal{{"speed", d["GoalSpeed"]},
                       {"roundSeconds", d["GoalTime"]}};
      auto scorer = player(api, d["Scorer"].toObject());
      if (!scorer.isEmpty())
        goal["scorer"] = scorer;
      auto assist = player(api, d["Assister"].toObject());
      if (!assist.isEmpty())
        goal["assister"] = assist;
      auto touch =
          player(api, d["BallLastTouch"].toObject()["Player"].toObject());
      if (!touch.isEmpty())
        goal["lastTouch"] = touch;
      goal["isOvertime"] =
          api.state.value("Game").toObject().value("bOvertime");
      add(name, goal);
      if (firstGoal) {
        firstGoal = false;
        add("FirstGoal", goal);
      }
    } else if (name == "BallHit") {
      QJsonArray people;
      for (auto ref : d["Players"].toArray())
        people.append(player(api, ref.toObject()));
      auto ball = d["Ball"].toObject();
      QJsonObject hit{{"players", people},
                      {"speed", ball.value("PostHitSpeed")},
                      {"previousSpeed", ball.value("PreHitSpeed")}};
      add(name, hit);
      if (kickoff) {
        kickoff = false;
        add("FirstTouch", hit);
      }
    } else if (name == "CrossbarHit") {
      add(name,
          {{"speed", d["BallSpeed"]},
           {"lastTouch",
            player(api, d["BallLastTouch"].toObject()["Player"].toObject())}});
    } else if (name == "BoostPickup") {
      add("BoostPickedUp", {{"player", player(api, d["Player"].toObject())},
                            {"amount", d["BoostAmount"]},
                            {"type", d["BoostType"]}});
    } else if (name == "StatfeedEvent") {
      auto stat = d["EventName"].toString();
      auto main = player(api, d["MainTarget"].toObject());
      auto other = player(api, d["SecondaryTarget"].toObject());
      if (stat == "Demolish") {
        add("PlayerDemolished", {{"attacker", main}, {"victim", other}});
      } else {
        QJsonObject award{{"stat", stat}, {"player", main}};
        if (!other.isEmpty())
          award["other"] = other;
        add(stats.contains(stat) ? stat : "StatAwarded", award);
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
  const auto speed =
      api.state.value("Game").toObject().value("Ball").toObject().value(
          "Speed");
  if (speed.isDouble() && speed.toDouble() >= 0)
    out.first().data["ballSpeed"] = speed;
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

  if (replay || ended) {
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
  if (side >= 0 && possession >= 0 && side != possession)
    add("PossessionChanged", {{"team", side}, {"previousTeam", possession}});
  possession = side;
  if (trackPlayers)
    playerChanges(api, out);
  else
    previous.clear();
  return out;
}

void Events::playerChanges(const Api &api, QList<Event> &out) {
  QHash<QString, QJsonObject> current;
  for (auto entry : api.state["Players"].toArray()) {
    const auto p = entry.toObject();
    auto id = p["PrimaryId"].toString();
    if (!Profile::valid(id))
      continue;
    if (current.contains(id))
      current[id] = {};
    else
      current.insert(id, p);
  }
  for (auto it = current.cbegin(); it != current.cend(); ++it) {
    const auto before = previous.value(it.key());
    const auto &now = it.value();
    if (before.isEmpty() || now.isEmpty() || before == now)
      continue;
    auto add = [&](QString name, QJsonObject data = {}) {
      data["player"] = describe(api, now);
      if (!guid.isEmpty())
        data["matchId"] = guid;
      out.append({name, data});
    };
    QJsonObject delta;
    for (QString field :
         {"Score", "Goals", "Assists", "Shots", "Saves", "Touches", "Demos"}) {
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
    if (before["bDemolished"].toBool() || now["bDemolished"].toBool())
      continue;
    int was = before["Boost"].toInt(-1), boost = now["Boost"].toInt(-1);
    if (was < 0 || boost < 0 || was > 100 || boost > 100 || was == boost)
      continue;
    if (boost < was)
      add("BoostConsumed", {{"amount", was - boost}});
    if (boost == 0)
      add("BoostDepleted");
    if (boost == 100)
      add("BoostFull");
  }
  previous.swap(current);
}
