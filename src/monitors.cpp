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
    console.fit(screen->size());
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

void Overlay::selectScreen(QScreen *screen) {
  if (!screen || screen == target)
    return;
  const bool editing = editor != nullptr;
  suspendEditor();
  target = screen;
  qApp->setProperty("targetMonitor", screen->name());
  store = LayoutStore(file, screen->name(), store.name());
  profile.api.display = screenInfo(screen);
  arrange(!editing);
  console.fit(screen->size());
  if (settings && settings->isVisible())
    settings->open();
  if (editing)
    edit();
  qInfo() << "Overlay monitor" << screen->name() << screen->size();
}

void Overlay::watchMonitors() {
  if (!cli.isSet("monitor"))
    focus.selectScreen = [this](QScreen *screen) { selectScreen(screen); };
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
