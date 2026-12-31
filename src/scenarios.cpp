#include "overlay.h"
#include <QJsonArray>

const QMap<QString, QString> Preview::scenarios{
    {"match", "Live match with a score and shots"},
    {"freeplay", "Free Play"},
    {"training", "Custom Training"},
    {"spectator", "Watch from outside both teams"},
    {"goal-replay", "Goal replay with rewound shot totals"},
    {"saved-replay", "Watch a saved replay"},
    {"overtime", "Tied game in overtime"},
    {"post-match", "A win followed by the podium"},
    {"disconnected", "Lose the Stats API connection"}};

// The console and validator exercise the same packet path as live games.
void Overlay::playScenario(const QString &name) {
  send("MatchDestroyed", {});
  if (name == "disconnected") {
    send("Disconnected", {});
    return;
  }
  auto sample = Feed::sample(0);
  auto game = sample.value("Game").toObject();
  auto players = sample.value("Players").toArray();
  auto local = players.first().toObject();
  local["PrimaryId"] = profile.api.player;
  if (name == "spectator") {
    local["PrimaryId"] = "Steam|456|0";
    local["bHasCar"] = true;
  }
  players[0] = local;
  if (name == "freeplay" || name == "training")
    players.removeLast();
  game["PlaylistId"] = name == "freeplay" ? 9 : name == "training" ? 21 : 6;
  const bool playback = name == "saved-replay";
  game["bReplay"] = playback;
  game["bOvertime"] = name == "overtime";
  game["TimeSeconds"] = name == "overtime"     ? 12
                        : name == "post-match" ? 0
                                               : 180;
  game["Teams"] = QJsonArray{
      QJsonObject{{"TeamNum", 0}, {"Score", name == "overtime" ? 1 : 2}},
      QJsonObject{{"TeamNum", 1}, {"Score", 1}}};
  sample["MatchGuid"] = "demo-" + name;
  sample["Players"] = players;
  sample["Game"] = game;
  const QJsonObject id{{"MatchGuid", sample.value("MatchGuid")}};
  if (playback)
    send("ReplayCreated", id);
  else {
    send("MatchCreated", id);
    send("MatchInitialized", id);
    send("RoundStarted", id);
  }
  send("UpdateState", sample);
  if (name == "goal-replay") {
    send("GoalScored", {{"Scorer", local}, {"GoalSpeed", 112}});
    send("GoalReplayStart", id);
    local["Shots"] = 1;
    players[0] = local;
    game["bReplay"] = true;
    sample["Players"] = players;
    sample["Game"] = game;
    send("UpdateState", sample);
  } else if (name == "post-match") {
    send("MatchEnded", {{"WinnerTeamNum", 0}});
    send("PodiumStart", id);
  }
}

int Overlay::validatePlugin(const QString &id) {
  if (id.isEmpty() || id == "stop" || !manager.installedIds().contains(id)) {
    qCritical().noquote() << "No plugin.json in"
                          << cli.value(cli.isSet("pack-plugin")
                                           ? "pack-plugin"
                                           : "validate-plugin");
    return 2;
  }
  observe("UpdateState", Feed::sample(0));
  observe("RoundStarted", {});
  const auto error = manager.preview(id);
  if (!error.isEmpty()) {
    qCritical().noquote() << error;
    return 2;
  }
  auto &widget = *manager.active.front();
  for (const auto &scenario : Preview::scenarios.keys()) {
    playScenario(scenario);
    if (!widget.error.isEmpty()) {
      qCritical().noquote() << id << scenario << widget.error;
      return 2;
    }
  }
  qInfo().noquote() << id << "passed validation across"
                    << Preview::scenarios.size() << "scenarios";
  return 0;
}
