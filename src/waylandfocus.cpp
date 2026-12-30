#include "focus.h"
#include "toplevel.h"
#include <QApplication>
#include <QTimer>
#include <QWindow>
#include <wayland-client.h>
#ifdef HAVE_KWAYLAND
#include <KWayland/Client/plasmawindowmanagement.h>
#include <KWayland/Client/registry.h>
#endif

namespace Focus {
using Handle = zwlr_foreign_toplevel_handle_v1;
using Manager = zwlr_foreign_toplevel_manager_v1;

// Layer surfaces don't appear in a desktop's list of application windows.
class Desktop : public QObject {
  Gate &gate;
  QTimer empty;
  bool noToplevel = true;
  struct App {
    QString id;
    QList<wl_output *> outputs;
    bool active = false;
  };
  QHash<Handle *, App> apps;
  Handle *active = nullptr;
  Manager *manager = nullptr;
  wl_registry *registry = nullptr;
  uint32_t global = 0;

  void publish(Window window, QScreen *screen = nullptr) {
    empty.stop();
    noToplevel = window == Window::Overlay;
    if (noToplevel && gate.active) {
      empty.start(0);
      return;
    }
    gate.update(window, screen);
  }
  void clear() {
    active = nullptr;
    publish(Window::Overlay);
  }
  // wlroots reports intersecting outputs without overlap areas. Keep the
  // current output while straddling two monitors to avoid oscillation.
  QScreen *outputFor(const App &app) const {
    QScreen *first = nullptr;
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0) && QT_CONFIG(wayland)
    for (auto *screen : qApp->screens()) {
      auto *native =
          screen->nativeInterface<QNativeInterface::QWaylandScreen>();
      if (!native || !app.outputs.contains(native->output()))
        continue;
      if (screen->name() == qApp->property("targetMonitor").toString())
        return screen;
      if (!first)
        first = screen;
    }
#endif
    return first;
  }
  void commit(Handle *h) {
    auto app = apps.value(h);
    if (app.active) {
      active = h;
      if (gameClass(app.id))
        publish(Window::Game, outputFor(app));
      else
        publish(Window::Other);
    } else if (active == h)
      clear();
  }
  static Desktop *self(void *data) { return static_cast<Desktop *>(data); }
  static void added(void *data, Manager *, Handle *handle) {
    static const zwlr_foreign_toplevel_handle_v1_listener listener = {
        [](void *, Handle *, const char *) {},
        [](void *d, Handle *h, const char *id) {
          self(d)->apps[h].id = QString::fromUtf8(id);
        },
        [](void *d, Handle *h, wl_output *output) {
          if (output)
            self(d)->apps[h].outputs.append(output);
        },
        [](void *d, Handle *h, wl_output *output) {
          self(d)->apps[h].outputs.removeAll(output);
        },
        [](void *d, Handle *h, wl_array *states) {
          auto *values = static_cast<uint32_t *>(states->data);
          bool active = false, minimized = false;
          for (size_t i = 0; i < states->size / sizeof(uint32_t); ++i) {
            minimized |= values[i] == 1;
            active |= values[i] == 2;
          }
          self(d)->apps[h].active = active && !minimized;
        },
        [](void *d, Handle *h) { self(d)->commit(h); },
        [](void *d, Handle *h) {
          auto *desktop = self(d);
          if (desktop->active == h)
            desktop->clear();
          desktop->apps.remove(h);
          zwlr_foreign_toplevel_handle_v1_destroy(h);
        }};
    self(data)->apps.insert(handle, App{});
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, data);
  }
  void release() {
    for (auto *h : apps.keys())
      zwlr_foreign_toplevel_handle_v1_destroy(h);
    apps.clear();
    if (manager)
      zwlr_foreign_toplevel_manager_v1_destroy(manager);
    manager = nullptr;
    active = nullptr;
  }
  void stop() {
    release();
    publish(Window::Other);
  }
#ifdef HAVE_KWAYLAND
  void plasma(wl_display *display) {
    using namespace KWayland::Client;
    auto *r = new Registry(this);
    connect(r, &Registry::plasmaWindowManagementAnnounced, this,
            [this, r](quint32 name, quint32 version) {
              auto *windows = r->createPlasmaWindowManagement(name, version, r);
              auto refresh = [this, windows] {
                auto *w = windows->activeWindow();
                if (windows->isShowingDesktop())
                  publish(Window::Other);
                else if (!w)
                  clear();
                else if (!w->isMinimized() && gameClass(w->appId()))
                  publish(Window::Game, screenForWindow(w->geometry()));
                else
                  publish(Window::Other);
              };
              connect(windows, &PlasmaWindowManagement::activeWindowChanged,
                      this, refresh);
              connect(windows, &PlasmaWindowManagement::showingDesktopChanged,
                      this, refresh);
              connect(windows, &PlasmaWindowManagement::removed, this,
                      [this] { publish(Window::Other); });
              connect(windows, &PlasmaWindowManagement::windowCreated, this,
                      [this, refresh](PlasmaWindow *w) {
                        connect(w, &PlasmaWindow::appIdChanged, this, refresh);
                        connect(w, &PlasmaWindow::geometryChanged, this,
                                [w, refresh] {
                                  if (w->isActive() && gameClass(w->appId()))
                                    refresh();
                                });
                        connect(w, &PlasmaWindow::minimizedChanged, this,
                                refresh);
                        refresh();
                      });
            });
    r->create(display);
    r->setup();
  }
#endif
public:
  Desktop(QObject &owner, Gate &focus, wl_display *display)
      : QObject(&owner), gate(focus) {
    empty.setSingleShot(true);
    connect(&empty, &QTimer::timeout, this, [this] {
      if (!QGuiApplication::focusWindow())
        this->gate.update(Window::Other);
    });
    connect(qApp, &QGuiApplication::focusWindowChanged, this,
            [this](QWindow *window) {
              if (!window && noToplevel && this->gate.active)
                empty.start(0);
            });
#ifdef HAVE_KWAYLAND
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP")
            .contains("KDE", Qt::CaseInsensitive)) {
      plasma(display);
      return;
    }
#endif
    static const wl_registry_listener listener = {
        [](void *data, wl_registry *r, uint32_t name, const char *iface,
           uint32_t) {
          auto *desktop = self(data);
          auto *type = &zwlr_foreign_toplevel_manager_v1_interface;
          if (desktop->manager || qstrcmp(iface, type->name))
            return;
          static const zwlr_foreign_toplevel_manager_v1_listener events = {
              added, [](void *d, Manager *) { self(d)->stop(); }};
          desktop->global = name;
          desktop->manager =
              static_cast<Manager *>(wl_registry_bind(r, name, type, 1));
          zwlr_foreign_toplevel_manager_v1_add_listener(desktop->manager,
                                                        &events, data);
        },
        [](void *data, wl_registry *, uint32_t name) {
          if (name == self(data)->global)
            self(data)->stop();
        }};
    registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, this);
  }
  ~Desktop() override {
    release();
    if (registry)
      wl_registry_destroy(registry);
  }
};
void watchWayland(QObject &owner, Gate &gate) {
#if QT_CONFIG(wayland)
  if (auto *native =
          qApp->nativeInterface<QNativeInterface::QWaylandApplication>())
    new Desktop(owner, gate, native->display());
#endif
}
} // namespace Focus
