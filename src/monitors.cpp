#include "overlay.h"
#include <QApplication>
#include <QTextStream>

QJsonObject Overlay::screenInfo(const QScreen *screen) {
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

void Overlay::listMonitors() {
  for (auto *screen : qApp->screens()) {
    auto g = screen->geometry();
    QTextStream(stdout) << screen->name() << "  " << g.width() << "x"
                        << g.height() << " scale " << screen->devicePixelRatio()
                        << "  " << screen->refreshRate() << " Hz"
                        << (screen == qApp->primaryScreen() ? " (primary)" : "")
                        << Qt::endl;
  }
}

QScreen *Overlay::initialScreen(const QCommandLineParser &options) {
  if (!options.isSet("monitor"))
    return qApp->primaryScreen();
  for (auto *screen : qApp->screens())
    if (screen->name() == options.value("monitor"))
      return screen;
  return nullptr;
}

void Overlay::watchScreen(QScreen *screen) {
  auto resize = [this, screen] {
    drafts.erase(screen);
    if (target != screen)
      return;
    if (editor)
      editor->finish(false);
    profile.api.display = screenInfo(screen);
    arrange();
    console.fit(hudSize());
    if (settings && settings->isVisible())
      settings->open();
  };
  QObject::connect(screen, &QScreen::geometryChanged, &focusOwner, resize);
  QObject::connect(screen, &QScreen::logicalDotsPerInchChanged, &focusOwner,
                   resize);
  QObject::connect(screen, &QScreen::refreshRateChanged, &focusOwner,
                   [this, screen] {
                     if (target == screen)
                       profile.api.display = screenInfo(screen);
                   });
}

void Overlay::selectScreen(QScreen *screen, QRect client) {
  const bool changedMonitor = screen != target;
  if (!screen || (!changedMonitor && client == gameClient))
    return;
#ifdef Q_OS_WIN
  const auto offset = client.topLeft() - gameClient.topLeft();
  const bool moved = !changedMonitor && gameClient.size() == client.size();
  gameClient = client;
  qApp->setProperty("gameOffset", client.topLeft());
  if (moved) {
    // Dragging the title bar must not reflow widgets or interrupt panel input.
    const QPoint origin = screen->geometry().topLeft() + client.topLeft();
    for (auto &p : manager.active)
      p->move(origin + p->placed.topLeft());
    if (panelSurface)
      panelSurface->move(origin);
    else {
      console.move(console.pos() + offset);
      if (settings)
        settings->move(settings->pos() + offset);
    }
    if (editor)
      editor->move(origin);
    if (settings)
      settings->updatePlayerNotice(true);
    return;
  }
#endif
  const bool editing = editor != nullptr;
  if (changedMonitor) {
    suspendEditor();
    target = screen;
    qApp->setProperty("targetMonitor", screen->name());
    store = LayoutStore(file, screen->name(), store.name());
    profile.api.display = screenInfo(screen);
    qInfo() << "Overlay monitor" << screen->name() << screen->size();
  }
  arrange(!editing);
  console.fit(hudSize());
  if (settings && settings->isVisible()) {
    if (changedMonitor)
      settings->open();
    else
      settings->fit();
  }
  if (editing) {
    if (changedMonitor)
      edit();
    else
      refitEditor();
  }
}

void Overlay::watchMonitors() {
  if (!cli.isSet("monitor"))
    focus.selectScreen = [this](QScreen *screen, QRect client) {
      selectScreen(screen, client);
    };
#ifdef Q_OS_WIN
  else
    focus.selectScreen = [this](QScreen *screen, QRect client) {
      selectScreen(target, screen == target ? client : QRect{});
    };
#endif
  for (auto *screen : qApp->screens())
    watchScreen(screen);
  QObject::connect(qApp, &QGuiApplication::screenAdded, &focusOwner,
                   [this](QScreen *screen) {
                     watchScreen(screen);
                     if (cli.isSet("monitor") &&
                         screen->name() == cli.value("monitor"))
                       selectScreen(screen);
                   });
  QObject::connect(qApp, &QGuiApplication::screenRemoved, &focusOwner,
                   [this](QScreen *removed) {
                     if (removed == target) {
                       auto others = qApp->screens();
                       others.removeAll(removed);
                       if (others.isEmpty())
                         qApp->quit();
                       else
                         selectScreen(others.first());
                     }
                     drafts.erase(removed);
                   });
}
