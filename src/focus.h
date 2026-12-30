#pragma once
#include <QGuiApplication>
#include <QScreen>
#include <functional>

namespace Focus {
// X11 reports native pixels. Plasma reports logical desktop coordinates.
inline QScreen *screenForWindow(QRect window, bool nativePixels = false) {
  QScreen *best = nullptr;
  qint64 area = 0;
  for (auto *screen : QGuiApplication::screens()) {
    auto bounds = screen->geometry();
    if (nativePixels)
      bounds.setSize(bounds.size() * screen->devicePixelRatio());
    auto overlap = window.intersected(bounds);
    qint64 pixels = qint64(overlap.width()) * overlap.height();
    if (pixels > area) {
      area = pixels;
      best = screen;
    }
  }
  return best;
}

inline bool gameClass(QString name) {
  name = name.trimmed().toLower();
  return name == "rocketleague.exe" || name == "rocketleague" ||
         name == "rocket league" || name == "steam_app_252950";
}

enum class Event { Ignore, Game, Other, Empty, Workspace, Monitor, Clients };
inline Event hyprEvent(QByteArrayView line) {
  if (line.startsWith("focusedmon>>"))
    return Event::Monitor;
  if (line.startsWith("closewindow>>") || line.startsWith("movewindow>>") ||
      line.startsWith("monitorremoved>>") ||
      line.startsWith("moveworkspace>>") || line.startsWith("monitoradded>>"))
    return Event::Clients;
  if (line.startsWith("workspace>>") || line.startsWith("activespecial>>"))
    return Event::Workspace;
  if (!line.startsWith("activewindow>>"))
    return Event::Ignore;
  auto payload = line.sliced(14);
  auto comma = payload.indexOf(',');
  if (comma <= 0)
    return Event::Empty;
  return gameClass(QString::fromUtf8(payload.first(comma))) ? Event::Game
                                                            : Event::Other;
}

enum class Window { Other, Game, Overlay, Passive };
struct Gate {
  bool active = false;
  bool hudVisible = false;
  std::function<void()> redraw;
  std::function<void(QScreen *)> selectScreen;
  quint64 revision = 0;
  void reply(quint64 version, bool game) {
    if (version == revision)
      update(game ? Window::Game : Window::Other);
  }
  std::function<void(bool)> changed;
  void update(Window window, QScreen *screen = nullptr) {
    ++revision;
    if (window == Window::Overlay)
      return;
    bool nextActive = window == Window::Game;
    // A window can move without a foreground change.
    if (nextActive && screen && selectScreen)
      selectScreen(screen);
    // Passive mode can keep an existing HUD, never open one by itself.
    bool nextHud = nextActive || (window == Window::Passive && hudVisible);
    if (active == nextActive && hudVisible == nextHud)
      return;
    hudVisible = nextHud;
    if (active != nextActive) {
      active = nextActive;
      changed(active);
    }
    if (redraw)
      redraw();
  }
};
#ifndef Q_OS_WIN
void watchWayland(QObject &owner, Gate &gate);
#endif
void watch(QObject &owner, Gate &gate);
} // namespace Focus
