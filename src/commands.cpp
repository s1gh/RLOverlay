#include "animationprofiles.h"
#include "jsonfile.h"
#include "overlay.h"
#include <QApplication>

QMap<QString, QString> Overlay::arguments(const QStringList &words) {
  QMap<QString, QString> values;
  const auto &cmd = words.first();
  if (cmd == "boost.info" && words.size() == 1)
    return {{"start", "Reset counters and collect boost samples"},
            {"stop", "Stop collecting and show the results"}};
  if (dev && cmd == "scenario" && words.size() == 1)
    return Preview::scenarios;
  if (dev && cmd == "events.emit" && words.size() == 1) {
    for (const auto &event : Api::rawEvents)
      values[event] = "Simulate Stats API packet";
  } else if (cmd == "profile" && words.size() == 1) {
    for (const auto &name : animationProfiles)
      values[name] = name == rendering ? "Active" : "Animation profile";
  } else if (cmd == "events.list" && words.size() == 1) {
    for (const auto &group : Events::groups())
      values[group.title] = group.summary;
    values["all"] = "Show every watchable event";
    values["spectator"] = "Events limited to spectators";
  } else if (cmd == "events.watch" && words.size() == 1) {
    for (const auto &group : Events::groups())
      for (const auto &event : group.events)
        values[event.name] = (event.name == watched ? "Watching · " : "") +
                             (event.condition.isEmpty()
                                  ? event.detail
                                  : event.condition + " · " + event.detail);
  } else if (cmd == "player.select" && words.size() == 1) {
    return profile.playerChoices();
  } else if (cmd == "bind") {
    values = shortcuts.arguments(words);
    if (!chatEnabled())
      values.removeIf([](auto it) { return it.key().startsWith("chat"); });
    return values;
  } else {
    return manager.arguments(words);
  }
  return values;
}

QString Overlay::confirmation(const QString &cmd) {
  const auto account = profile.api.player;
  const auto source = live ? QString("live") : QString("test");
  if (cmd == "factory.reset")
    return live ? "Erase local player selection, all encounter history, live "
                  "and test plugin data and settings, layouts, console "
                  "preferences, connection settings and shortcuts. RLOverlay "
                  "will exit."
                : "Erase all test plugin data and settings, then exit. Live "
                  "data and shared preferences will be kept.";
  if (cmd.startsWith("plugin.data.reset ") && cmd.count(' ') == 1)
    return "Erase " + source + " storage for " + cmd.section(' ', 1) +
           " across all accounts. Keep settings and layouts.";
  if (cmd.startsWith("plugin.reset ") && cmd.count(' ') == 1)
    return "Restore default settings and visibility for " +
           cmd.section(' ', 1) + ". Keep saved data.";
  if (cmd == "bind reset")
    return "Restore all default shortcuts.";
  const auto scope = account.isEmpty()
                         ? QString("?")
                         : " (" + source + " account " + account + ").";
  if (cmd == "player.history.reset")
    return "Erase encounter history and keep notes" + scope;
  const auto key = cmd.section(' ', 0, 0);
  if (key.endsWith(".reset") && manager.commands().contains(key)) {
    const auto description =
        manager.arguments({key}).value(cmd.section(' ', 1));
    if (!description.isEmpty())
      return description + scope;
    return manager.commands().value(key, "Run " + cmd) + scope;
  }
  if (key.startsWith("plugin.") && key.count('.') == 2)
    if (auto *plugin = manager.find(key.section('.', 1, 1)))
      return plugin->confirmation(key.section('.', 2), cmd.section(' ', 1));
  return {};
}

QString Overlay::applyProfile(const QString &name) {
  if (!animationProfiles.contains(name))
    return "Use profile competitive, profile balanced or profile quality";
  if (noMotion)
    return "Widget animations disabled at launch";
  if (!store.saveProfile(name))
    return "Could not save profile";
  configureMotion(name);
  return {};
}

QString Overlay::applyShortcut(const QString &args) {
  auto error = shortcuts.change(args);
  if (error.isEmpty())
    installShortcuts();
  return error;
}

void Overlay::identityChanged(const QString &previous) {
  if (previous == profile.api.player)
    return;
  send("IdentityChanged", {{"PrimaryId", profile.api.player}});
  if (mode == "demo" && demoTracker)
    feed.restartDemoStreak();
}

bool Overlay::clearHistory() {
  if (!profile.resetHistory())
    return false;
  send("HistoryReset", {});
  return true;
}

// Report counts and ID presence so the output can be shared without player
// data.
QString Overlay::gameInfo() const {
  if (live && !feed.connected())
    return "Waiting for the Rocket League Stats API connection.";
  const auto &api = profile.api;
  const auto &starts = events.startEvents();
  QStringList lines{"Game mode\t" + api.mode, "Overlay phase\t" + api.phase,
                    "Start events\t" + (starts.isEmpty()
                                            ? QString("None observed")
                                            : starts.join(", "))};
  auto withHistory = [&] {
    if (visibilityHistory.isEmpty())
      lines << "HUD\tNo game visibility changes since launch";
    for (const auto &change : visibilityHistory)
      lines << "HUD\t" + change;
    return lines.join('\n');
  };
  if (api.state.isEmpty()) {
    lines << "UpdateState\tNo current snapshot";
    return withHistory();
  }

  if (live)
    lines << "UpdateState\t" + rate.description(metrics.elapsed());

  auto field = [](const QJsonValue &value) -> QString {
    if (value.isUndefined())
      return "missing";
    if (value.isNull())
      return "null";
    if (value.isString() && value.toString().isEmpty())
      return "empty";
    return value.toVariant().toString().simplified();
  };
  const auto game = api.state.value("Game").toObject();
  const auto guid = api.state.value("MatchGuid");
  const bool noId =
      guid.isUndefined() || guid.isNull() || guid == QJsonValue("");
  lines << "PlaylistId\t" + field(game.value("PlaylistId"))
        << "MatchGuid\t" + (noId ? field(guid) : "present")
        << "Arena\t" + field(game.value("Arena"));

  lines << QString("isSpectating\t") + (api.spectating ? "true" : "false");
  const auto players = api.state.value("Players");
  if (players.isArray()) {
    int blue = 0, orange = 0, bots = 0, unmarked = 0;
    const auto roster = players.toArray();
    for (const auto &entry : roster) {
      const auto player = entry.toObject();
      const int team = player["TeamNum"].toInt(-1);
      blue += team == 0;
      orange += team == 1;
      bots += player["bBot"].toBool();
      unmarked += !player["bBot"].isBool();
    }
    lines << QString("Players\t%1 total, %2 blue, %3 orange, %4 other")
                 .arg(roster.size())
                 .arg(blue)
                 .arg(orange)
                 .arg(roster.size() - blue - orange)
          << QString("bBot\t%1 true, %2 false, %3 unknown")
                 .arg(bots)
                 .arg(roster.size() - bots - unmarked)
                 .arg(unmarked);
  } else {
    lines << "Players\t" + field(players);
  }

  const auto teams = game.value("Teams");
  QStringList scores;
  for (const auto &entry : teams.toArray()) {
    const auto team = entry.toObject();
    scores << "Team " + field(team["TeamNum"]) + " = " + field(team["Score"]);
  }
  lines << "Teams / Score\t" + (!teams.isArray()   ? field(teams)
                                : scores.isEmpty() ? QString("empty")
                                                   : scores.join(", "));
  for (const auto *key : {"TimeSeconds", "bOvertime", "bReplay", "bHasWinner"})
    lines << QString(key) + '\t' + field(game.value(key));
  return withHistory();
}

void Overlay::execute(const QString &cmd) {
  const auto command = cmd.section(' ', 0, 0);
  const auto args = cmd.section(' ', 1);
  if (dev && command == "plugin.preview") {
    const auto &id = args;
    if (id.isEmpty() || id.contains(' ')) {
      console.write("Use plugin.preview <id> or plugin.preview stop",
                    Console::Warning);
      return;
    }
    if (id != "stop") {
      if (!manager.installedIds().contains(id)) {
        console.write("Unknown plugin: " + id, Console::Warning);
        return;
      }
      // Start a fresh match on selection. File saves keep the current state.
      observe("MatchDestroyed", {});
      observe("UpdateState", Feed::sample(0));
      observe("RoundStarted", {});
    }
    previewId = id;
    preview->reload();
  } else if (dev && command == "scenario") {
    if (manager.active.empty())
      console.write("Select a plugin with plugin.preview first",
                    Console::Warning);
    else if (!Preview::scenarios.contains(args))
      console.write("Use scenario " + Preview::scenarios.keys().join(" | "),
                    Console::Warning);
    else {
      playScenario(args);
      console.write("Scenario " + args);
    }
  } else if (dev && command == "events.emit") {
    const auto event = cmd.section(' ', 1, 1, QString::SectionSkipEmpty);
    auto json = cmd.section(' ', 2, -1, QString::SectionSkipEmpty);
    auto payload = QJsonDocument::fromJson(json.isEmpty() ? QByteArray("{}")
                                                          : json.toUtf8());
    if (!Api::rawEvents.contains(event) || !payload.isObject()) {
      console.write("Use events.emit <Stats API event> [JSON object]",
                    Console::Warning);
      return;
    }
    send(event, payload.object());
  } else if (cmd == "quit")
    qApp->quit();
  else if (cmd == "factory.reset") {
    // Keep simulated runs isolated from the shared display and live files.
    const bool shared =
        !live || (store.resetAll() && shortcuts.change("reset").isEmpty() &&
                  console.resetPreferences() &&
                  saveJson(configDir + "/plugins-preview.json", {}) &&
                  saveJson(configDir + "/chat.json", {}) &&
                  saveJson(configDir + "/game.json", {}));
    if (!shared || !profile.resetAll() || !manager.resetAll()) {
      console.write("Reset incomplete. Some data may already be cleared. "
                    "Check file permissions before retrying.",
                    Console::Error);
      return;
    }
    qApp->quit();
  } else if (cmd == "player.history.reset") {
    if (profile.api.player.isEmpty())
      console.write("Select your account first", Console::Warning);
    else if (clearHistory()) {
      console.write(
          "Encounter history cleared. Current opponents count as new.");
    } else
      console.write("Could not clear encounter history", Console::Error);
  } else if (command == "boost.info") {
    console.write(boostMonitor.command(args));
  } else if (cmd == "game.info") {
    console.write(gameInfo());
  } else if (cmd == "status") {
    QStringList lines{"Mode\t" + mode,
                      "Packets\t" + QString::number(packets) + " received, " +
                          QString::number(invalid) + " invalid",
                      "Animation profile\t" + rendering,
                      "Layout\t" + store.name()};
    if (live || cli.isSet("simulate-hz"))
      lines << "Match updates\t" + (live && !feed.connected()
                                        ? QString("Disconnected")
                                        : rate.description(metrics.elapsed()));
    if (target)
      lines << "Monitor\t" + target->name() +
                   (cli.isSet("monitor") ? " (pinned)" : " (automatic)");
    if (!shortcutStatus.value().detail.isEmpty())
      lines << "Shortcuts\t" + shortcutStatus.value().detail;
    for (const auto &p : manager.active)
      lines << p->title + "\t" +
                   (p->error.isEmpty() ? QString("%1 updates, %2 paints")
                                             .arg(p->updates)
                                             .arg(p->paints)
                                       : p->error);
    console.write(lines.join('\n'));
  } else if (cmd == "profile")
    console.write("Animation profile is " + rendering);
  else if (cmd.startsWith("profile ")) {
    const auto error = applyProfile(args);
    if (!error.isEmpty())
      console.write(error, Console::Warning);
    else
      console.write("Animation profile is " + rendering);
  } else if (command == "events.list") {
    console.showEvents(args);
  } else if (command == "events.watch" || cmd == "events.stop") {
    auto next = cmd == "events.stop" ? QString() : args.trimmed();
    if (cmd != "events.stop" && !Events::names().contains(next)) {
      console.write("Unknown event. Try events.list", Console::Warning);
      return;
    }
    watched = next;
    updateSubscriptions();
    QString message =
        watched.isEmpty() ? "Stopped watching events" : "Watching " + watched;
    for (const auto &group : Events::groups())
      for (const auto &event : group.events)
        if (event.name == watched && !event.condition.isEmpty())
          message += " · " + event.condition;
    console.write(message);
  } else if (cmd == "bind")
    console.write(shortcuts.list());
  else if (cmd.startsWith("bind ")) {
    auto error = applyShortcut(args);
    if (!error.isEmpty()) {
      console.write(error, Console::Warning);
      return;
    }
    console.write(shortcuts.list());
    if (!shortcutStatus.value().detail.isEmpty())
      console.write(shortcutStatus.value().detail);
  } else if (cmd.startsWith("player.")) {
    auto old = profile.api.player;
    console.write(profile.console(cmd));
    identityChanged(old);
  } else if (cmd == "settings")
    action(openSettings);
  else if (cmd == "overlay.toggle")
    action(2);
  else if (cmd == "overlay.edit")
    edit();
  else {
    auto reply = manager.execute(cmd);
    if (cmd == "plugin.list" && chatAvailable())
      reply += QString("\nChat\t%1 · Manage in Settings")
                   .arg(chatEnabled() ? "Enabled" : "Disabled");
    if (!reply.isEmpty())
      console.write(reply);
    updatePluginCommands();
  }
}
