#include "waylandkeys.h"
#include "check.h"
#include "hypr-shortcuts-server.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <latch>
#include <lua.hpp>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

static void destroy(wl_client *, wl_resource *r) { wl_resource_destroy(r); }
static void bindManager(wl_client *client, void *, uint32_t, uint32_t id) {
  static const struct hyprland_global_shortcuts_manager_v1_interface methods = {
      [](wl_client *c, wl_resource *, uint32_t handle, const char *name,
         const char *app, const char *, const char *trigger) {
        CHECK(QByteArray(app) == "rloverlay");
        CHECK(WaylandKeys::actionId(name) > 0);
        CHECK(QByteArray(trigger) ==
              defaultBindings()[WaylandKeys::actionId(name) - 1]
                  .trigger()
                  .toUtf8());
        static const struct hyprland_global_shortcut_v1_interface shortcut = {
            destroy};
        auto *r = wl_resource_create(c, &hyprland_global_shortcut_v1_interface,
                                     1, handle);
        wl_resource_set_implementation(r, &shortcut, nullptr, nullptr);
        hyprland_global_shortcut_v1_send_pressed(r, 0, 0, 0);
        hyprland_global_shortcut_v1_send_released(r, 0, 0, 1);
      },
      destroy};
  auto *r = wl_resource_create(
      client, &hyprland_global_shortcuts_manager_v1_interface, 1, id);
  wl_resource_set_implementation(r, &methods, nullptr, nullptr);
}

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  // Run the generated binding script against a small fake Hyprland Lua API.
  QStringList conflicts;
  auto code =
      WaylandKeys::installScript({QJsonObject{{"key", "F2"}, {"modmask", 0}}},
                                 conflicts, defaultBindings());
  CHECK(conflicts.size() == 1);
  auto *l = luaL_newstate();
  luaL_openlibs(l);
  CHECK(luaL_dostring(l, R"(
    bound={}
    hl={dsp={global=function(action) return action end}}
    function hl.layer_rule(spec)
      assert(not installed)
      assert(spec.match.namespace == "^rloverlay$" and spec.no_anim == true)
      installed = true
      return {}
    end
    function hl.bind(key,action,options)
      assert(not bound[key])
      bound[key]=action
      return {remove=function() bound[key]=nil end}
    end
  )") == 0);
  for (int i = 0; i < 2; i++)
    CHECK(luaL_dostring(l, WaylandKeys::layerScript().toUtf8().constData()) ==
          0);
  CHECK(luaL_dostring(l, "assert(installed)") == 0);
  for (int i = 0; i < 2; i++)
    CHECK(luaL_dostring(l, code.toUtf8().constData()) == 0);
  CHECK(luaL_dostring(l, R"(
    assert(not bound["F2"])
    assert(bound["F3"]=="rloverlay:overlay")
    assert(bound["F4"]=="rloverlay:edit")
  )") == 0);
  CHECK(luaL_dostring(l, WaylandKeys::cleanupScript().toUtf8().constData()) ==
        0);
  CHECK(luaL_dostring(l, "assert(not next(bound))") == 0);
  auto custom = defaultBindings();
  CHECK(custom[0].parse("F2"));
  CHECK(custom[1].parse("Alt+K"));
  CHECK(custom[2].parse("off"));
  conflicts.clear();
  auto script = WaylandKeys::installScript(
      {QJsonObject{{"key", "k"}, {"modmask", 5}}}, conflicts, custom);
  CHECK(conflicts.isEmpty());
  for (int i = 0; i < 2; ++i) {
    CHECK(luaL_dostring(l, script.toUtf8()) == 0);
    CHECK(luaL_dostring(l, R"(
      assert(bound["F2"]=="rloverlay:console")
      assert(bound["ALT + K"]=="rloverlay:overlay")
      assert(not bound["F4"])
    )") == 0);
  }
  WaylandKeys::installScript({QJsonObject{{"key", "K"}, {"modmask", 8}}},
                             conflicts, custom);
  CHECK(conflicts == QStringList{"Alt+K"});
  CHECK(custom[0].parse("|"));
  conflicts.clear();
  script = WaylandKeys::installScript({}, conflicts, custom);
  CHECK(luaL_dostring(l, script.toUtf8()) == 0);
  CHECK(luaL_dostring(l, "assert(bound['bar']=='rloverlay:console')") == 0);
  WaylandKeys::installScript({QJsonObject{{"key", "bar"}, {"modmask", 0}}},
                             conflicts, custom);
  CHECK(conflicts == QStringList{"Pipe"});
  lua_close(l);
  CHECK(WaylandKeys::actionId("console") == 1);
  CHECK(WaylandKeys::actionId("overlay") == 2);
  CHECK(WaylandKeys::actionId("edit") == 3);
  CHECK(WaylandKeys::actionId("unknown") == 0);
  if (!app.arguments().contains("--compositor"))
    return 0;

  // Isolate both the Wayland display and Hyprland control socket.
  QTemporaryDir dir;
  CHECK(dir.isValid());
  CHECK(QDir(dir.path()).mkpath("hypr/test"));
  qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
  qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
  int sockets[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0);
  auto *server = wl_display_create();
  CHECK(wl_global_create(server,
                         &hyprland_global_shortcuts_manager_v1_interface, 1,
                         nullptr, bindManager));
  ucred credentials{};
  socklen_t len = sizeof credentials;
  if (getsockopt(sockets[0], SOL_SOCKET, SO_PEERCRED, &credentials, &len) < 0 &&
      errno == EPERM) {
    qWarning("Sandbox denies local socket credentials required by "
             "libwayland-server");
    wl_display_destroy(server);
    close(sockets[0]);
    close(sockets[1]);
    return 77;
  }
  CHECK(wl_client_create(server, sockets[0]));
  qputenv("WAYLAND_SOCKET", QByteArray::number(sockets[1]));
  std::jthread thread([&] { wl_display_run(server); });
  std::latch listening(1);
  std::jthread control([&] {
    QLocalServer ipc;
    CHECK(ipc.listen(dir.filePath("hypr/test/.socket.sock")));
    listening.count_down();
    auto expect = [&](QByteArray command, QByteArray reply = "ok") {
      CHECK(ipc.waitForNewConnection(2000));
      auto *peer = ipc.nextPendingConnection();
      CHECK(peer);
      QByteArray received;
      while (received.size() < command.size()) {
        CHECK(peer->bytesAvailable() || peer->waitForReadyRead(1000));
        received += peer->readAll();
      }
      CHECK(received == command);
      CHECK(peer->write(reply) == reply.size());
      peer->disconnectFromServer();
      if (peer->state() != QLocalSocket::UnconnectedState)
        CHECK(peer->waitForDisconnected(1000));
      delete peer;
    };
    auto cleanup = "/eval " + WaylandKeys::cleanupScript().toUtf8();
    QStringList taken;
    auto install =
        "/eval " +
        WaylandKeys::installScript({}, taken, defaultBindings()).toUtf8();
    auto assign = [&] {
      expect("j/binds", "[" + QByteArray(65536, ' ') + "]");
      expect(install);
      expect("j/binds", "[]");
    };
    expect("/eval " + WaylandKeys::layerScript().toUtf8());
    expect(cleanup);
    assign();
    expect(cleanup);
    assign();
    assign();
    expect(cleanup);
  });
  listening.wait();
  CHECK(WaylandKeys::disableLayerAnimations());
  static int reports = 0;
  auto previous = qInstallMessageHandler(
      [](QtMsgType type, const QMessageLogContext &, const QString &msg) {
        if (type == QtInfoMsg && msg.startsWith("Shortcuts: Hyprland"))
          ++reports;
      });
  QList<int> actions;
  QObject owner;
  auto enable = WaylandKeys::start(owner, defaultBindings(),
                                   [&](int id) { actions.append(id); });
  QObject::connect(&app, &QCoreApplication::aboutToQuit,
                   [&] { qDeleteAll(owner.children()); });
  CHECK(enable);
  enable(true);
  enable(false);
  WaylandKeys::reload(); // A config reload while away must leave keys free.
  enable(true);
  WaylandKeys::reload();
  QTimer::singleShot(50, &app, &QCoreApplication::quit);
  app.exec();
  wl_display_terminate(server);
  thread.join();
  wl_display_destroy_clients(server);
  wl_display_destroy(server);
  qInstallMessageHandler(previous);
  CHECK(reports == 1);
  CHECK(actions == QList<int>({1, 2, 3}));
  control.join();
  CHECK(!WaylandKeys::disableLayerAnimations());
}
