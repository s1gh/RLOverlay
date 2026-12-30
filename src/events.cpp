#include "events.h"

static const QStringList stats = {
    "Shot",           "Save",       "EpicSave",      "Assist",
    "Center",         "Clear",      "BicycleHit",    "FlipReset",
    "HatTrick",       "AerialGoal", "BackwardsGoal", "BicycleGoal",
    "LongGoal",       "TurtleGoal", "OvertimeGoal",  "PoolShot",
    "HoopsSwishGoal", "OwnGoal",    "MVP",           "Playmaker",
    "Savior",         "HighFive",   "LowFive"};

const QStringList Events::playerEvents = {"PlayerStatsChanged",
                                          "PlayerRespawned", "BoostConsumed",
                                          "BoostDepleted", "BoostFull"};

QStringList Events::names() {
  return stats + playerEvents +
         QStringList{"Connected",         "Disconnected",
                     "IdentityChanged",   "StateUpdated",
                     "ClockUpdated",      "MatchCreated",
                     "MatchStarted",      "MatchEnded",
                     "MatchDestroyed",    "MatchPaused",
                     "MatchResumed",      "CountdownStarted",
                     "RoundStarted",      "OvertimeStarted",
                     "GoalReplayStarted", "GoalReplayWillEnd",
                     "GoalReplayEnded",   "ReplayCreated",
                     "PodiumStarted",     "PlayerJoined",
                     "PlayerLeft",        "OpponentEncountered",
                     "PlayerDemolished",  "BoostPickedUp",
                     "BallHit",           "FirstTouch",
                     "CrossbarHit",       "GoalScored",
                     "TeamScoreChanged",  "LeadChanged",
                     "ScoreEqualized",    "StatAwarded",
                     "PossessionChanged", "FirstGoal",
                     "MatchPhaseChanged", "MatchAbandoned",
                     "HistoryReset"};
}

static QJsonObject describe(const Api &api, const QJsonObject &p) {
  const auto id = p["PrimaryId"].toString();
  const int team = p["TeamNum"].toInt(-1), mine = api.me["TeamNum"].toInt(-1);
  QJsonObject out{{"name", p["Name"]},       {"team", p["TeamNum"]},
                  {"shots", p["Shots"]},     {"goals", p["Goals"]},
                  {"saves", p["Saves"]},     {"assists", p["Assists"]},
                  {"touches", p["Touches"]}, {"demos", p["Demos"]},
                  {"score", p["Score"]},     {"boost", p["Boost"]},
                  {"isBot", p["bBot"]}};
  if (Profile::valid(id)) {
    out["id"] = id;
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

QJsonObject Events::match(const Api &api) {
  const auto game = api.state["Game"].toObject();
  QJsonObject result{{"phase", api.phase},
                     {"isSavedReplay", api.historyReplay},
                     {"matchId", api.state.value("MatchGuid")},
                     {"seconds", game["TimeSeconds"]},
                     {"isOvertime", game["bOvertime"]},
                     {"isReplay", game["bReplay"]}};
  QJsonObject points;
  for (auto entry : game["Teams"].toArray()) {
    const auto team = entry.toObject();
    int side = team["TeamNum"].toInt(-1);
    if ((side == 0 || side == 1) && team["Score"].isDouble())
      points[side == 0 ? "blue" : "orange"] = team["Score"];
  }
  if (points.size() == 2)
    result["score"] = points;
  return result;
}

QList<Event> Events::process(Api &api, const QString &name,
                             const QJsonObject &d, bool trackPlayers) {
  QList<Event> out;
  auto id = d["MatchGuid"].toString();
  if (name == "HistoryReset")
    return {{name, {{"id", api.player}}}};
  if (name == "IdentityChanged") {
    encountered.clear();
    return {{name, {{"id", d["PrimaryId"]}}}};
  }
  if (name == "Connected")
    return {{name, {}}};
  const bool acceptsNewId = name == "MatchCreated" || name == "ReplayCreated" ||
                            name == "UpdateState" ||
                            name == "MatchInitialized" || guid.isEmpty();
  if (!id.isEmpty() && id != guid && !acceptsNewId)
    return {};
  const bool changedId = !id.isEmpty() && id != guid;
  if (name == "ReplayCreated" || changedId ||
      (name == "MatchCreated" && id.isEmpty())) {
    *this = {};
    guid = id;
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
    previous.clear();
    possession = -1;
    score = {};
    kickoff = replay = canAbandon = firstGoal = false;
    phase("none");
    out.append({name, {}});
    return out;
  }
  if (name == "MatchDestroyed") {
    if (canAbandon && !ended)
      add("MatchAbandoned");
    phase("none");
    add(name);
    *this = {};
    return out;
  }
  if (name == "UpdateState") {
    const auto game = d["Game"].toObject();
    replay = api.historyReplay || game["bReplay"].toBool(replay);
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
    out.append(snapshot(api, trackPlayers));
    return out;
  }
  if (name == "ReplayCreated") {
    replay = true;
    phase("replay");
    add(name, {{"fileName", d["FileName"]}, {"date", d["Date"]}});
  } else if (api.historyReplay) {
    return out;
  } else if (name == "MatchCreated") {
    phase("lobby");
    add(name);
  } else if (name == "MatchPaused") {
    if (api.phase != "paused")
      beforePause = api.phase;
    phase("paused");
    add(name);
  } else if (name == "MatchUnpaused") {
    if (api.phase == "paused")
      phase(beforePause);
    add("MatchResumed");
  } else if (name == "CountdownBegin") {
    replay = false;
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
    replay = true;
    phase("replay");
    add("GoalReplayStarted");
  } else if (name == "GoalReplayWillEnd") {
    add(name);
  } else if (name == "GoalReplayEnd") {
    replay = false;
    if (api.phase == "replay")
      phase(ended ? "ended" : "unknown");
    add("GoalReplayEnded");
  } else if (name == "ClockUpdatedSeconds")
    add("ClockUpdated",
        {{"seconds", d["TimeSeconds"]}, {"isOvertime", d["bOvertime"]}});
  else if (name == "MatchInitialized" || name == "RoundStarted") {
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
  } else if (name == "MatchEnded" && !ended && !replay &&
             !d["bReplay"].toBool()) {
    ended = true;
    phase("ended");
    QJsonObject result{{"winner", d["WinnerTeamNum"]}};
    if (!score.isEmpty())
      result["score"] = score;
    const int winner = d["WinnerTeamNum"].toInt(-1);
    const int mine = api.me.value("TeamNum").toInt(-1);
    if ((winner == 0 || winner == 1) && (mine == 0 || mine == 1))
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

QList<Event> Events::snapshot(const Api &api, bool trackPlayers) {
  QList<Event> out;
  auto add = [&](QString name, QJsonObject payload) {
    if (!guid.isEmpty())
      payload["matchId"] = guid;
    out.append({name, payload});
  };
  auto state = match(api);
  add("StateUpdated", state);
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
