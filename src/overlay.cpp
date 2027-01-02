#include "overlay.h"
#include "animationprofiles.h"
#include "jsonfile.h"
#include "package.h"
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTextStream>
#ifdef Q_OS_WIN
#include <QScopedValueRollback>
#endif

static QString sourcePlugin(const QCommandLineParser &cli) {
  return cli.value(cli.isSet("pack-plugin") ? "pack-plugin"
                                            : "validate-plugin");
}

static QDir pluginRoot(const QCommandLineParser &cli) {
  if (cli.isSet("validate-plugin") || cli.isSet("pack-plugin"))
    return QFileInfo(QDir(sourcePlugin(cli)).absolutePath()).absoluteDir();
  if (cli.isSet("plugins"))
    return cli.value("plugins");
  QDir bin(QCoreApplication::applicationDirPath());
  QFile marker(bin.filePath("rloverlay.source"));
  if (marker.open(QIODevice::ReadOnly))
    return QString::fromUtf8(marker.readAll()).trimmed();
#ifdef Q_OS_WIN
  return bin.filePath("plugins");
#else
  return QDir::cleanPath(bin.filePath("../share/rloverlay/plugins"));
#endif
}

static QString packageStore(const QCommandLineParser &cli, bool dev) {
  if (dev || cli.isSet("plugins"))
    return {};
  if (cli.isSet("plugin-store"))
    return cli.value("plugin-store");
  if (cli.isSet("layout-file") || cli.isSet("replay") ||
      cli.isSet("simulate-hz"))
    return {};
  return QStandardPaths::writableLocation(
             QStandardPaths::AppLocalDataLocation) +
         "/plugins";
}

Overlay::Overlay(const QCommandLineParser &options, Profile &player,
                 QScreen *screen, const QString &layoutPath, bool liveGame)
    : cli(options), profile(player),
      mode((cli.isSet("validate-plugin") || cli.isSet("pack-plugin"))
               ? "dev"
               : cli.value("mode")),
      live(liveGame), listener(mode == "listener"), dev(mode == "dev"),
      noMotion(mode == "static" || cli.isSet("no-motion")), file(layoutPath),
      configDir(QFileInfo(file).absolutePath()), target(screen),
      store(file, screen->name(), cli.value("layout")),
      panelSurface(
          !dev && !listener && !cli.isSet("preview") && !cli.isSet("updates") &&
                  (QGuiApplication::platformName().startsWith("wayland") ||
                   (live && QGuiApplication::platformName() == "windows"))
              ? std::make_unique<PanelSurface>()
              : nullptr),
      console(configDir + "/console.ini", panelSurface.get()),
      shortcuts(configDir + "/shortcuts.json"), chat(configDir + "/chat.json"),
      unfocused(listener ? HudState::Hidden : configureHudTransitions()),
      manager(pluginRoot(cli),
              configDir + (live ? "/plugins.json" : "/plugins-preview.json"),
              profile.api, animator,
              live ? cli.values("allow-commands") : QStringList{},
              packageStore(cli, dev)),
      metrics(cli.isSet("diagnostics") && !cli.value("warmup").toInt()) {
  qApp->setProperty("targetMonitor", screen->name());
#ifdef Q_OS_WIN
  qApp->setProperty("gameOffset", QPoint());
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
  // Keep validation and packaging output independent of plugin diagnostics.
  if (!cli.isSet("validate-plugin") && !cli.isSet("pack-plugin")) {
    manager.logger.debug = dev;
    manager.logger.write = [this](QtMsgType level, const QString &message) {
      const auto severity = level == QtCriticalMsg  ? Console::Error
                            : level == QtWarningMsg ? Console::Warning
                            : level == QtDebugMsg   ? Console::Event
                                                    : Console::Info;
      console.write(level == QtDebugMsg ? "Debug  " + message : message,
                    severity);
      if (dev) {
        const auto tag = level == QtCriticalMsg  ? "[ERROR] "
                         : level == QtWarningMsg ? "[WARN] "
                         : level == QtDebugMsg   ? "[DEBUG] "
                                                 : "[INFO] ";
        QTextStream terminal(stderr);
        terminal << tag << message << Qt::endl;
      }
    };
  }
  chat.warning = manager.warning;
  chat.allowed = [this] {
    const auto &api = profile.api;
    return chatAvailable() && focus.active && gameReady && feed.connected() &&
           api.mode == "match" && !api.historyReplay && api.phase != "paused" &&
           !editor && !openPanel();
  };
  // The full-screen panel catches clicks outside the console on Windows
  // and Wayland. Only route uncovered, visible card squares to the HUD.
  if (panelSurface)
    panelSurface->hudTarget = [this](QPoint point) -> QWidget * {
      if (!bingoConsoleClicks || !console.isOpen() || openPanel() != &console ||
          !focus.active || !focus.hudVisible || editor || !bingo.interactive())
        return nullptr;
      auto *card = manager.find("bingo");
      if (!card || !card->isVisible() || !enabled(*card))
        return nullptr;
      auto *cell = card->childAt(point - card->placed.topLeft());
      return cell && cell->property("square").isValid() ? cell : nullptr;
    };
  panelChanges.setSingleShot(true);
  console.installEventFilter(&panelChanges);
  QObject::connect(&panelChanges, &QTimer::timeout, [this] {
    if (editor || !bingo.playing())
      return;
    if (auto *p = manager.find("bingo")) {
      bingoInput(*p);
      // Changing a top-level window flag hides the widget.
      if (focus.hudVisible && enabled(*p))
        p->setHudState(HudState::Visible, openPanel());
    }
  });
  bingo.changed = [this] {
    if (auto *p = manager.find("bingo")) {
      bingo.render(*p, motion);
      bingoInput(*p);
      p->setHudState(enabled(*p) && focus.hudVisible ? HudState::Visible : HudState::Hidden, openPanel());
    }
    if (settings)
      settings->refreshBingo();
    if (launcher && launcher->options)
      launcher->options->refreshBingo();
  };
  manager.setDefaultOpacity(console.appearance().widgetOpacity);
  manager.changed = [this] {
    if (auto *p = manager.find("bingo"))
      bingo.render(*p, motion);
    else if (bingo.active())
      bingo.leave();
    if (mode == "demo" && !demoTracker) {
      for (const auto &plugin : manager.active)
        if (plugin->subscribed("PlayerDemolished")) {
          demoTracker = plugin.get();
          feed.restartDemoStreak();
          break;
        }
    }
    drafts.clear();
    updateSubscriptions();
    updatePluginCommands();
    arrange();
  };

  updates.changed = [this](bool notify) {
    if (notify)
      console.write(updates.status + ". See Settings > Updates.",
                    Console::Guide);
    if (settings)
      settings->updatesChanged();
    if (launcher)
      launcher->updatesChanged();
  };

  console.arguments = [this](const QStringList &words) {
    return arguments(words);
  };
  console.confirmation = [this](const QString &cmd) {
    return confirmation(cmd);
  };
  goalTimer.setSingleShot(true);
  goalTimer.setTimerType(Qt::PreciseTimer);
  QObject::connect(&goalTimer, &QTimer::timeout, &focusOwner,
                   [this] { flushGoal(); });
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
    trackRoster |= p->subscribed("RosterChanged") || p->hasVisibilityRule();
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

bool Overlay::PanelChanges::eventFilter(QObject *, QEvent *event) {
  if (event->type() == QEvent::Show || event->type() == QEvent::Hide)
    start(0);
  return false;
}

bool Overlay::inGameMenu() const {
  // A fresh connection in the menu has no MatchDestroyed event.
  const auto &api = profile.api;
  return feed.connected() && api.state.isEmpty() && api.phase == "none" &&
         !api.historyReplay && events.startEvents().isEmpty();
}

void Overlay::bingoInput(Plugin &plugin) {
  const auto &api = profile.api;
  auto *panel = openPanel();
  const bool menu = api.phase == "ended" || api.phase == "podium" || inGameMenu();
  const bool viaConsole = bingoConsoleClicks && panel == &console && console.isOpen();
  const bool clickable = bingo.interactive() && focus.active && !editor &&
                         ((!panel && menu) || viaConsole);
  plugin.setWindowFlag(Qt::WindowTransparentForInput, !clickable);
}

bool Overlay::enabled(const Plugin &plugin) const {
  if (plugin.id == "bingo" && live && !cli.isSet("preview")) {
    if (!bingo.playing())
      return false;
    if (inGameMenu())
      return visible && !editor && !plugin.hiddenByUser && plugin.error.isEmpty() &&
             plugin.visibilityOptions().enabled("postMatch");
  }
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
  for (auto &p : manager.active) {
    if (p->id == "bingo")
      bingoInput(*p);
    p->setHudState(enabled(*p) ? state : HudState::Hidden, panel);
  }
}

void Overlay::arrange(bool display) {
  const auto size = hudSize();
  for (auto &p : manager.active) {
    const auto base = p->defaultBounds(target->size(), size);
    auto place = store.get(p->id, base, size, p->resizeMode);
    p->hiddenByUser = place.hidden;
    p->place(place.rect(size, base.size()));
  }
  if (display)
    showHud();
}

void Overlay::suspendEditor() {
  if (!editor)
    return;
  editor->suspend();
  drafts[target.data()].reset(editor);
  editor = nullptr;
}

void Overlay::refitEditor() {
  const auto size = hudSize();
  for (auto &p : manager.active) {
    if (!p->error.isEmpty())
      continue;
    const auto base = p->defaultBounds(target->size(), size);
    editor->refreshWidget(p->id, p->editorImage(), base);
  }
  editor->refit(size);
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
  const auto size = hudSize();
  auto draft = drafts.extract(target.data());
  if (!draft.empty()) {
    editor = draft.mapped().release();
    editor->setTheme(*console.appearance().theme);
    refitEditor();
  } else {
    QList<Item> items;
    for (auto &p : manager.active) {
      if (!p->error.isEmpty())
        continue;
      const auto base = p->defaultBounds(target->size(), size);
      auto place = store.get(p->id, base, size, p->resizeMode);
      items.append({p->id, base, place, p->editorImage(), p->title,
                    [widget = p.get()](QRect bounds) {
                      return widget->editorImage(bounds.size());
                    },
                    p->resizeMode});
    }
    if (items.isEmpty())
      return;
    editor =
        new Editor(size, items, store.profile(), *console.appearance().theme);
    editor->installEventFilter(&panelChanges);
  }
  editor->firstFrame = [this, current = editor] {
    if (editor == current && !editor->firstFrame)
      showHud();
  };
  editor->save = [this](const QList<Item> &items, QString selected) {
    const bool changed = selected != store.profile();
    if (!store.save(items, selected))
      return false;
    if (changed) {
      configureMotion(selected);
      console.write("Layout saved. Animation profile set to " + selected + ".");
    } else {
      console.write("Layout saved.");
    }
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
  if (launcher && launcher->options && launcher->options->isVisible() &&
      (id == 1 || id == 3 || id == openSettings))
    launcher->options->openHome();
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
    if (!settings) {
      settings = std::make_unique<Settings>(*this);
      settings->installEventFilter(&panelChanges);
    }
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
  if (cli.isSet("updates")) {
    // Use the live store without starting the HUD, feed or global shortcuts.
    manager.changed = {};
    settings = std::make_unique<Settings>(*this);
    settings->open();
    updates.check();
    if (int duration = cli.value("duration").toInt())
      QTimer::singleShot(duration, qApp,
                         [this] { QCoreApplication::exit(capture()); });
    return qApp->exec();
  }
  if (cli.isSet("validate-plugin") || cli.isSet("pack-plugin")) {
    const auto directory = QDir(sourcePlugin(cli)).absolutePath();
    const auto id = QFileInfo(directory).fileName();
    int status = validatePlugin(id);
    if (status || !cli.isSet("pack-plugin"))
      return status;
    auto output = cli.isSet("output") ? cli.value("output") : id + ".rlplugin";
    auto error = PluginPackage::pack(directory, output);
    if (!error.isEmpty()) {
      qCritical().noquote() << error;
      return 2;
    }
    qInfo().noquote() << "Packed" << output;
    return 0;
  }
  if (cli.isSet("install-plugin")) {
    QFile input(cli.value("install-plugin"));
    if (!input.open(QIODevice::ReadOnly)) {
      qCritical() << input.errorString();
      return 2;
    }
    auto error = manager.install(input.read(PluginPackage::maxSize + 1));
    if (!error.isEmpty()) {
      qCritical().noquote() << error;
      return 2;
    }
    qInfo() << "Installed plugin in" << manager.storePath();
    return 0;
  }
  const int warmup = cli.value("warmup").toInt();
  const int duration = cli.value("duration").toInt();
  const int hz = cli.value("simulate-hz").toInt();
  const bool simulate = hz > 0;
  if (live) {
    const auto path = configDir + "/game.json";
    connection = GameSetup::load(path);
    if (cli.isSet("port"))
      connection.port = cli.value("port").toInt();
    if (!listener && !cli.isSet("preview") && !cli.isSet("console") &&
        !cli.isSet("settings") && !cli.isSet("edit") && !duration &&
        !cli.isSet("diagnostics")) {
      launcher = std::make_unique<Launcher>(*this);
      if (!launcher->claim()) {
        if (cli.isSet("record-events")) {
          qCritical() << "Close the running launcher before recording events.";
          return 2;
        }
        return 0;
      }
    }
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
  if (launcher)
    launcher->start();
  if (live && !listener && !manager.storePath().isEmpty() &&
      !cli.isSet("plugin-store") && !cli.isSet("preview"))
    updates.start();
  const bool diagnostics = cli.isSet("diagnostics");
  if (diagnostics && warmup)
    QTimer::singleShot(warmup, Qt::PreciseTimer, &focusOwner,
                       [this] { metrics.finishWarmup(manager); });
  if (!listener) {
    console.fit(hudSize());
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
      console.write("Select your account in Settings → Player setup.",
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

      preview->watch(previewId == "stop" ? QString() : manager.path(previewId));
    };
  }

  if (!listener) {
    watchMonitors();
    pendingAction = dev                     ? 1
                    : cli.isSet("settings") ? openSettings
                    : cli.isSet("edit")     ? 3
                    : cli.isSet("console")  ? 1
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
        settings->suspend();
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
  if (cli.isSet("record-events")) {
    trace = std::make_unique<EventTrace>();
    const auto source = simulate              ? "simulation"
                        : cli.isSet("replay") ? "file"
                                              : "live";
    if (!trace->start(cli.value("record-events"), source))
      return 2;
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
    feed.simulate(hz, cli.isSet("simulate-motion"));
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
      if (launcher && (connected || !offline))
        launcher->connectionChanged();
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
                     flushGoal();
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
  if (trace && !trace->finish())
    previewResult = 4;
  delete editor;
  delete closingEditor.data();
  return result ? result : previewResult;
}
