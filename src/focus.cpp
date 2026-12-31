#include "focus.h"
#include <QApplication>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#ifdef Q_OS_WIN
#include <windows.h>

#include <dwmapi.h>
#else
#include "hyprfocus.h"
#include "waylandkeys.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSocketNotifier>
#include <xcb/xcb.h>
#endif

namespace Focus {
static Window nativeWindow(WId id, bool game) {
  if (auto *widget = QWidget::find(id);
      widget && widget->isVisible() &&
      !widget->property("desktopWindow").toBool() &&
      !widget->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus))
    return Window::Overlay;
  return game ? Window::Game : Window::Other;
}

#ifdef Q_OS_WIN
static Gate *current;
static HWND gameWindowHandle;
static DWORD gamePid;
static HWINEVENTHOOK moveHook;
static QTimer *focusCheck;

static QRect boundsOf(const RECT &r) {
  return {r.left, r.top, r.right - r.left, r.bottom - r.top};
}

struct GameWindow {
  Window kind = Window::Other;
  QScreen *screen = nullptr;
  QRect client;
};

static GameWindow gameWindow(HWND window) {
  RECT bounds{};
  POINT origin{};
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  const auto monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
  if (!monitor || !GetClientRect(window, &bounds) ||
      !ClientToScreen(window, &origin) || !GetMonitorInfoW(monitor, &info))
    return {};
  OffsetRect(&bounds, origin.x, origin.y);
  wchar_t name[256]{};
  GetClassNameW(window, name, 256);
  const auto style = GetWindowLongW(window, GWL_STYLE);
  const bool framed = (style & WS_CAPTION) == WS_CAPTION &&
                      !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW);
  const auto monitorRect = boundsOf(info.rcMonitor);
  const auto client = boundsOf(bounds);
  GameWindow game;
  game.kind = windowsGameWindow(QString::fromWCharArray(name), framed,
                                client, monitorRect);
  // Qt may report a friendly name instead of the Win32 display device.
  for (auto *screen : qApp->screens()) {
    if (screen->geometry().topLeft() != monitorRect.topLeft())
      continue;
    game.screen = screen;
    if (game.kind == Window::WindowedGame)
      game.client = logicalClient(client, monitorRect.topLeft(),
                                  screen->devicePixelRatio());
    break;
  }
  return game;
}

static bool gameVisible() {
  DWORD pid = 0;
  if (!gameWindowHandle || !IsWindowVisible(gameWindowHandle) ||
      IsIconic(gameWindowHandle) ||
      !GetWindowThreadProcessId(gameWindowHandle, &pid) || pid != gamePid)
    return false;
  DWORD cloaked = 0;
  if (SUCCEEDED(DwmGetWindowAttribute(gameWindowHandle, DWMWA_CLOAKED,
                                      &cloaked, sizeof(cloaked))) && cloaked)
    return false;
  return MonitorFromWindow(gameWindowHandle, MONITOR_DEFAULTTONULL) != nullptr;
}

static bool otherMonitor(HWND window) {
  if (!window)
    return false;
  const auto monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
  if (!monitor || monitor == MonitorFromWindow(gameWindowHandle, MONITOR_DEFAULTTONULL))
    return false;
  // A pinned overlay on another display must not cover the user's work.
  auto *screen = gameWindow(gameWindowHandle).screen;
  return screen && screen->name() == qApp->property("targetMonitor").toString();
}

static void CALLBACK moved(HWINEVENTHOOK, DWORD, HWND window, LONG object,
                           LONG child, DWORD, DWORD) {
  if (!current || window != gameWindowHandle || object != OBJID_WINDOW ||
      child != CHILDID_SELF || IsIconic(window) || !IsWindowVisible(window))
    return;
  const auto game = gameWindow(window);
  if (game.kind == Window::Other)
    return;
  if (window == GetForegroundWindow())
    current->update(game.kind, game.screen, game.client);
  else if (current->hudVisible && game.screen && current->selectScreen)
    current->selectScreen(game.screen, game.client);
}

static void trackMoves(HWND window, DWORD pid) {
  if (gameWindowHandle == window && gamePid == pid)
    return;
  if (moveHook)
    UnhookWinEvent(moveHook);
  gameWindowHandle = window;
  gamePid = pid;
  moveHook = nullptr;
  // Even a pinned overlay needs the resize event when startup finishes.
  if (window)
    moveHook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,
                               EVENT_OBJECT_LOCATIONCHANGE, nullptr, moved,
                               pid, 0, WINEVENT_OUTOFCONTEXT);
}

static void waitForGameWindow() {
  // Startup may replace the splash or expand the same HWND without a new
  // foreground event. Keep pending panels closed while the window settles.
  trackMoves(nullptr, 0);
  current->update(Window::Other);
  focusCheck->start();
}

static void refreshForeground() {
  HWND window = GetForegroundWindow();
  if (!current)
    return;
  focusCheck->stop();
  if (!window || IsIconic(window) || !IsWindowVisible(window))
    return waitForGameWindow();
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  bool game = false;
  if (pid != GetCurrentProcessId()) {
    if (HANDLE process =
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
      wchar_t path[32768];
      DWORD length = 32768;
      if (QueryFullProcessImageNameW(process, 0, path, &length))
        game = QString::fromWCharArray(path, length)
                   .section('\\', -1)
                   .compare("RocketLeague.exe", Qt::CaseInsensitive) == 0;
      CloseHandle(process);
    }
  }
  const auto geometry = game ? gameWindow(window) : GameWindow{};
  const auto kind = game ? geometry.kind
                         : nativeWindow(reinterpret_cast<WId>(window), false);
  if (game && kind == Window::Other)
    return waitForGameWindow();
  if (game)
    trackMoves(window, pid);
  const bool visible = !game && current->hudVisible && gameVisible();
  const auto next = windowsFocus(kind, visible, visible && otherMonitor(window));
  if (next == Window::Other)
    trackMoves(nullptr, 0);
  if (next == Window::Passive || (next == Window::WindowedGame && !moveHook))
    focusCheck->start();
  current->update(next, geometry.screen, geometry.client);
}

static void CALLBACK foreground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD,
                                DWORD) {
  refreshForeground();
}

void watch(QObject &owner, Gate &gate) {
  auto hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                              nullptr, foreground, 0, 0, WINEVENT_OUTOFCONTEXT);
  if (!hook) {
    qWarning() << "Could not monitor foreground windows. HUD hidden.";
    return;
  }
  current = &gate;
  gate.refreshForeground = refreshForeground;
  gate.returnToGame = [](WId panel) {
    // Hiding a foreground panel can otherwise reactivate the last app on
    // the other monitor. Never take focus back if the user already left.
    if (gameVisible() && GetForegroundWindow() == reinterpret_cast<HWND>(panel))
      SetForegroundWindow(gameWindowHandle);
  };
  // Only check while waiting for the main foreground window or while
  // another monitor has focus. No polling during normal gameplay.
  focusCheck = new QTimer(&owner);
  focusCheck->setInterval(250);
  QObject::connect(focusCheck, &QTimer::timeout, &owner, [] {
    HWND window = GetForegroundWindow();
    if (!gameWindowHandle) {
      if (window && IsWindowVisible(window) && !IsIconic(window))
        refreshForeground();
    } else if (!gameVisible() || !otherMonitor(window) || !moveHook) {
      refreshForeground();
    }
  });
  QObject::connect(&owner, &QObject::destroyed, [hook] {
    trackMoves(nullptr, 0);
    current = nullptr;
    focusCheck = nullptr;
    UnhookWinEvent(hook);
  });
  refreshForeground();
}
#else
static QScreen *x11Screen(xcb_connection_t *c, xcb_window_t root,
                          xcb_window_t id) {
  auto geometry = xcb_get_geometry(c, id);
  auto origin = xcb_translate_coordinates(c, id, root, 0, 0);
  auto *size = xcb_get_geometry_reply(c, geometry, nullptr);
  auto *pos = xcb_translate_coordinates_reply(c, origin, nullptr);
  QRect window;
  if (size && pos)
    window = {pos->dst_x, pos->dst_y, size->width, size->height};
  free(size);
  free(pos);
  return screenForWindow(window, true);
}

static void watchX11(QObject &owner, Gate &gate) {
  int index = 0;
  auto *c = xcb_connect(nullptr, &index);
  QObject::connect(&owner, &QObject::destroyed, [c] { xcb_disconnect(c); });
  if (xcb_connection_has_error(c))
    return;
  auto roots = xcb_setup_roots_iterator(xcb_get_setup(c));
  while (index-- > 0)
    xcb_screen_next(&roots);
  auto root = roots.data->root;
  auto *reply = xcb_intern_atom_reply(
      c, xcb_intern_atom(c, 0, 18, "_NET_ACTIVE_WINDOW"), nullptr);
  if (!reply)
    return;
  auto atom = reply->atom;
  free(reply);
  uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
  xcb_change_window_attributes(c, root, XCB_CW_EVENT_MASK, &mask);
  auto refresh = [=, &gate](xcb_window_t &tracked) {
    xcb_window_t id = 0;
    auto *active = xcb_get_property_reply(
        c, xcb_get_property(c, 0, root, atom, XCB_ATOM_WINDOW, 0, 1), nullptr);
    if (active && xcb_get_property_value_length(active) == sizeof(id))
      memcpy(&id, xcb_get_property_value(active), sizeof(id));
    free(active);
    bool game = false;
    if (id) {
      auto *prop =
          xcb_get_property_reply(c,
                                 xcb_get_property(c, 0, id, XCB_ATOM_WM_CLASS,
                                                  XCB_ATOM_STRING, 0, 512),
                                 nullptr);
      if (prop) {
        QByteArray names(static_cast<char *>(xcb_get_property_value(prop)),
                         xcb_get_property_value_length(prop));
        for (auto name : names.split('\0'))
          game |= gameClass(QString::fromLatin1(name));
        free(prop);
      }
    }
    const xcb_window_t next =
        game && gate.selectScreen ? id : xcb_window_t{XCB_WINDOW_NONE};
    if (tracked != next) {
      uint32_t events = XCB_EVENT_MASK_NO_EVENT;
      if (tracked)
        xcb_change_window_attributes(c, tracked, XCB_CW_EVENT_MASK, &events);
      tracked = next;
      events = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
      if (tracked)
        xcb_change_window_attributes(c, tracked, XCB_CW_EVENT_MASK, &events);
      xcb_flush(c);
    }
    gate.update(nativeWindow(id, game),
                tracked ? x11Screen(c, root, tracked) : nullptr);
  };
  auto *notifier = new QSocketNotifier(xcb_get_file_descriptor(c),
                                       QSocketNotifier::Read, &owner);
  xcb_window_t tracked = 0;
  refresh(tracked);
  auto drain = [=, &gate]() mutable {
    while (auto *event = xcb_poll_for_event(c)) {
      if ((event->response_type & 127) == XCB_PROPERTY_NOTIFY &&
          reinterpret_cast<xcb_property_notify_event_t *>(event)->atom == atom)
        refresh(tracked);
      else if (tracked &&
               (event->response_type & 127) == XCB_CONFIGURE_NOTIFY &&
               reinterpret_cast<xcb_configure_notify_event_t *>(event)
                       ->window == tracked)
        gate.update(Window::Game, x11Screen(c, root, tracked));
      free(event);
    }
    if (xcb_connection_has_error(c)) {
      notifier->setEnabled(false);
      gate.update(Window::Other);
    }
  };
  drain();
  QObject::connect(notifier, &QSocketNotifier::activated, notifier, drain);
}

// Subscribe before reading the initial window. A newer compositor event
// invalidates any in-flight reply, including replies from an old connection.
class HyprFocus final : public QObject {
  Gate &gate;
  QString base;
  QLocalSocket events;
  QTimer retry, settle;

  void query(QByteArray command, std::function<void(QJsonDocument)> apply) {
    auto *request = new QLocalSocket(this);
    auto version = ++gate.revision;
    connect(request, &QLocalSocket::connected, request,
            [request, command] { request->write("j/" + command); });
    connect(request, &QLocalSocket::disconnected, this,
            [this, request, version, apply] {
              request->deleteLater();
              if (version != gate.revision)
                return;
              auto data = QJsonDocument::fromJson(request->readAll());
              if (data.isNull())
                gate.update(Window::Other);
              else
                apply(data);
            });
    QTimer::singleShot(1000, request, [this, version, request] {
      request->deleteLater();
      gate.reply(version, false);
    });
    request->connectToServer(base + ".socket.sock");
  }

  static bool interactiveWindowVisible() {
    for (auto *widget : QApplication::topLevelWidgets())
      if (widget->isVisible() &&
          !widget->property("desktopWindow").toBool() &&
          !widget->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus))
        return true;
    return false;
  }

  void away() {
    if (!gate.hudVisible || qApp->screens().size() < 2) {
      gate.update(Window::Other);
      return;
    }
    // Release input immediately. Keep the current frame during verification
    // so moving the pointer across outputs doesn't blink the HUD.
    gate.update(Window::Passive);
    query("monitors", [this](QJsonDocument doc) {
      auto workspace = visibleWorkspace(
          doc.array(), qApp->property("targetMonitor").toString());
      if (workspace.name.isEmpty() ||
          (workspace.focused && !interactiveWindowVisible())) {
        gate.update(Window::Other);
        return;
      }
      query("clients", [this, workspace](QJsonDocument clients) {
        gate.update(workspaceFocus(workspace, clients.array(),
                                   interactiveWindowVisible(),
                                   qApp->focusWindow()));
      });
    });
  }

  void check() {
    settle.stop();
    query("activewindow", [this](QJsonDocument doc) {
      auto window = doc.object();
      if (!gameWindow(window)) {
        away();
        return;
      }
      int id = window["monitor"].toInt(-1);
      if (!gate.selectScreen || id < 0 || qApp->screens().size() == 1) {
        gate.update(Window::Game);
        return;
      }
      query("monitors", [this, id](QJsonDocument outputs) {
        auto name = outputName(outputs.array(), id);
        for (auto *screen : qApp->screens()) {
          if (!name.isEmpty() && screen->name() == name) {
            gate.update(Window::Game, screen);
            return;
          }
        }
        gate.update(Window::Game);
      });
    });
  }
  void lost() {
    settle.stop();
    gate.update(Window::Other);
    if (!retry.isActive())
      retry.start(1500);
  }
  void line(QByteArrayView event) {
    if (event.startsWith("configreloaded>>") &&
        QGuiApplication::platformName().startsWith("wayland")) {
      WaylandKeys::disableLayerAnimations();
      WaylandKeys::reload();
      return;
    }
    auto kind = hyprEvent(event);
    if (kind == Event::Ignore)
      return;
    if (kind == Event::Clients) {
      if (gate.hudVisible && !gate.active)
        away();
      else if (gate.active && gate.selectScreen &&
               !event.startsWith("closewindow>>"))
        check();
      return;
    }
    if (kind == Event::Monitor || kind == Event::Workspace) {
      // A keyboard-focused layer can leave activewindow pointing at the game.
      // Release it as soon as the player moves to a different monitor.
      if (kind == Event::Monitor && gate.active && qApp->focusWindow()) {
        const auto monitor = event.sliced(sizeof("focusedmon>>") - 1);
        const auto name = QString::fromUtf8(monitor).section(',', 0, 0);
        if (!name.isEmpty() &&
            name != qApp->property("targetMonitor").toString()) {
          away();
          return;
        }
      }
      check();
      return;
    }
    settle.stop();
    // A layer surface has no toplevel class. Qt's keyboard enter/leave
    // arrives on a different connection from compositor focus events.
    if (kind == Event::Empty) {
      if (interactiveWindowVisible()) {
        ++gate.revision;
        settle.start(40);
      } else
        away();
      return;
    }
    if (kind == Event::Game && gate.selectScreen && qApp->screens().size() > 1)
      check();
    else if (kind == Event::Game)
      gate.update(Window::Game);
    else
      away();
  }

public:
  ~HyprFocus() override { events.disconnect(this); }
  HyprFocus(QObject &owner, Gate &g, QString path)
      : QObject(&owner), gate(g), base(path) {
    retry.setSingleShot(true);
    settle.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, [this] {
      if (!QGuiApplication::focusWindow() || !gate.active)
        away();
    });
    connect(qApp, &QGuiApplication::focusWindowChanged, this,
            [this](QWindow *window) {
              if (events.state() != QLocalSocket::ConnectedState)
                return;
              if ((!window && gate.active) ||
                  (window && gate.hudVisible && !gate.active))
                check();
            });
    connect(&events, &QLocalSocket::readyRead, this, [this] {
      while (events.canReadLine())
        line(events.readLine().trimmed());
    });
    connect(&events, &QLocalSocket::connected, this, &HyprFocus::check);
    connect(&events, &QLocalSocket::disconnected, this, &HyprFocus::lost);
    connect(&events, &QLocalSocket::errorOccurred, this, &HyprFocus::lost);
    auto subscribe = [this] { events.connectToServer(base + ".socket2.sock"); };
    connect(&retry, &QTimer::timeout, this, subscribe);
    subscribe();
  }
};

void watch(QObject &owner, Gate &gate) {
  auto signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
  auto platform = QGuiApplication::platformName();
  if (!signature.isEmpty() &&
      (platform.startsWith("wayland") || platform == "xcb")) {
    new HyprFocus(owner, gate,
                  qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/" +
                      signature + "/");
  } else if (platform.startsWith("wayland")) {
    watchWayland(owner, gate);
  } else if (platform == "xcb" &&
             !qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
    watchX11(owner, gate);
  } else {
    qWarning() << "No supported game focus source. HUD hidden. Use --preview "
                  "for standalone development.";
  }
}
#endif
} // namespace Focus
