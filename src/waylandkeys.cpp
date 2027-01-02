#include "waylandkeys.h"
#include "hypr-shortcuts.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QPointer>
#include <QSocketNotifier>
#include <array>
#include <libportal/portal.h>
#include <memory>

namespace WaylandKeys {
int actionId(const QString &name) {
  static const auto keys = defaultBindings();
  for (int i = 0; i < int(keys.size()); ++i)
    if (name == keys[i].name)
      return i + 1;
  return 0;
}

static void status(ShortcutStatus result) {
  if (!qApp || QCoreApplication::closingDown())
    return;
  shortcutStatus = result;
  // Focus loss clears the UI state, but does not change the binding result.
  static QString lastReport;
  if (lastReport == result.detail)
    return;
  lastReport = result.detail;
  qInfo().noquote() << "Shortcuts:" << result.detail;
}

// Keep handles in the compositor's Lua environment. Removing by key would
// also delete unrelated bindings added while the overlay was running.
QString cleanupScript() {
  return "if __rloverlay_keys then for _, b in pairs(__rloverlay_keys) do "
         "pcall(function() b:remove() end) end __rloverlay_keys = nil end ";
}
static bool matches(const QJsonObject &existing, const Binding &key) {
  return existing["modmask"].toInt() == key.modifiers &&
         existing["key"].toString().compare(key.key, Qt::CaseInsensitive) == 0;
}

QString installScript(const QJsonArray &bindings, QStringList &conflicts,
                      const Bindings &keys) {
  QString script = cleanupScript() + "__rloverlay_keys = {} ";
  for (const auto &key : keys) {
    if (key.key.isEmpty())
      continue;
    bool taken = false;
    for (auto entry : bindings) {
      auto b = entry.toObject();
      if (!matches(b, key))
        continue;
      auto name = b["arg"].toString().section(':', 1);
      if (actionId(name) && b["arg"].toString() == "rloverlay:" + name &&
          b["description"].toString() == "RLOverlay temporary " + name)
        continue;
      taken = true;
      break;
    }
    if (taken) {
      conflicts << key.display();
      continue;
    }
    // Only fixed action names and validated key tokens reach Lua.
    auto combo = key.parts().join(" + ").toUpper();
    if (key.key == "Grave" || key.key == "Bar")
      combo.replace(key.key.toUpper(), key.key.toLower());
    script += QString("__rloverlay_keys.%1 = hl.bind('%2', "
                      "hl.dsp.global('rloverlay:%1'), {description='RLOverlay "
                      "temporary %1'}) ")
                  .arg(key.name, combo);
  }
  return script;
}

static QByteArray hyprRequest(const QByteArray &command) {
  const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
  const auto instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
  if (runtime.isEmpty() || instance.isEmpty())
    return {};

  QDeadlineTimer deadline(1500);
  QLocalSocket socket;
  socket.connectToServer(runtime + "/hypr/" + instance + "/.socket.sock");
  if (!socket.waitForConnected(deadline.remainingTime()) ||
      socket.write(command) != command.size())
    return {};

  // Hyprland closes the connection after the last chunk of each reply.
  QByteArray reply;
  while (socket.state() == QLocalSocket::ConnectedState) {
    if (deadline.hasExpired())
      return {};
    if (!socket.waitForReadyRead(deadline.remainingTime()) &&
        socket.error() != QLocalSocket::PeerClosedError)
      return {};
    reply += socket.readAll();
  }
  return reply;
}

static QByteArray evalHypr(const QString &script) {
  return hyprRequest("/eval " + script.toUtf8());
}

// Reuse a single rule across launches. Hyprland can animate a snapshot
// even after the client has already unmapped the layer.
QString layerScript() {
  return QStringLiteral(R"(
    if not __rloverlay_cut then
      __rloverlay_cut = hl.layer_rule({
        name = "rloverlay-instant",
        match = { namespace = "^rloverlay$" },
        no_anim = true
      })
    end
  )");
}

bool disableLayerAnimations() {
  if (qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
    return false;
  auto reply = evalHypr(layerScript()).trimmed();
  if (reply.isEmpty() || reply.toLower().contains("error")) {
    qWarning() << "Could not confirm Hyprland no_anim rule for RLOverlay"
               << reply;
    return false;
  }
  return true;
}

static void assignHypr(const Bindings &keys) {
  auto existing = QJsonDocument::fromJson(hyprRequest("j/binds"));
  if (!existing.isArray()) {
    status({"Hyprland actions registered. Cannot check bindings, leaving keys "
            "unchanged.",
            "Couldn’t verify shortcuts. Check your desktop settings.",
            ShortcutStatus::Warning});
    return;
  }
  QStringList conflicts;
  auto code = installScript(existing.array(), conflicts, keys);
  evalHypr(code);
  auto current = QJsonDocument::fromJson(hyprRequest("j/binds")).array();
  QStringList bound, missing;
  int enabled = 0;
  for (const auto &key : keys) {
    if (key.key.isEmpty())
      continue;
    ++enabled;
    missing << key.display();
    for (auto entry : current) {
      auto b = entry.toObject();
      if (b["description"].toString() ==
              QString("RLOverlay temporary %1").arg(key.name) &&
          matches(b, key)) {
        missing.removeLast();
        bound.append(QString("%1 %2").arg(key.name, key.display()));
        break;
      }
    }
  }
  auto message =
      QString("Hyprland %1/%2 confirmed. ").arg(bound.size()).arg(enabled) +
      bound.join(", ");
  if (!conflicts.isEmpty())
    message += " Already bound: " + conflicts.join(", ");
  if (bound.size() + conflicts.size() < enabled)
    message += " Check hyprctl binds. Temporary bindings require Hyprland Lua.";
  status(ShortcutStatus::registration(message, enabled, missing));
}

struct Hypr : QObject {
  Bindings keys;
  wl_display *display = nullptr;
  hyprland_global_shortcuts_manager_v1 *manager = nullptr;
  std::array<hyprland_global_shortcut_v1 *, std::tuple_size_v<Bindings>>
      handles{};
  std::function<void(int)> action;
  bool ready = false, installed = false;
  // The protocol handles can stay connected. Only the Lua bindings grab keys.
  void enable(bool active) {
    if ((!ready && active) || active == installed)
      return;
    installed = active;
    if (active)
      assignHypr(keys);
    else
      evalHypr(cleanupScript());
  }
  ~Hypr() override {
    enable(false);
    for (auto *h : handles)
      if (h)
        hyprland_global_shortcut_v1_destroy(h);
    if (manager)
      hyprland_global_shortcuts_manager_v1_destroy(manager);
    if (display) {
      wl_display_flush(display);
      wl_display_disconnect(display);
    }
  }
  bool open() {
    // A dedicated connection keeps protocol errors (e.g. a second instance)
    // isolated from the Qt windows.
    display = wl_display_connect(nullptr);
    if (!display)
      return false;
    auto *registry = wl_display_get_registry(display);
    static const wl_registry_listener listener = {
        [](void *ctx, wl_registry *r, uint32_t name, const char *iface,
           uint32_t) {
          auto *self = static_cast<Hypr *>(ctx);
          auto *type = &hyprland_global_shortcuts_manager_v1_interface;
          if (qstrcmp(iface, type->name) == 0)
            self->manager = static_cast<hyprland_global_shortcuts_manager_v1 *>(
                wl_registry_bind(r, name, type, 1));
        },
        [](void *, wl_registry *, uint32_t) {}};
    wl_registry_add_listener(registry, &listener, this);
    int result = wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    if (result < 0 || !manager)
      return false;
    static const hyprland_global_shortcut_v1_listener callbacks = {
        [](void *ctx, hyprland_global_shortcut_v1 *trigger, uint32_t, uint32_t,
           uint32_t) {
          auto *self = static_cast<Hypr *>(ctx);
          for (int i = 0; i < int(self->handles.size()); ++i) {
            if (self->handles[i] == trigger) {
              self->action(i + 1);
              return;
            }
          }
        },
        [](void *, hyprland_global_shortcut_v1 *, uint32_t, uint32_t,
           uint32_t) {}};
    for (int i = 0; i < int(keys.size()); ++i) {
      auto &key = keys[i];
      if (key.key.isEmpty())
        continue;
      handles[i] = hyprland_global_shortcuts_manager_v1_register_shortcut(
          manager, key.name.toUtf8(), "rloverlay", key.description.toUtf8(),
          key.trigger().toUtf8());
      hyprland_global_shortcut_v1_add_listener(handles[i], &callbacks, this);
    }
    if (wl_display_roundtrip(display) < 0) {
      status(
          {"Hyprland rejected shortcut registration. Check for another "
           "RLOverlay instance.",
           "Couldn’t register shortcuts. Close any other copies of RLOverlay.",
           ShortcutStatus::Warning});
      return true;
    }
    auto *watch = new QSocketNotifier(wl_display_get_fd(display),
                                      QSocketNotifier::Read, this);
    connect(watch, &QSocketNotifier::activated, this, [this, watch] {
      if (wl_display_dispatch(display) < 0) {
        watch->setEnabled(false);
        ready = false;
        enable(false);
        status({"Hyprland shortcut connection lost",
                "Shortcuts disconnected. Restart RLOverlay.",
                ShortcutStatus::Warning});
      } else
        wl_display_flush(display);
    });
    ready = true;
    // Drop stale temporary bindings left by a previously killed instance.
    evalHypr(cleanupScript());
    return true;
  }
};

static QPointer<Hypr> currentHypr;
void reload() {
  if (currentHypr && currentHypr->installed)
    assignHypr(currentHypr->keys);
}

struct Portal : QObject {
  Bindings keys;
  std::function<void(int)> action;
  XdpPortal *portal = nullptr;
  XdpGlobalShortcutsSession *session = nullptr;
  GCancellable *cancel = g_cancellable_new();
  ~Portal() override {
    g_cancellable_cancel(cancel);
    if (session) {
      g_signal_handlers_disconnect_by_data(session, this);
      xdp_global_shortcuts_session_close(session);
      g_object_unref(session);
    }
    g_clear_object(&portal);
    g_object_unref(cancel);
  }
  void report(GPtrArray *list) {
    QStringList assigned, missing;
    for (const auto &key : keys)
      if (!key.key.isEmpty())
        missing << key.display();
    for (guint i = 0; i < list->len; i++) {
      auto *entry = static_cast<XdpGlobalShortcutAssigned *>(list->pdata[i]);
      auto id = xdp_global_shortcut_assigned_get_shortcut_id(entry);
      auto trigger = QString::fromUtf8(
          xdp_global_shortcut_assigned_get_trigger_description(entry));
      const int index = actionId(id);
      if (!index || keys[index - 1].key.isEmpty())
        continue;
      if (!trigger.isEmpty())
        missing.removeOne(keys[index - 1].display());
      assigned.append(QString(id) + " " +
                      (trigger.isEmpty() ? "(no trigger reported)" : trigger));
    }
    const auto detail =
        QString("Wayland portal %1 registered. ").arg(assigned.size()) +
        assigned.join(", ");
    if (!missing.isEmpty())
      status({detail,
              "Check shortcut assignments in your desktop settings for " +
                  missing.join(", ") + ".",
              ShortcutStatus::Warning});
    else
      status(ShortcutStatus::registration(detail, assigned.size(), {}));
  }
  static void failure(GError *error) {
    status({QString("Wayland portal unavailable or declined. ") +
                (error ? error->message : ""),
            "Shortcuts unavailable. Check shortcut permissions in your desktop "
            "settings.",
            ShortcutStatus::Warning});
    g_clear_error(&error);
  }
  void open() {
    GError *error = nullptr;
    portal = xdp_portal_initable_new(&error);
    if (!portal) {
      failure(error);
      return;
    }
    status({"Waiting for Wayland shortcut portal",
            "Waiting for shortcut approval…"});
    xdp_portal_create_global_shortcuts_session(portal, cancel, sessionReady,
                                               new QPointer<Portal>(this));
  }

  // Rebinding can destroy the owner before the portal replies. Always finish
  // the GLib request, but only publish results for a live owner.
  static QPointer<Portal> takeOwner(gpointer data) {
    std::unique_ptr<QPointer<Portal>> owner(
        static_cast<QPointer<Portal> *>(data));
    return *owner;
  }

  static void sessionReady(GObject *source, GAsyncResult *result,
                           gpointer data) {
    auto owner = takeOwner(data);
    GError *error = nullptr;
    auto *created = xdp_portal_create_global_shortcuts_session_finish(
        XDP_PORTAL(source), result, &error);
    if (!owner) {
      if (created) {
        xdp_global_shortcuts_session_close(created);
        g_object_unref(created);
      }
      g_clear_error(&error);
      return;
    }
    if (!created) {
      failure(error);
      return;
    }
    owner->session = created;
    owner->bindShortcuts();
  }

  void bindShortcuts() {
    g_signal_connect(session, "activated",
                     G_CALLBACK(+[](XdpGlobalShortcutsSession *, const char *id,
                                    guint64, GVariant *, gpointer context) {
                       auto *self = static_cast<Portal *>(context);
                       int index = actionId(id);
                       if (index && !self->keys[index - 1].key.isEmpty())
                         self->action(index);
                     }),
                     this);
    g_signal_connect(session, "shortcuts-changed",
                     G_CALLBACK(+[](XdpGlobalShortcutsSession *,
                                    GPtrArray *list, gpointer context) {
                       static_cast<Portal *>(context)->report(list);
                     }),
                     this);

    auto *requests = g_ptr_array_new_with_free_func([](gpointer p) {
      xdp_global_shortcut_free(static_cast<XdpGlobalShortcut *>(p));
    });
    for (const auto &key : keys)
      if (!key.key.isEmpty())
        g_ptr_array_add(requests,
                        xdp_global_shortcut_new(key.name.toUtf8(),
                                                key.description.toUtf8(),
                                                key.trigger().toUtf8()));
    xdp_global_shortcuts_session_bind_shortcuts(session, requests, nullptr,
                                                cancel, shortcutsReady,
                                                new QPointer<Portal>(this));
    g_ptr_array_unref(requests);
  }

  static void shortcutsReady(GObject *source, GAsyncResult *result,
                             gpointer data) {
    auto owner = takeOwner(data);
    GError *error = nullptr;
    auto *assigned = xdp_global_shortcuts_session_bind_shortcuts_finish(
        XDP_GLOBAL_SHORTCUTS_SESSION(source), result, &error);
    if (!owner)
      g_clear_error(&error);
    else if (!assigned)
      failure(error);
    else
      owner->report(assigned);
    if (assigned)
      g_ptr_array_unref(assigned);
  }
};

std::function<void(bool)> start(QObject &owner, const Bindings &keys,
                                std::function<void(int)> action) {
  if (qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE")) {
    auto *hypr = new Hypr;
    hypr->keys = keys;
    hypr->action = action;
    if (hypr->open()) {
      hypr->setParent(&owner);
      currentHypr = hypr;
      return [hypr](bool active) { hypr->enable(active); };
    }
    delete hypr;
  }
  // Closing the portal session releases the keys to other applications.
  return [&owner, keys, action = std::move(action),
          portal = QPointer<Portal>()](bool active) mutable {
    if (!active) {
      delete portal.data();
    } else if (!portal) {
      portal = new Portal;
      portal->setParent(&owner);
      portal->keys = keys;
      portal->action = action;
      portal->open();
    }
  };
}
} // namespace WaylandKeys
