#include "overlay.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <utility>

static bool hudReady(const Api &api, const QStringList &starts) {
  if (api.state.value("Game").toObject().isEmpty())
    return false;
  if (api.mode == "freeplay" || api.mode == "training" || api.mode == "replay")
    return true;
  if (!starts.isEmpty())
    return starts.size() > 1 || starts.first() != "MatchCreated";

  // On reconnect we may have missed MatchCreated. An empty or spectator-only
  // roster can already have a field, a ball and a full match clock.
  for (const auto &entry : api.state.value("Players").toArray()) {
    const int team = entry.toObject().value("TeamNum").toInt(-1);
    if (team == 0 || team == 1)
      return true;
  }
  return false;
}

QList<Event> Overlay::observe(const QString &event, const QJsonObject &data) {
  profile.observe(event, data);
  const auto &api = profile.api;
  auto batch = events.process(profile.api, event, data,
                              trackPlayers || boostMonitor.active() ||
                                  bingo.needsRespawns(),
                              trackRoster);
  if (api.state.isEmpty())
    gameReady = false;
  else if (!gameReady)
    gameReady = hudReady(api, events.startEvents());
  return batch;
}

void Overlay::send(const QString &event, const QJsonObject &data) {
  const auto start = metrics.beginDispatch(event);
  if (listener)
    return;
  // Never carry a delayed goal into another play or a different identity.
  if (!goalBatch.isEmpty()) {
    const auto id = data.value("MatchGuid").toString();
    const auto game = data.value("Game").toObject();
    static const QSet<QString> boundaries{
        "Disconnected",     "IdentityChanged", "MatchCreated",
        "MatchInitialized", "MatchEnded",      "MatchDestroyed",
        "CountdownBegin",   "RoundStarted",    "GoalReplayStart",
        "GoalReplayEnd",    "ReplayCreated",   "PodiumStart"};
    const bool secondGoal =
        event == "GoalScored" &&
        std::any_of(goalBatch.cbegin(), goalBatch.cend(),
                    [](const Event &e) { return e.name == "GoalScored"; });
    if (secondGoal || goalTimer.remainingTime() == 0 ||
        boundaries.contains(event) ||
        (!id.isEmpty() &&
         id != goalBatch.first().data.value("matchId").toString()) ||
        game.value("bReplay").toBool() || game.value("bHasWinner").toBool() ||
        goalBatch.size() >= 8)
      flushGoal();
  }
  const auto oldPhase = profile.api.phase;
  const auto oldMode = profile.api.mode;
  const bool wasSavedReplay = profile.api.historyReplay;
  const bool hadSnapshot = !profile.api.state.isEmpty();
  const bool wasMenu = inGameMenu();
#ifdef Q_OS_WIN
  // On a game restart Windows can announce the foreground window before
  // it's visible. Recheck the actual foreground, never infer focus from data.
  if (live && focus.refreshForeground &&
      (event == "Connected" ||
       (!focus.autoOpenPanels && !hadSnapshot && event == "UpdateState")))
    focus.refreshForeground();
#endif
  const bool wasReady = gameReady;
  const auto previousMatch = profile.matchId();
  const bool wasPlaying = wasReady && oldMode == "match" && profile.api.onTeam;
  auto batch = observe(event, data);
  boostMonitor.observe(profile.api, event, data, batch);
  if (trace)
    trace->record(event, data, batch, profile.api);
  const auto &api = profile.api;
  const bool menuChanged = wasMenu != inGameMenu() || event == "Connected" ||
                           event == "Disconnected";
  // Late roster events after teardown do not mean a new match started.
  if (panelSurface && live &&
      (menuChanged || event == "MatchDestroyed" || oldPhase != api.phase ||
       oldMode != api.mode || hadSnapshot != !api.state.isEmpty()) &&
      !cli.isSet("no-menu-click-through")) {
    const bool menu = inGameMenu();
#ifdef Q_OS_WIN
    PanelInput::setMenuClickThrough(*panelSurface, menu || !feed.connected());
#else
    PanelInput::setMenuClickThrough(*panelSurface, menu);
#endif
  }
  if (previousMatch != profile.matchId() || !gameReady)
    chat.cancel();
  // Remember every finish, even if we skip chat. Never send on reconnect.
  if (live && oldPhase != api.phase &&
      (api.phase == "ended" || api.phase == "podium") &&
      profile.rememberFinish() && previousMatch == api.finishedId &&
      wasPlaying && api.onTeam && !api.spectating && !api.player.isEmpty())
    chat.matchEnded();
  if (event == "UpdateState") {
    rate.observe(metrics.elapsed());
    if (live) {
      const auto status = profile.playerStatus(true);
      if (!status.isEmpty())
        console.write(status);
    }
  } else if (event == "Disconnected" ||
             (hadSnapshot && profile.api.state.isEmpty()))
    rate = {};
  if (settings)
    settings->updatePlayers();
  if (launcher)
    launcher->updatePlayers();
  // Reuse the snapshot already built for high-frequency updates.
  QJsonObject match;
  if (event == "UpdateState") {
    for (const auto &item : batch)
      if (item.name == "StateUpdated") {
        match = item.data;
        break;
      }
  } else if (event == "IdentityChanged" || oldPhase != profile.api.phase ||
             oldMode != profile.api.mode ||
             wasSavedReplay != profile.api.historyReplay ||
             (hadSnapshot && profile.api.state.isEmpty())) {
    match = Events::match(profile.api);
  }
  const bool reset =
      (!previousMatch.isEmpty() && !profile.matchId().isEmpty() &&
       previousMatch != profile.matchId()) ||
      std::any_of(batch.cbegin(), batch.cend(), [](const Event &e) {
        return e.name == "MatchCreated" || e.name == "MatchDestroyed" ||
               e.name == "Disconnected" || e.name == "ReplayCreated";
      });
  if (Api::rawEvents.contains(event))
    batch.prepend({"raw." + event, data});
  if (reset) {
    manager.resetMatch();
    batch.prepend({"MatchReset", {}});
  }
  if (live && bingo.playing())
    bingo.observe(profile, batch);
  // Only the normalized callbacks wait. Raw events and match state stay live.
  if (event == "GoalScored" ||
      (event == "StatfeedEvent" && data.value("EventName") == "Assist")) {
    const bool goal =
        event == "GoalScored" && !data.value("Scorer").toObject().isEmpty();
    for (auto it = batch.begin(); it != batch.end();) {
      if (it->name == "Assist" ||
          (goal && (it->name == "FirstGoal" || it->name == "GoalScored"))) {
        if (goalBatch.isEmpty() || it->name == "GoalScored")
          goalTimer.start(Events::goalWindowMs);
        goalBatch.append(*it);
        it = batch.erase(it);
      } else {
        ++it;
      }
    }
  }
  publish(batch, match,
          menuChanged || oldPhase != api.phase || oldMode != api.mode, wasReady,
          event);
  metrics.dispatched(start);
}

void Overlay::flushGoal() {
  if (goalBatch.isEmpty())
    return;
  goalTimer.stop();
  auto batch = std::exchange(goalBatch, {});
  if (std::any_of(batch.cbegin(), batch.cend(),
                  [](const Event &e) { return e.name == "GoalScored"; }))
    for (auto &item : batch)
      events.completeGoal(item);
  publish(batch, {}, false, gameReady, "GoalScored");
}

void Overlay::publish(const QList<Event> &batch, const QJsonObject &match,
                      bool phaseChanged, bool wasReady, const QString &event) {
  const auto &api = profile.api;
  if (!watched.isEmpty() && console.isVisible()) {
    for (const auto &item : batch)
      if (item.name == watched)
        console.write(item.name + " " +
                          QString::fromUtf8(QJsonDocument(item.data).toJson(
                              QJsonDocument::Compact)),
                      Console::Event);
  }
  QStringList changes;
  for (auto &p : manager.active) {
    const auto before = metrics.now();
    const bool wasVisible = p->visibleInMatch();
    bool healthy = p->error.isEmpty();
    bool changed = false;
    for (const auto &item : batch)
      changed |= p->deliver(item.name, item.data, motion);
    if (!match.isEmpty())
      p->updateVisibility(match);
    const bool bingoPhase = p->id == "bingo" && phaseChanged;
    if (bingoPhase)
      bingoInput(*p);
    if (bingoPhase || wasReady != gameReady ||
        wasVisible != p->visibleInMatch()) {
      // The compositor may keep a transparent HUD window mapped. Log the
      // game decision independently of focus and desktop window state.
      const bool allowed = gameReady && p->visibleInMatch();
      if (allowed != (wasReady && wasVisible))
        changes << p->id + (allowed ? " shown" : " hidden");
      const bool shown = enabled(*p) && focus.hudVisible;
      p->setHudState(shown ? HudState::Visible : HudState::Hidden, openPanel());
    }
    if (changed && editor)
      editor->refreshWidget(p->id, p->editorImage());
    if (healthy && !p->error.isEmpty()) {
      console.write(p->id + ": " + p->error, Console::Error);
      updatePluginCommands();
    }
    metrics.delivered(*p, before);
  }
  if (!changes.isEmpty()) {
    const auto game = profile.api.state.value("Game").toObject();
    QString context = profile.api.mode + "/" + profile.api.phase;
    if (game["bReplay"].toBool())
      context += " bReplay";
    if (game["bHasWinner"].toBool())
      context += " bHasWinner";
    visibilityHistory << QString("%1ms  %2  %3  %4")
                             .arg(metrics.elapsed())
                             .arg(event, context, changes.join(", "));
    if (visibilityHistory.size() > 10)
      visibilityHistory.removeFirst();
  }
}
