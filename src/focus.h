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

enum class Window { Other, Game, WindowedGame, Overlay, Passive };
#ifdef Q_OS_WIN
// The game can briefly have a title bar between the splash and borderless
// mode. Allow manual shortcuts there, but defer automatic panel activation.
inline Window windowsGameWindow(QStringView windowClass, bool framed,
                                QRect bounds, QRect monitor) {
  if (bounds.isEmpty() || windowClass.contains(u"splash", Qt::CaseInsensitive))
    return Window::Other;
  if (framed && bounds != monitor)
    return Window::WindowedGame;
  if (!monitor.isEmpty() && bounds.contains(monitor))
    return Window::Game;
  return Window::Other;
}

// Qt leaves Windows screen origins in desktop pixels. Only the offset
// within the monitor and the client size need conversion to logical pixels.
inline QRect logicalClient(QRect client, QPoint monitorOrigin, qreal scale) {
  return {(client.topLeft() - monitorOrigin) / scale,
          (client.size() / scale).expandedTo({1, 1})};
}

// Returning directly to a panel must reactivate its shortcuts, even when
// Rocket League itself never became the foreground window again.
inline Window windowsFocus(Window foreground, bool gameVisible, bool otherScreen) {
  if (foreground == Window::Game || foreground == Window::WindowedGame)
    return foreground;
  if (!gameVisible)
    return Window::Other;
  if (foreground == Window::Overlay)
    return Window::Game;
  return otherScreen ? Window::Passive : Window::Other;
}
#endif
struct Gate {
  bool active = false;
  bool autoOpenPanels = false;
  bool hudVisible = false;
#ifdef Q_OS_WIN
  std::function<void(WId)> returnToGame;
  std::function<void()> refreshForeground;
#endif
  std::function<void()> redraw;
  std::function<void(QScreen *, QRect)> selectScreen;
  quint64 revision = 0;
  void reply(quint64 version, bool game) {
    if (version == revision)
      update(game ? Window::Game : Window::Other);
  }
  std::function<void(bool)> changed;
  void update(Window window, QScreen *screen = nullptr, QRect client = {}) {
    ++revision;
    if (window == Window::Overlay)
      return;
    const bool nextAutoOpen = window == Window::Game;
    const bool nextActive = nextAutoOpen || window == Window::WindowedGame;
    // A window can move without a foreground change.
    if (nextActive && screen && selectScreen)
      selectScreen(screen, client);
    // Passive mode can keep an existing HUD, never open one by itself.
    bool nextHud = nextActive || (window == Window::Passive && hudVisible);
    if (active == nextActive && hudVisible == nextHud &&
        autoOpenPanels == nextAutoOpen)
      return;
    autoOpenPanels = nextAutoOpen;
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
