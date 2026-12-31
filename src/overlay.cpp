#include "overlay.h"
#include "animationprofiles.h"
#include "jsonfile.h"
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#ifdef Q_OS_WIN
#include <QScopedValueRollback>
#endif

Overlay::Overlay(const QCommandLineParser &options, Profile &player,
                 QScreen *screen, const QString &layoutPath, bool liveGame)
    : cli(options), profile(player), mode(cli.value("mode")), live(liveGame),
      listener(mode == "listener"), dev(mode == "dev"),
      noMotion(mode == "static" || cli.isSet("no-motion")), file(layoutPath),
      configDir(QFileInfo(file).absolutePath()), target(screen),
      store(file, screen->name(), cli.value("layout")),
      panelSurface(!dev && !listener && !cli.isSet("preview") &&
                           (QGuiApplication::platformName().startsWith("wayland") ||
                            (live && QGuiApplication::platformName() == "windows"))
                       ? std::make_unique<PanelSurface>()
                       : nullptr),
      console(configDir + "/console.ini", panelSurface.get()),
      shortcuts(configDir + "/shortcuts.json"), chat(configDir + "/chat.json"),
      unfocused(listener ? HudState::Hidden : configureHudTransitions()),
      manager(QDir(cli.value("plugins")),
              configDir + (live ? "/plugins.json" : "/plugins-preview.json"),
              profile.api, animator,
              live ? cli.values("allow-commands") : QStringList{}),
      metrics(cli.isSet("diagnostics") && !cli.value("warmup").toInt()) {
  qApp->setProperty("targetMonitor", screen->name());
#ifdef Q_OS_WIN
  // Preserve menu clicks before the first Stats API connection.
  if (panelSurface && !cli.isSet("no-menu-click-through"))
    PanelInput::setMenuClickThrough(*panelSurface, true);
#endif
  profile.api.display = screenInfo(screen);
  configureMotion(cli.isSet("profile") ? cli.value("profile")
                                       : store.profile());
  manager.visibilityChanged = [this] { showHud(); };
  manager.warning = [this](QString text) {
    console.write(text, Console::Warning);
  };
  chat.warning = manager.warning;
  chat.allowed = [this] {
    const auto &api = profile.api;
    return chatAvailable() && focus.active && gameReady && feed.connected() &&
           api.mode == "match" && !api.historyReplay && api.phase != "paused" &&
           !editor && !openPanel();
  };
  manager.changed = [this] {
    for (auto &plugin : manager.active)
      plugin->setHudOpacity(console.appearance().widgetOpacity);
    if (mode == "demo" && !demoTracker) {
      for (const auto &plugin : manager.active) {
        if (plugin->id == "demos") {
          demoTracker = plugin.get();
          feed.restartDemoStreak();
          break;
        }
      }
    }
    drafts.clear();
    updateSubscriptions();
    updatePluginCommands();
    arrange();
  };

  console.arguments = [this](const QStringList &words) {
    return arguments(words);
  };
  console.confirmation = [this](const QString &cmd) {
    return confirmation(cmd);
  };
  console.execute = [this](const QString &cmd) { execute(cmd); };
}

void Overlay::configureMotion(const QString &name) {
  rendering = noMotion ? "competitive" : name;
  console.setProfile(rendering, noMotion);
  animator.setProfile(rendering);
  for (auto &[screen, draft] : drafts)
    draft->setProfile(name);
  motion = profileFps(rendering) > 0;
}

void Overlay::updateSubscriptions() {
  trackPlayers = Events::playerEvents.contains(watched);
  trackRoster = watched == "RosterChanged";
  for (const auto &p : manager.active) {
    trackRoster |= p->subscribed("RosterChanged");
    for (const auto &name : Events::playerEvents)
      trackPlayers |= p->subscribed(name);
  }
}

void Overlay::updatePluginCommands() {
  console.setPluginCommands(manager.commands(), dev);
  console.setPlugins(
      int(chatEnabled()) +
      std::count_if(manager.active.begin(), manager.active.end(),
                    [](const auto &p) { return p->error.isEmpty(); }));
}

bool Overlay::enabled(const Plugin &plugin) const {
  return gameReady && visible && !editor && !plugin.hiddenByUser &&
         plugin.visibleInMatch() && plugin.error.isEmpty();
}

QWidget *Overlay::openPanel() {
  if (closingEditor && closingEditor->isVisible())
    return closingEditor;
  if (settings && settings->isVisible())
    return settings.get();
  return console.isVisible() ? &console : nullptr;
}

void Overlay::showHud() {
  if (settings)
    settings->updatePlayerNotice(true);
  auto state = focus.hudVisible ? HudState::Visible : unfocused;
  auto *panel = openPanel();
  for (auto &p : manager.active)
    p->setHudState(enabled(*p) ? state : HudState::Hidden, panel);
}

void Overlay::arrange(bool display) {
  for (auto &p : manager.active) {
    auto place = store.get(p->id, p->original, target->size(), p->resizeMode);
    p->hiddenByUser = place.hidden;
    p->place(place.rect(target->size(), p->original.size()));
  }
  if (display)
    showHud();
}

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
  auto batch =
      events.process(profile.api, event, data, trackPlayers, trackRoster);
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
  const auto oldPhase = profile.api.phase;
  const auto oldMode = profile.api.mode;
  const bool wasSavedReplay = profile.api.historyReplay;
  const bool hadSnapshot = !profile.api.state.isEmpty();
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
  const auto &api = profile.api;
  // Late roster events after teardown do not mean a new match started.
  if (panelSurface && live &&
      (event == "Connected" || event == "Disconnected" ||
       event == "MatchDestroyed" || oldPhase != api.phase ||
       oldMode != api.mode || hadSnapshot != !api.state.isEmpty()) &&
      !cli.isSet("no-menu-click-through")) {
    const bool menu = feed.connected() && api.state.isEmpty() &&
                      api.phase == "none" && !api.historyReplay;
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
  } else if (event == "IdentityChanged" || oldPhase != profile.api.phase ||
             oldMode != profile.api.mode ||
             wasSavedReplay != profile.api.historyReplay ||
             (hadSnapshot && profile.api.state.isEmpty())) {
    match = Events::match(profile.api);
  }
  if (Api::rawEvents.contains(event))
    batch.prepend({"raw." + event, data});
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
    if (wasReady != gameReady || wasVisible != p->visibleInMatch()) {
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
  metrics.dispatched(start);
}

void Overlay::suspendEditor() {
  if (!editor)
    return;
  editor->suspend();
  drafts[target.data()].reset(editor);
  editor = nullptr;
}

void Overlay::edit() {
  if (!focus.active)
    return;
  if (editor) {
    editor->finish(true);
    return;
  }
  if (!target)
    return;
#ifdef Q_OS_WIN
  // Switching from a panel to the editor keeps focus in the overlay.
  QScopedValueRollback handoff(focus.returnToGame, std::function<void(WId)>{});
#endif
  console.dismiss();
  if (settings)
    settings->hide();
  animator.setProfile(rendering);
  auto draft = drafts.extract(target.data());
  if (!draft.empty()) {
    editor = draft.mapped().release();
    editor->setTheme(*console.appearance().theme);
    for (auto &p : manager.active)
      if (p->error.isEmpty())
        editor->refreshWidget(p->id, p->editorImage());
    editor->refreshSizes();
  } else {
    QList<Item> items;
    for (auto &p : manager.active) {
      if (!p->error.isEmpty())
        continue;
      auto place = store.get(p->id, p->original, target->size(), p->resizeMode);
      items.append({p->id, p->original, place, p->editorImage(), p->title,
                    [widget = p.get()](QRect bounds) {
                      return widget->editorImage(bounds.size());
                    },
                    p->resizeMode});
    }
    if (items.isEmpty())
      return;
    editor = new Editor(target->size(), items, store.profile(),
                        *console.appearance().theme);
  }
  editor->firstFrame = [this, current = editor] {
    if (editor == current && !editor->firstFrame)
      showHud();
  };
  editor->save = [this](const QList<Item> &items, QString selected) {
    const bool changed = selected != store.profile();
    if (!store.save(items, selected))
      return false;
    if (changed)
      configureMotion(selected);
    console.write("Layout saved. Animation profile is " + rendering);
    return true;
  };
  editor->done = [this] {
    closingEditor = editor;
    editor = nullptr;
    if (reloadPending) {
      reloadPending = false;
      preview->reload();
    }
    if (target)
      arrange();
    QList<QWidget *> visibleWidgets;
    for (const auto &widget : manager.active)
      if (widget->isVisible())
        visibleWidgets.append(widget.get());
    closingEditor->waitForHud(visibleWidgets);
  };
  editor->show();
  editor->raise();
  editor->activateWindow();
  editor->setFocus();
}

void Overlay::action(int id) {
  if (!focus.active)
    return;
  if (closingEditor)
    closingEditor->dismiss();
  if (settings && settings->isVisible() && settings->captureShortcut(id))
    return;
  if (id >= 4) {
    chat.trigger(id - 4);
    return;
  }
  // A manual panel shortcut supersedes a deferred launch or resume.
  if (id != 2)
    pendingAction = 0;
  chat.cancel();
  if (id == 1 && settings && settings->playerNoticeVisible())
    id = openSettings;
  if (id == 3) {
    edit();
    return;
  }
  if (editor)
    return;
  if (id == 2) {
    visible = !visible;
    showHud();
  } else if (id == openSettings && !dev && target) {
    if (!settings)
      settings = std::make_unique<Settings>(*this);
    settings->open();
    console.dismiss();
  } else {
    console.toggle(!noMotion);
    if (settings)
      settings->hide();
  }
}

void Overlay::installShortcuts() {
  if (enableShortcuts && focus.active)
    enableShortcuts(false);
  enableShortcuts = {};
  shortcutOwner.reset();
  if (cli.isSet("no-shortcuts")) {
    shortcutStatus = ShortcutStatus{"Disabled by --no-shortcuts",
                                    "Shortcuts are disabled for this session"};
    return;
  }
  auto keys = shortcuts.bindings();
  if (!chatEnabled())
    for (auto &key : keys)
      if (key.name.startsWith("chat"))
        key.key.clear();
  if (std::all_of(keys.begin(), keys.end(),
                  [](const Binding &b) { return b.key.isEmpty(); })) {
    shortcutStatus =
        ShortcutStatus{"All shortcuts disabled", "No shortcuts assigned"};
    return;
  }
  shortcutStatus = ShortcutStatus{};
  shortcutOwner = std::make_unique<QObject>();
  enableShortcuts =
      registerKeys(*shortcutOwner, keys, [this](int id) { action(id); });
  if (!enableShortcuts)
    shortcutStatus =
        ShortcutStatus{"Shortcut registration unavailable",
                       "Shortcuts unavailable. Check your desktop settings.",
                       ShortcutStatus::Warning};
  else if (focus.active)
    enableShortcuts(true);
}

QString Overlay::stats() const {
  QString result = QString("mode=%1 elapsed_ms=%2 packets=%3 invalid=%4")
                       .arg(mode)
                       .arg(metrics.elapsed())
                       .arg(packets)
                       .arg(invalid);
  if (!shortcutStatus.value().detail.isEmpty())
    result += "\nShortcuts: " + shortcutStatus.value().detail;
  result += "\nProfile " + rendering + "   Layout " + store.name();
  if (target)
    result += "\nMonitor " + target->name() +
              (cli.isSet("monitor") ? " (pinned)" : " (automatic)");
  for (auto &p : manager.active)
    result += QString("\n%1 updates=%2 paints=%3 %4")
                  .arg(p->id)
                  .arg(p->updates)
                  .arg(p->paints)
                  .arg(p->error);
  return result;
}

bool Overlay::saveMetrics() {
  if (!cli.isSet("diagnostics"))
    return true;
  QJsonArray screens;
  for (auto *screen : qApp->screens())
    screens.append(screenInfo(screen));
  auto report = metrics.report(manager);
  report["mode"] = mode;
  report["hud_history"] = QJsonArray::fromStringList(visibilityHistory);
  report["platform"] = qApp->platformName();
  report["screens"] = screens;
  report["target"] = qApp->property("targetMonitor").toString();
  report["simulated_hz"] = cli.value("simulate-hz").toInt();
  report["motion"] = motion;
  report["profile"] = rendering;
  report["console_visible"] = console.isVisible();
  report["settings_visible"] = settings && settings->isVisible();
  report["editing"] = editor != nullptr;
  report["visible"] =
      focus.hudVisible &&
      std::any_of(manager.active.begin(), manager.active.end(),
                  [this](const auto &p) { return enabled(*p); });
  return saveJson(cli.value("diagnostics"), report);
}

int Overlay::capture() {
  if (cli.isSet("snapshot")) {
    if (settings && settings->isVisible())
      return settings->grab().save(cli.value("snapshot")) ? 0 : 3;
    if (console.isVisible())
      return console.grab().save(cli.value("snapshot")) ? 0 : 3;
    if (editor)
      return editor->grab().save(cli.value("snapshot")) ? 0 : 3;
    QRect area;
    for (auto &p : manager.active)
      if (!p->hiddenByUser)
        area |= p->placed;
    if (area.isEmpty() || area.width() > 8192 || area.height() > 8192)
      return 3;
    QImage image(area.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    for (auto &p : manager.active)
      if (focus.hudVisible && enabled(*p))
        p->render(&image, p->placed.topLeft() - area.topLeft(), {},
                  QWidget::DrawChildren);
    if (!image.save(cli.value("snapshot")))
      return 3;
  }
  return 0;
}

int Overlay::run() {
  const int warmup = cli.value("warmup").toInt();
  const int duration = cli.value("duration").toInt();
  const int hz = cli.value("simulate-hz").toInt();
  const bool simulate = hz > 0;
  bool onboarding = false;
  if (live) {
    const auto path = configDir + "/game.json";
    connection = GameSetup::load(path);
    if (cli.isSet("port"))
      connection.port = cli.value("port").toInt();
#ifdef Q_OS_LINUX
    const bool first = !connection.seen && profile.api.player.isEmpty() &&
                       QCoreApplication::arguments().size() == 1;
    if (first || cli.isSet("setup")) {
      if (!GameSetup::welcome(path, connection))
        return 0;
      onboarding = profile.api.player.isEmpty();
    }
#endif
  }
  if (dev)
    updatePluginCommands();
  else if (!listener) {
    const auto error = manager.load();
    if (!error.isEmpty()) {
      qCritical().noquote() << error;
      return 2;
    }
  }
  const bool diagnostics = cli.isSet("diagnostics");
  if (diagnostics && warmup)
    QTimer::singleShot(warmup, Qt::PreciseTimer, &focusOwner,
                       [this] { metrics.finishWarmup(manager); });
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
    else if (live && profile.api.player.isEmpty())
      console.write("Select your account in Settings → Player.",
                    Console::Guide);
  }
  if (dev) {
    preview.emplace();
    preview->reload = [this] {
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

  if (!listener) {
    watchMonitors();
    pendingAction = dev                                     ? 1
                    : (onboarding || cli.isSet("settings")) ? openSettings
                    : cli.isSet("edit")                     ? 3
                    : cli.isSet("console")                  ? 1
                                                            : 0;
    installShortcuts();
    focus.changed = [this](bool active) {
      if (!active)
        chat.cancel();
      if (enableShortcuts) {
        enableShortcuts(active);
        if (!active)
          shortcutStatus = ShortcutStatus{
              "Inactive outside the game",
              "Shortcuts resume when you return to Rocket League."};
      }
      if (!active) {
        metrics.lostFocus();
        if (console.isVisible())
          console.releaseInput();
        if (settings && settings->isVisible())
          settings->releaseInput();
        animator.setProfile(rendering);
      }
    };
    // The game can stay visible while another monitor has keyboard focus.
    focus.redraw = [this] {
      if (!focus.hudVisible && console.isVisible()) {
        // An explicit close may still be animating when focus changes.
        if (console.isOpen())
          pendingAction = resumeConsole;
        console.dismiss();
      }
      if (!focus.hudVisible && closingEditor)
        closingEditor->dismiss();
      if (!focus.hudVisible && editor) {
        pendingAction = 3; // Resume the draft before showing the saved HUD.
        suspendEditor();
        if (target)
          arrange(false);
      }
      if (!focus.hudVisible && settings && settings->isVisible()) {
        pendingAction = openSettings;
        settings->hide();
      }
      if (focus.autoOpenPanels && pendingAction) {
        int id = pendingAction;
        pendingAction = 0;
        if (id == resumeConsole)
          console.resume();
        else
          action(id);
      }
      showHud();
    };
#ifdef Q_OS_WIN
    if (panelSurface)
      panelSurface->returnToGame = [this](WId panel) {
        if (focus.active && focus.returnToGame)
          focus.returnToGame(panel);
      };
#endif
    if (dev || cli.isSet("preview"))
      focus.update(Focus::Window::Game);
    else
      Focus::watch(focusOwner, focus);
  }
  feed.receive = [this](const QByteArray &bytes) {
    const auto begin = metrics.now();
    const auto packet = Api::decode(bytes);
    metrics.decoded(begin, !packet.name.isEmpty());
    if (packet.name.isEmpty()) {
      ++invalid;
      return;
    }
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
    profile.api.transmit = [this](const QByteArray &bytes) {
      return feed.transmit(bytes);
    };
    feed.connectionChanged = [this, offline = false](bool connected) mutable {
      if (connected) {
        send("Connected", {});
        console.setConnection("Connected");
        console.write("Connected to the Stats API.");
        qInfo() << "Connected to Stats API";
      } else if (!offline) {
        console.setConnection("Reconnecting", true);
#ifdef Q_OS_WIN
        console.write("Stats API unavailable. Retrying automatically.",
                      Console::Warning);
#else
        console.write("Stats API unavailable. Retrying every two seconds.",
                      Console::Warning);
#endif
        send("Disconnected", {});
      }
      offline = !connected;
    };
    feed.live(connection.port);
  }
  int previewResult = 0;
  QObject::connect(qApp, &QApplication::aboutToQuit, &focusOwner,
                   [this, &previewResult] {
                     qInfo().noquote() << stats();
                     previewResult = capture();
                     if (!saveMetrics()) {
                       qCritical() << "Diagnostics write failed";
                       previewResult = 4;
                     }
                   });
  if (duration)
    QTimer::singleShot(duration, Qt::PreciseTimer, qApp,
                       [] { QCoreApplication::exit(0); });
  int result = qApp->exec();
  delete editor;
  delete closingEditor.data();
  return result ? result : previewResult;
}
