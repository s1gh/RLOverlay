#include "console.h"
#include "events.h"
#include "feed.h"
#include "focus.h"
#include "jsonfile.h"
#include "layout.h"
#include "metrics.h"
#include "platform.h"
#include "plugins.h"
#include "preview.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QScreen>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <cstdio>
#include <map>
#ifdef Q_OS_LINUX
#include <signal.h>
#include <sys/signalfd.h>
#include <unistd.h>
#endif

static QJsonObject screenInfo(const QScreen *screen) {
  auto g = screen->geometry();
  auto scale = screen->devicePixelRatio();
  return {{"name", screen->name()},
          {"width", g.width()},
          {"height", g.height()},
          {"x", g.x()},
          {"y", g.y()},
          {"scale", scale},
          {"physicalWidth", qRound(g.width() * scale)},
          {"physicalHeight", qRound(g.height() * scale)},
          {"hz", screen->refreshRate()}};
}

static void addOptions(QCommandLineParser &cli) {
  cli.addHelpOption();
  cli.addOption({"mode", "live, listener (no HUD), static, demo, or dev",
                 "name", "live"});
  cli.addOption(
      {"plugins", "Directory of trusted local plugins", "path", "plugins"});
  cli.addOption({"port", "Local Stats API WebPort", "port", "49124"});
  cli.addOption({"duration", "Stop after N milliseconds (0 runs indefinitely)",
                 "ms", "0"});
  cli.addOption(
      {"replay", "Play one Stats API JSON envelope per line at 60 Hz", "file"});
  cli.addOption({"preview", "Allow standalone UI without game focus"});
  cli.addOption({"console", "Show developer console on launch"});
  cli.addOption({"no-motion", "Disable widget and console animations"});
  cli.addOption(
      {"snapshot", "Save a preview of visible widgets to PNG at exit", "path"});
  cli.addOption(
      {"allow-commands",
       "Allow the named trusted plugin to send Stats API commands (repeatable)",
       "plugin"});
  cli.addOption({"player-id", "Session-only account for demo or replay", "id"});
  cli.addOption({"diagnostics", "Write JSON metrics at shutdown", "file"});
  cli.addOption(
      {"simulate-hz",
       "Simulate Stats API traffic at 1-120 Hz in live/listener modes", "hz"});
  cli.addOption(
      {"warmup", "Ignore first N milliseconds in diagnostics", "ms", "0"});
  cli.addOption({"monitor",
                 "Pin the overlay to an output (default follows the game)",
                 "name"});
  cli.addOption({"list-monitors",
                 "Print Qt display names, sizes, scales and refresh rates"});
  cli.addOption({"edit", "Start in customize mode"});
  cli.addOption({"layout", "Named widget layout", "name", "default"});
  cli.addOption({"layout-file", "Override layouts.json location", "file"});
  cli.addOption({"profile",
                 "Override rendering profile (competitive, balanced, quality)",
                 "profile"});
  cli.addOption(
      {"no-shortcuts", "Disable automatic global shortcut registration"});
}

int main(int argc, char **argv) {
#ifdef Q_OS_LINUX
  sigset_t signalsToHandle;
  sigemptyset(&signalsToHandle);
  sigaddset(&signalsToHandle, SIGUSR1);
  sigaddset(&signalsToHandle, SIGUSR2);
  sigaddset(&signalsToHandle, SIGRTMIN);
  sigaddset(&signalsToHandle, SIGTERM);
  sigaddset(&signalsToHandle, SIGINT);
  sigprocmask(SIG_BLOCK, &signalsToHandle, nullptr);
#endif
  qputenv("QT_FORCE_STDERR_LOGGING", "1");
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  QCommandLineParser cli;
  addOptions(cli);
  cli.process(app);
  const QStringList profiles{"competitive", "balanced", "quality"};
  if (cli.isSet("profile") && !profiles.contains(cli.value("profile")))
    cli.showHelp(2);
  QPointer<QScreen> target = app.primaryScreen();
  if (cli.isSet("monitor"))
    target = nullptr;
  for (auto *screen : app.screens()) {
    if (cli.isSet("list-monitors")) {
      auto g = screen->geometry();
      QTextStream(stdout) << screen->name() << "  " << g.width() << "x"
                          << g.height() << " scale "
                          << screen->devicePixelRatio() << "  "
                          << screen->refreshRate() << " Hz"
                          << (screen == app.primaryScreen() ? " (primary)" : "")
                          << Qt::endl;
    }
    if (cli.isSet("monitor") && screen->name() == cli.value("monitor"))
      target = screen;
  }
  if (cli.isSet("list-monitors"))
    return 0;
  if (!target) {
    qCritical() << "Unknown monitor. Use --list-monitors.";
    return 2;
  }
  app.setProperty("targetMonitor", target->name());
  auto mode = cli.value("mode");
  const bool listener = mode == "listener";
  const bool dev = mode == "dev";
  std::optional<QTemporaryDir> sandbox;
  if (dev) {
    if (cli.isSet("layout-file") || cli.isSet("replay") ||
        cli.isSet("simulate-hz") || cli.isSet("allow-commands"))
      cli.showHelp(2);
    sandbox.emplace();
    if (!sandbox->isValid()) {
      qCritical() << "Cannot create temporary developer settings";
      return 2;
    }
  }
  bool motion = false;
  int port = cli.value("port").toInt();
  bool valid;
  int duration = cli.value("duration").toInt(&valid);
  if (!QStringList{"live", "listener", "static", "demo", "dev"}.contains(
          mode) ||
      !valid || duration < 0 || port < 1 || port > 65535)
    cli.showHelp(2);

  bool simulate = cli.isSet("simulate-hz");
  int hz = cli.value("simulate-hz").toInt();
  bool ok;
  int warmup = cli.value("warmup").toInt(&ok);
  if (!ok || warmup < 0 || (duration && warmup >= duration) ||
      (simulate && (hz < 1 || hz > 120 || cli.isSet("replay") ||
                    (mode != "live" && !listener))))
    cli.showHelp(2);
  bool live = mode == "live" && !cli.isSet("replay") && !simulate;
  QString path = ":memory:";
  if (live) {
    auto dir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!QDir().mkpath(dir))
      return 2;
    path = dir + "/profile.sqlite";
  }
  Profile profile(path);
  if (cli.isSet("player-id")) {
    if (live || listener || !Profile::valid(cli.value("player-id")))
      cli.showHelp(2);
    profile.api.player = cli.value("player-id");
  }
  if (dev && profile.api.player.isEmpty())
    profile.api.player = "Steam|123|0";
  const auto file = dev ? sandbox->filePath("layouts.json")
                    : cli.isSet("layout-file")
                        ? cli.value("layout-file")
                        : QStandardPaths::writableLocation(
                              QStandardPaths::AppConfigLocation) +
                              "/layouts.json";
  LayoutStore store(file, target->name(), cli.value("layout"));
  const auto configDir = QFileInfo(file).absolutePath();
  Console console(configDir + "/console.ini");
  const bool noMotion = mode == "static" || cli.isSet("no-motion");
  Motion animator;
  QString rendering;
  std::map<QScreen *, std::unique_ptr<Editor>> drafts;
  auto configureMotion = [&](QString name) {
    rendering = noMotion ? "competitive" : name;
    console.setProfile(rendering, noMotion);
    animator.setProfile(rendering);
    for (auto &[screen, draft] : drafts)
      draft->setProfile(name);
    motion = rendering != "competitive";
  };
  configureMotion(cli.isSet("profile") ? cli.value("profile")
                                       : store.profile());
  const auto unfocused =
      listener ? HudState::Hidden : configureHudTransitions();
  auto updateDisplay = [&] { profile.api.display = screenInfo(target); };
  updateDisplay();
  Plugins manager(QDir(cli.value("plugins")),
                  configDir +
                      (live ? "/plugins.json" : "/plugins-preview.json"),
                  profile.api, animator,
                  live ? cli.values("allow-commands") : QStringList{});
  auto &plugins = manager.active;
  Events events;
  QString watched;
  bool trackPlayers = false;
  auto updateSubscriptions = [&] {
    trackPlayers = Events::playerEvents.contains(watched);
    for (const auto &p : plugins)
      for (const auto &name : Events::playerEvents)
        trackPlayers |= p->subscribed(name);
  };
  Editor *editor = nullptr;
  auto suspendEditor = [&] {
    if (!editor)
      return;
    editor->suspend();
    drafts[target.data()].reset(editor);
    editor = nullptr;
  };
  bool visible = true;
  Focus::Gate focus;
  int focusLosses = 0;
  int startupAction = dev                    ? 1
                      : cli.isSet("edit")    ? 3
                      : cli.isSet("console") ? 1
                                             : 0;
  qint64 packets = 0, invalid = 0;
  auto enabled = [&](const auto &p) {
    return visible && !editor && !p->hiddenByUser && p->visibleInMatch() &&
           p->error.isEmpty();
  };
  auto showHud = [&] {
    auto state = focus.hudVisible ? HudState::Visible : unfocused;
    for (auto &p : plugins)
      p->setHudState(enabled(p) ? state : HudState::Hidden);
  };
  auto arrange = [&](bool display = true) {
    for (auto &p : plugins) {
      auto place = store.get(p->id, p->original, target->size());
      p->hiddenByUser = place.hidden;
      p->place(place.rect(target->size(), p->original.size()));
    }
    if (display)
      showHud();
  };
  auto pluginCount = [&] {
    console.setPluginCommands(manager.commands(), dev);
    console.setPlugins(
        std::count_if(plugins.begin(), plugins.end(),
                      [](const auto &p) { return p->error.isEmpty(); }));
  };
  manager.warning = [&](QString text) {
    console.write(text, Console::Warning);
  };
  Feed feed;
  QPointer<Plugin> demoTracker;
  manager.changed = [&] {
    if (mode == "demo" && !demoTracker) {
      for (const auto &plugin : plugins) {
        if (plugin->id == "demos") {
          demoTracker = plugin.get();
          feed.restartDemoStreak();
          break;
        }
      }
    }
    drafts.clear();
    updateSubscriptions();
    pluginCount();
    arrange();
  };
  if (dev)
    pluginCount();
  else if (!listener) {
    const auto error = manager.load();
    if (!error.isEmpty()) {
      qCritical().noquote() << error;
      return 2;
    }
  }
  const bool diagnostics = cli.isSet("diagnostics");
  QElapsedTimer elapsed;
  elapsed.start();
  Timing decode, dispatch, gaps;
  QHash<QString, Timing> pluginTimes;
  QHash<QString, qint64> initialPaints, initialUpdates;
  qint64 lastTick = 0, ticks = 0, errors = 0, disconnects = 0, firstTick = 0;
  bool measuring = diagnostics && !warmup;
  qint64 startMs = 0;
  if (diagnostics && warmup)
    QTimer::singleShot(warmup, Qt::PreciseTimer, &app, [&] {
      startMs = elapsed.elapsed();
      measuring = true;
      for (auto &p : plugins) {
        initialPaints[p->id] = p->paints;
        initialUpdates[p->id] = p->updates;
      }
    });
  auto observe = [&](const QString &event, const QJsonObject &data) {
    profile.observe(event, data);
    return events.process(profile.api, event, data, trackPlayers);
  };
  auto send = [&](QString event, QJsonObject data) {
    auto start = measuring ? elapsed.nsecsElapsed() : 0;
    if (measuring && event == "UpdateState") {
      if (lastTick)
        gaps.add(start - lastTick);
      else
        firstTick = start;
      lastTick = start;
      ++ticks;
    }
    if (measuring && event == "Disconnected")
      ++disconnects;
    if (listener)
      return;
    if (event != "UpdateState" && event != "ClockUpdatedSeconds" &&
        event != "BallHit" && event != "BoostPickup" && event != "Disconnected")
      console.write(event, Console::Event);
    const auto oldPhase = profile.api.phase;
    const bool wasSavedReplay = profile.api.historyReplay;
    const bool hadSnapshot = !profile.api.state.isEmpty();
    auto batch = observe(event, data);
    if (!watched.isEmpty() && console.isVisible()) {
      for (const auto &item : batch)
        if (item.name == watched)
          console.write(item.name + " " +
                            QString::fromUtf8(QJsonDocument(item.data).toJson(
                                QJsonDocument::Compact)),
                        Console::Event);
    }
    // Reuse the snapshot already built for high-frequency updates.
    QJsonObject match;
    if (event == "UpdateState") {
      for (const auto &item : batch)
        if (item.name == "StateUpdated") {
          match = item.data;
          break;
        }
    } else if (oldPhase != profile.api.phase ||
               wasSavedReplay != profile.api.historyReplay ||
               (hadSnapshot && profile.api.state.isEmpty())) {
      match = Events::match(profile.api);
    }
    if (Api::rawEvents.contains(event))
      batch.prepend({"raw." + event, data});
    for (auto &p : plugins) {
      auto before = measuring ? elapsed.nsecsElapsed() : 0;
      bool healthy = p->error.isEmpty();
      bool changed = false;
      for (const auto &item : batch)
        changed |= p->deliver(item.name, item.data, motion);
      if (!match.isEmpty() && p->updateVisibility(match))
        p->setHudState(enabled(p) && focus.hudVisible ? HudState::Visible
                                                      : HudState::Hidden);
      if (changed && editor)
        editor->refreshWidget(p->id, p->grab());
      if (healthy && !p->error.isEmpty()) {
        console.write(p->id + ": " + p->error, Console::Error);
        pluginCount();
      }
      if (measuring)
        pluginTimes[p->id].add(elapsed.nsecsElapsed() - before);
    }
    if (measuring)
      dispatch.add(elapsed.nsecsElapsed() - start);
  };
  auto stats = [&] {
    QString result = QString("mode=%1 elapsed_ms=%2 packets=%3 invalid=%4")
                         .arg(mode)
                         .arg(elapsed.elapsed())
                         .arg(packets)
                         .arg(invalid);
    if (app.property("shortcutStatus").isValid())
      result += "\nShortcuts: " + app.property("shortcutStatus").toString();
    result += "\nProfile " + rendering + "   Layout " + cli.value("layout");
    if (target)
      result += "\nMonitor " + target->name() +
                (cli.isSet("monitor") ? " (pinned)" : " (automatic)");
    for (auto &p : plugins)
      result += QString("\n%1 updates=%2 paints=%3 %4")
                    .arg(p->id)
                    .arg(p->updates)
                    .arg(p->paints)
                    .arg(p->error);
    return result;
  };

  if (!listener) {
    console.fit(target->size());
    console.setConnection(dev                   ? "Developer"
                          : live                ? "Connecting"
                          : cli.isSet("replay") ? "Replay"
                          : simulate            ? "Simulation"
                          : mode == "static"    ? "Static"
                                                : "Demo",
                          live);
    if (dev)
      console.write("Type `plugin.preview` and press `Tab` to choose a widget.",
                    Console::Guide);
    else
      console.write(
          "Type `help` to see commands or press `Tab` to complete one.",
          Console::Guide);
    if (live)
      console.write(profile.console("player.status"));
  }
  std::optional<Preview> preview;
  QString previewId;
  bool reloadPending = false;
  if (dev) {
    preview.emplace();
    preview->reload = [&] {
      if (editor) {
        reloadPending = true;
        return;
      }
      const auto error = manager.preview(previewId);
      if (!error.isEmpty())
        console.write(error, Console::Error);
      else
        console.write(previewId == "stop" ? "Preview stopped"
                                          : "Previewing " + previewId);
      const QDir root(cli.value("plugins"));
      preview->watch(previewId == "stop" ? QString()
                                         : root.absoluteFilePath(previewId));
    };
  }
  auto edit = [&] {
    if (!focus.active)
      return;
    if (editor) {
      editor->finish(true);
      return;
    }
    if (!target)
      return;
    console.dismiss();
    animator.setProfile(rendering);
    auto draft = drafts.extract(target.data());
    if (!draft.empty()) {
      editor = draft.mapped().release();
      for (auto &p : plugins)
        if (p->error.isEmpty())
          editor->refreshWidget(p->id, p->grab());
      editor->refreshSizes();
    } else {
      QList<Item> items;
      for (auto &p : plugins) {
        if (!p->error.isEmpty())
          continue;
        auto place = store.get(p->id, p->original, target->size());
        items.append({p->id, p->original, place, p->grab(), p->title,
                      [widget = p.get()](QRect bounds) {
                        widget->place(bounds);
                        return widget->grab();
                      }});
      }
      if (items.isEmpty())
        return;
      editor = new Editor(target->size(), items, store.profile());
    }
    showHud();
    editor->save = [&](const QList<Item> &draft, QString selected) {
      const bool changed = selected != store.profile();
      if (!store.save(draft, selected))
        return false;
      if (changed)
        configureMotion(selected);
      console.write("Layout saved. Animation profile is " + rendering);
      return true;
    };
    editor->done = [&] {
      editor->deleteLater();
      editor = nullptr;
      if (reloadPending) {
        reloadPending = false;
        preview->reload();
      }
      if (target)
        arrange();
    };
    editor->show();
    editor->raise();
    editor->activateWindow();
    editor->setFocus();
  };
  auto action = [&](int id) {
    if (!focus.active)
      return;
    if (id == 3) {
      edit();
      return;
    }
    if (editor)
      return;
    if (id == 2) {
      visible = !visible;
      showHud();
    } else
      console.toggle(!noMotion);
  };
  ShortcutSettings shortcuts(configDir + "/shortcuts.json");
  ShortcutSwitch enableShortcuts;
  std::unique_ptr<QObject> shortcutOwner;
  auto installShortcuts = [&] {
    if (enableShortcuts && focus.active)
      enableShortcuts(false);
    enableShortcuts = {};
    shortcutOwner.reset();
    if (cli.isSet("no-shortcuts")) {
      app.setProperty("shortcutStatus", "Disabled by --no-shortcuts");
      return;
    }
    const auto &keys = shortcuts.bindings();
    if (std::all_of(keys.begin(), keys.end(),
                    [](const Binding &b) { return b.key.isEmpty(); })) {
      app.setProperty("shortcutStatus", "All shortcuts disabled");
      return;
    }
    app.setProperty("shortcutStatus", QVariant());
    shortcutOwner = std::make_unique<QObject>();
    enableShortcuts = registerKeys(*shortcutOwner, keys, action);
    if (enableShortcuts && focus.active)
      enableShortcuts(true);
  };
  console.arguments = [&](const QStringList &words) {
    QMap<QString, QString> values;
    const auto &cmd = words.first();
    if (dev && cmd == "events.emit" && words.size() == 1) {
      for (const auto &event : Api::rawEvents)
        values[event] = "Simulate Stats API packet";
    } else if (cmd == "profile" && words.size() == 1) {
      for (const auto &name : profiles)
        values[name] = name == rendering ? "Active" : "Animation profile";
    } else if (cmd == "events.watch" && words.size() == 1) {
      for (const auto &name : Events::names())
        values[name] = name == watched ? "Watching" : "Inspect event data";
    } else if (cmd == "player.select" && words.size() == 1) {
      return profile.playerChoices();
    } else if (cmd == "bind") {
      if (words.size() == 1)
        values["reset"] = "Restore default shortcuts";
      for (const auto &binding : shortcuts.bindings()) {
        if (words.size() == 1)
          values[binding.name] =
              binding.description + " (" + binding.text() + ")";
        else if (words.size() == 2 && words[1] == binding.name) {
          values["off"] = "Disable shortcut";
          values["|"] = "Vertical bar (Pipe)";
          values["Grave"] = "Backtick";
          values[""] = "F1–F24 or a combination such as Ctrl+Shift+K";
          if (!binding.key.isEmpty())
            values[binding.text() == "Bar" ? "|" : binding.text()] =
                "Current shortcut";
        }
      }
    } else {
      return manager.arguments(words);
    }
    return values;
  };
  console.confirmation = [&](const QString &cmd) -> QString {
    const auto account = profile.api.player;
    const auto source = live ? QString("live") : QString("test");
    if (cmd == "factory.reset")
      return live ? "Erase local player selection, all encounter history, live "
                    "and test plugin data and settings, layouts, console "
                    "preferences "
                    "and shortcuts. RLOverlay will exit."
                  : "Erase all test plugin data and settings, then exit. Live "
                    "data and shared preferences will be kept.";
    if (cmd.startsWith("plugin.data.reset ") && cmd.count(' ') == 1)
      return "Erase " + source + " storage for " + cmd.section(' ', 1) +
             " across all accounts. Keep settings and layouts.";
    if (cmd.startsWith("plugin.reset "))
      return "Restore default settings for " + cmd.section(' ', 1) +
             ". Keep saved data.";
    if (cmd == "bind reset")
      return "Restore all default shortcuts.";
    if (account.isEmpty())
      return {};
    const auto scope = " (" + source + " account " + account + ").";
    if (cmd == "player.history.reset")
      return "Erase encounter history and keep notes" + scope;
    const auto key = cmd.section(' ', 0, 0);
    if (key.endsWith(".reset")) {
      const auto action = manager.arguments({key}).value(cmd.section(' ', 1));
      if (!action.isEmpty())
        return action + scope;
      return manager.commands().value(key, "Run " + cmd) + scope;
    }
    if (cmd.startsWith("rivals.note ") && cmd.endsWith(" -") &&
        cmd.count(' ') == 2)
      return "Clear the note for opponent " + cmd.section(' ', 1, 1) + scope;
    return {};
  };
  console.execute = [&](QString cmd) {
    if (dev && cmd.section(' ', 0, 0) == "plugin.preview") {
      const auto id = cmd.section(' ', 1);
      if (id.isEmpty() || id.contains(' ')) {
        console.write("Use plugin.preview <id> or plugin.preview stop",
                      Console::Warning);
        return;
      }
      if (id != "stop") {
        QDir root(cli.value("plugins"));
        if (!root.entryList(QDir::Dirs | QDir::NoDotAndDotDot).contains(id)) {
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
    } else if (dev && cmd.section(' ', 0, 0) == "events.emit") {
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
      app.quit();
    else if (cmd == "factory.reset") {
      // Keep simulated runs isolated from the shared display and live files.
      const bool shared =
          !live || (store.resetAll() && shortcuts.change("reset").isEmpty() &&
                    console.resetPreferences() &&
                    saveJson(configDir + "/plugins-preview.json", {}));
      if (!shared || !profile.resetAll() || !manager.resetAll()) {
        console.write("Reset incomplete. Some data may already be cleared. "
                      "Check file permissions before retrying.",
                      Console::Error);
        return;
      }
      app.quit();
    } else if (cmd == "player.history.reset") {
      if (profile.api.player.isEmpty())
        console.write("Select your account first", Console::Warning);
      else if (profile.resetHistory()) {
        send("HistoryReset", {});
        console.write(
            "Encounter history cleared. Current opponents count as new.");
      } else
        console.write("Could not clear encounter history", Console::Error);
    } else if (cmd == "status") {
      QStringList lines{"Mode\t" + mode,
                        "Packets\t" + QString::number(packets) + " received, " +
                            QString::number(invalid) + " invalid",
                        "Animation profile\t" + rendering,
                        "Layout\t" + cli.value("layout")};
      if (target)
        lines << "Monitor\t" + target->name() +
                     (cli.isSet("monitor") ? " (pinned)" : " (automatic)");
      if (app.property("shortcutStatus").isValid())
        lines << "Shortcuts\t" + app.property("shortcutStatus").toString();
      for (const auto &p : plugins)
        lines << p->title + "\t" +
                     (p->error.isEmpty() ? QString("%1 updates, %2 paints")
                                               .arg(p->updates)
                                               .arg(p->paints)
                                         : p->error);
      console.write(lines.join('\n'));
    } else if (cmd == "profile")
      console.write("Animation profile is " + rendering);
    else if (cmd.startsWith("profile ")) {
      auto name = cmd.mid(8);
      if (!profiles.contains(name))
        console.write(
            "Use profile competitive, profile balanced or profile quality",
            Console::Warning);
      else if (noMotion)
        console.write("Widget animations disabled at launch", Console::Warning);
      else if (!store.save({}, name)) {
        console.setProfile(rendering);
        console.write("Could not save profile", Console::Error);
      } else {
        configureMotion(name);
        console.write("Animation profile is " + rendering);
      }
    } else if (cmd == "events.list")
      console.write(Events::names().join(", "));
    else if (cmd == "events.watch" || cmd.startsWith("events.watch ") ||
             cmd == "events.stop") {
      auto next = cmd == "events.stop" ? QString() : cmd.mid(13).trimmed();
      if (cmd != "events.stop" && !Events::names().contains(next)) {
        console.write("Unknown event. Try events.list", Console::Warning);
        return;
      }
      watched = next;
      updateSubscriptions();
      console.write(watched.isEmpty() ? "Stopped watching events"
                                      : "Watching " + watched);
    } else if (cmd == "bind")
      console.write(shortcuts.list());
    else if (cmd.startsWith("bind ")) {
      auto error = shortcuts.change(cmd.mid(5));
      if (!error.isEmpty()) {
        console.write(error, Console::Warning);
        return;
      }
      installShortcuts();
      console.write(shortcuts.list());
      if (app.property("shortcutStatus").isValid())
        console.write(app.property("shortcutStatus").toString());
    } else if (cmd.startsWith("player.")) {
      auto old = profile.api.player;
      console.write(profile.console(cmd));
      if (old != profile.api.player) {
        send("IdentityChanged", {{"PrimaryId", profile.api.player}});
        if (mode == "demo" && demoTracker)
          feed.restartDemoStreak();
      }
    } else if (cmd == "overlay.toggle")
      action(2);
    else if (cmd == "overlay.edit")
      edit();
    else {
      auto reply = manager.execute(cmd);
      if (!reply.isEmpty())
        console.write(reply);
      pluginCount();
    }
  };
  QObject focusOwner;
  if (!listener) {
    auto refresh = [&] {
      if (!target)
        return;
      if (editor)
        editor->finish(false);
      updateDisplay();
      arrange();
      console.fit(target->size());
    };
    auto watch = [&, refresh](QScreen *s) {
      auto resize = [&, refresh, s] {
        drafts.erase(s);
        if (target == s)
          refresh();
      };
      QObject::connect(s, &QScreen::geometryChanged, &focusOwner, resize);
      QObject::connect(s, &QScreen::logicalDotsPerInchChanged, &focusOwner,
                       resize);
      QObject::connect(s, &QScreen::refreshRateChanged, &focusOwner, [&, s] {
        if (target == s)
          updateDisplay();
      });
    };
    auto selectScreen = [&](QScreen *screen) {
      if (!screen || screen == target)
        return;
      const bool editing = editor != nullptr;
      suspendEditor();
      target = screen;
      app.setProperty("targetMonitor", screen->name());
      store = LayoutStore(file, screen->name(), cli.value("layout"));
      updateDisplay();
      arrange(!editing);
      console.fit(screen->size());
      if (editing)
        edit();
      qInfo() << "Overlay monitor" << screen->name() << screen->size();
    };
    if (!cli.isSet("monitor"))
      focus.selectScreen = selectScreen;
    for (auto *screen : app.screens())
      watch(screen);
    QObject::connect(&app, &QGuiApplication::screenAdded, &focusOwner,
                     [&, watch, selectScreen](QScreen *screen) {
                       watch(screen);
                       if (cli.isSet("monitor") &&
                           screen->name() == cli.value("monitor"))
                         selectScreen(screen);
                     });
    QObject::connect(&app, &QGuiApplication::screenRemoved, &focusOwner,
                     [&, selectScreen](QScreen *removed) {
                       if (removed == target) {
                         auto others = app.screens();
                         others.removeAll(removed);
                         if (others.isEmpty())
                           app.quit();
                         else
                           selectScreen(others.first());
                       }
                       drafts.erase(removed);
                     });
    installShortcuts();
    focus.redraw = showHud;
    focus.changed = [&](bool active) {
      if (enableShortcuts)
        enableShortcuts(active);
      if (!active) {
        if (measuring)
          ++focusLosses;
        console.dismiss();
        if (editor) {
          suspendEditor();
          if (target)
            arrange(false);
        }
        animator.setProfile(rendering);
      }
      if (active && startupAction) {
        int id = startupAction;
        startupAction = 0;
        action(id);
      }
    };
    if (dev || cli.isSet("preview"))
      focus.update(Focus::Window::Game);
    else
      Focus::watch(focusOwner, focus);
  }
#ifdef Q_OS_LINUX
  int fd = signalfd(-1, &signalsToHandle, SFD_NONBLOCK | SFD_CLOEXEC);
  if (fd >= 0) {
    auto *watch = new QSocketNotifier(fd, QSocketNotifier::Read, &app);
    QObject::connect(watch, &QSocketNotifier::activated, [&] {
      signalfd_siginfo info;
      while (read(fd, &info, sizeof info) == sizeof info)
        if (info.ssi_signo == SIGINT || info.ssi_signo == SIGTERM) {
          QCoreApplication::exit(0);
          return;
        } else if (!listener)
          action(info.ssi_signo == SIGUSR1   ? 1
                 : info.ssi_signo == SIGUSR2 ? 2
                                             : 3);
    });
  }
#endif
  feed.receive = [&](const QByteArray &bytes) {
    auto begin = measuring ? elapsed.nsecsElapsed() : 0;
    const auto packet = Api::decode(bytes);
    if (packet.name.isEmpty()) {
      ++invalid;
      if (measuring)
        ++errors;
      return;
    }
    if (measuring)
      decode.add(elapsed.nsecsElapsed() - begin);
    ++packets;
    send(packet.name, packet.data);
  };
  if (simulate) {
    feed.simulate(hz);
  } else if (cli.isSet("replay")) {
    if (mode != "live" || !feed.replay(cli.value("replay"), !duration))
      return 2;
    mode = "replay";
  } else if (mode == "static" || mode == "demo") {
    feed.demo(mode == "static");
  } else if (!dev) {
    profile.api.transmit = [&](const QByteArray &bytes) {
      return feed.transmit(bytes);
    };
    feed.connectionChanged = [&, offline = false](bool connected) mutable {
      if (connected) {
        send("Connected", {});
        console.setConnection("Connected");
        console.write("Connected to Stats API");
        qInfo() << "Connected to Stats API";
      } else {
        if (!offline) {
          console.setConnection("Reconnecting", true);
          console.write("Stats API unavailable. Retrying every two seconds.",
                        Console::Warning);
        }
        if (!offline)
          send("Disconnected", {});
      }
      offline = !connected;
    };
    feed.live(port);
  }
  auto saveMetrics = [&] {
    if (!diagnostics)
      return true;
    const auto ms = elapsed.elapsed() - startMs;
    QJsonArray screens;
    for (auto *screen : app.screens())
      screens.append(screenInfo(screen));
    QJsonObject details;
    for (auto &p : plugins)
      details[p->id] =
          QJsonObject{{"updates", p->updates - initialUpdates[p->id]},
                      {"paints", p->paints - initialPaints[p->id]},
                      {"error", p->error},
                      {"x", p->placed.x()},
                      {"y", p->placed.y()},
                      {"width", p->placed.width()},
                      {"height", p->placed.height()},
                      {"hidden", p->hiddenByUser},
                      {"visibleInMatch", p->visibleInMatch()},
                      {"delivery", pluginTimes[p->id].report()}};
    QJsonObject report{
        {"mode", mode},
        {"platform", app.platformName()},
        {"screens", screens},
        {"target", app.property("targetMonitor").toString()},
        {"simulated_hz", hz},
        {"motion", motion},
        {"profile", rendering},
        {"focus_losses", focusLosses},
        {"console_visible", console.isVisible()},
        {"editing", editor != nullptr},
        {"visible", focus.hudVisible &&
                        std::any_of(plugins.begin(), plugins.end(), enabled)},
        {"measured_ms", measuring ? ms : 0},
        {"ticks", ticks},
        {"invalid", errors},
        {"disconnects", disconnects},
        {"tick_span_ms", (lastTick - firstTick) / 1e6},
        {"decode", decode.report()},
        {"dispatch", dispatch.report()},
        {"tick_gaps", gaps.report()},
        {"plugins", details}};
    return saveJson(cli.value("diagnostics"), report);
  };
  int previewResult = 0;
  auto capture = [&]() -> int {
    if (cli.isSet("snapshot")) {
      if (console.isVisible())
        return console.grab().save(cli.value("snapshot")) ? 0 : 3;
      if (editor)
        return editor->grab().save(cli.value("snapshot")) ? 0 : 3;
      QRect area;
      for (auto &p : plugins)
        if (!p->hiddenByUser)
          area |= p->placed;
      if (area.isEmpty() || area.width() > 8192 || area.height() > 8192)
        return 3;
      QImage image(area.size(), QImage::Format_ARGB32_Premultiplied);
      image.fill(Qt::transparent);
      for (auto &p : plugins)
        if (focus.hudVisible && enabled(p))
          p->render(&image, p->placed.topLeft() - area.topLeft(), {},
                    QWidget::DrawChildren);
      if (!image.save(cli.value("snapshot")))
        return 3;
    }
    return 0;
  };
  QObject::connect(&app, &QApplication::aboutToQuit, [&] {
    qInfo().noquote() << stats();
    previewResult = capture();
    if (!saveMetrics()) {
      qCritical() << "Diagnostics write failed";
      previewResult = 4;
    }
  });
  if (duration)
    QTimer::singleShot(duration, Qt::PreciseTimer, &app,
                       [] { QCoreApplication::exit(0); });
  int result = app.exec();
  delete editor;
  return result ? result : previewResult;
}
