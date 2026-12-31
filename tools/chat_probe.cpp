// Standalone typing test. Only --game registers a desktop shortcut.
#include "focus.h"
#include "platform.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include "virtual-keyboard.h"
#include <QTemporaryFile>
#include <QtGui/qguiapplication_platform.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#endif

namespace {
const QString sample = "amazing save";

#ifdef Q_OS_WIN
struct Keyboard {
  const QString message;
  bool start() { return true; }
  void stop() {}

  bool tap(int index, uint32_t) {
    // Unicode input avoids guessing physical keys on different layouts.
    INPUT events[2]{};
    for (auto &event : events) {
      event.type = INPUT_KEYBOARD;
      event.ki.wScan = message.at(index).unicode();
      event.ki.dwFlags = KEYEVENTF_UNICODE;
    }
    events[1].ki.dwFlags |= KEYEVENTF_KEYUP;
    return SendInput(2, events, sizeof(INPUT)) == 2;
  }
};
#else
struct Keyboard {
  const QString message;
  zwp_virtual_keyboard_manager_v1 *manager = nullptr;
  zwp_virtual_keyboard_v1 *device = nullptr;
  QList<uint32_t> keys;
  QByteArray keymap;

  ~Keyboard() {
    stop();
    if (manager)
      zwp_virtual_keyboard_manager_v1_destroy(manager);
  }

  void stop() {
    if (device)
      zwp_virtual_keyboard_v1_destroy(device);
    device = nullptr;
  }

  bool prepare(wl_display *display) {
    static const wl_registry_listener listener = {
        [](void *data, wl_registry *registry, uint32_t id, const char *name,
           uint32_t) {
          auto &self = *static_cast<Keyboard *>(data);
          const auto *type = &zwp_virtual_keyboard_manager_v1_interface;
          if (!self.manager && QByteArrayView(name) == type->name)
            self.manager = static_cast<zwp_virtual_keyboard_manager_v1 *>(
                wl_registry_bind(registry, id, type, 1));
        },
        [](void *, wl_registry *, uint32_t) {}};
    auto *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, this);
    const int result = wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    if (result < 0 || !manager)
      return false;

    auto *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context)
      return false;
    auto *map = xkb_keymap_new_from_names(context, nullptr,
                                          XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!map)
      return false;
    // Resolve unmodified keys in the virtual keyboard's layout. XKB codes
    // start eight positions above Wayland's evdev codes.
    for (auto letter : message) {
      for (auto code = xkb_keymap_min_keycode(map);
           code <= xkb_keymap_max_keycode(map); ++code) {
        const xkb_keysym_t *symbols;
        if (xkb_keymap_key_get_syms_by_level(map, code, 0, 0, &symbols) == 1 &&
            xkb_keysym_to_utf32(*symbols) == letter.unicode()) {
          keys.append(code - 8);
          break;
        }
      }
    }
    auto *text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
    xkb_keymap_unref(map);
    if (!text)
      return false;
    keymap = QByteArray(text);
    keymap.append('\0');
    free(text);
    return keys.size() == message.size();
  }

  bool start() {
    auto *seat =
        qApp->nativeInterface<QNativeInterface::QWaylandApplication>()->seat();
    QTemporaryFile file;
    if (!seat || !file.open() || file.write(keymap) != keymap.size() ||
        !file.flush())
      return false;
    device =
        zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(manager, seat);
    if (!device)
      return false;
    zwp_virtual_keyboard_v1_keymap(device, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1,
                                   file.handle(), keymap.size());
    return true;
  }

  bool tap(int index, uint32_t time) {
    zwp_virtual_keyboard_v1_key(device, time, keys.at(index),
                                WL_KEYBOARD_KEY_STATE_PRESSED);
    zwp_virtual_keyboard_v1_key(device, time, keys.at(index),
                                WL_KEYBOARD_KEY_STATE_RELEASED);
    return true;
  }
};
#endif
// The Stats API cannot tell us whether chat is open. Require a manual
// shortcut, never send Enter, and exit after a single attempt.
int gameTest(QApplication &app, Keyboard &keyboard) {
  Focus::Gate gate;
  QTimer step;
  step.setInterval(250);
  QElapsedTimer elapsed;
  int sent = 0;
  QObject owner;
  Bindings keys{};
  keys[0] = {"console", "Type gl once in an open chat field", "F8"};
  auto enable = registerKeys(owner, keys, [&](int action) {
    if (action != 1 || !gate.active || step.isActive())
      return;
    if (!keyboard.start()) {
      qCritical("Could not create the virtual keyboard");
      app.exit(1);
      return;
    }
    qInfo("F8 received. Requesting gl one letter at a time.");
    elapsed.start();
    step.start();
  });
  if (!enable)
    return 1;
  gate.changed = [&](bool active) {
    if (!active && step.isActive()) {
      step.stop();
      qWarning("Stopped · Rocket League lost focus after %d key request(s)",
               sent);
      app.exit(1);
    }
    enable(active);
  };
  QObject::connect(&step, &QTimer::timeout, &owner, [&] {
    if (sent == keyboard.message.size()) {
      step.stop();
      qInfo("Requested both letters. Check chat for gl and press Esc to "
            "discard.");
      app.quit();
      return;
    }
    const auto ms = elapsed.elapsed();
    if (!gate.active || !keyboard.tap(sent, ms)) {
      qWarning("Stopped · Game focus or input unavailable");
      app.exit(1);
      return;
    }
    qInfo().noquote() << "Requested" << keyboard.message.at(sent) << "at" << ms
                      << "ms";
    ++sent;
  });
  QTimer::singleShot(60000, &owner, [&] {
    qWarning("Test timed out");
    app.exit(1);
  });
  qInfo("Open Rocket League chat manually and press F8 within 60 seconds. No "
        "Enter key will be sent.");
  Focus::watch(owner, gate);
  return app.exec();
}
} // namespace

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  const bool game = app.arguments().contains("--game");
  Keyboard keyboard{game ? QStringLiteral("gl") : sample};
#ifndef Q_OS_WIN
  auto *wayland = app.nativeInterface<QNativeInterface::QWaylandApplication>();
  if (!wayland) {
    qCritical("Launch this probe under native Wayland.");
    return 1;
  }
  if (!keyboard.prepare(wayland->display())) {
    qCritical("No virtual keyboard manager or the XKB layout cannot type the "
              "sample.");
    return 1;
  }

#endif
  if (game)
    return gameTest(app, keyboard);
  const auto &message = keyboard.message;
  QWidget window;
  window.setWindowTitle("RLOverlay · Typing test");
  window.setStyleSheet(R"(
    QWidget { background:#101a2a; color:#adc0d9; font-size:14px; }
    #title { color:#eaf1fc; font-size:22px; font-weight:700; }
    QLineEdit { background:#0b1320; color:#eaf1fc; border:1px solid #7ceacf; border-radius:7px; padding:12px; font-size:22px; }
    #result { color:#7ceacf; }
  )");
  QVBoxLayout layout(&window);
  layout.setContentsMargins(24, 24, 24, 24);
  layout.setSpacing(14);
  QLabel title("Keyboard typing test");
  title.setObjectName("title");
  QLabel hint("Press F8 here to type “" + message + "”. Switch focus to stop.");
  QLineEdit field;
  field.setPlaceholderText("Waiting for F8");
  field.setContextMenuPolicy(Qt::NoContextMenu);
  QLabel result("Ready · No Enter key or clipboard");
  result.setObjectName("result");
  for (QWidget *item : QList<QWidget *>{&title, &hint, &field, &result})
    layout.addWidget(item);

  QTimer timer;
  timer.setSingleShot(true);
  QElapsedTimer elapsed;
  int sent = 0;
  auto finish = [&](QString status) {
    elapsed.invalidate();
    timer.stop();
    keyboard.stop();
    result.setText(status);
    qInfo().noquote() << status;
  };
  auto focused = [&] {
#ifdef Q_OS_WIN
    if (GetForegroundWindow() != reinterpret_cast<HWND>(window.winId()))
      return false;
#endif
    return window.isActiveWindow() && field.hasFocus() &&
           !QApplication::keyboardModifiers();
  };
  QObject::connect(&app, &QApplication::focusChanged, &timer, [&] {
    if (elapsed.isValid() && !focused())
      finish("Stopped · Focus changed");
  });
  QObject::connect(&timer, &QTimer::timeout, &window, [&] {
    // The desktop routes input by focus. Only continue when this field received
    // the entire previous prefix, and never queue the rest of the message.
    if (!focused())
      return finish("Stopped · Focus or modifiers changed");
    if (field.text() != message.left(sent))
      return finish("Stopped · Unexpected input or missing character");
    if (sent == message.size())
      return finish(QString("Passed · %1 characters in %2 ms")
                        .arg(sent)
                        .arg(elapsed.elapsed()));
    if (!keyboard.tap(sent, elapsed.elapsed()))
      return finish("Stopped · Keyboard input failed");
    ++sent;
    timer.start(80);
  });
  QShortcut shortcut(Qt::Key_F8, &field);
  shortcut.setAutoRepeat(false);
  QObject::connect(&shortcut, &QShortcut::activated, &window, [&] {
    if (elapsed.isValid() || !focused())
      return;
    if (!keyboard.start())
      return finish("Could not create the virtual keyboard");
    field.clear();
    result.setText("Typing…");
    sent = 0;
    elapsed.start();
    timer.start(80);
  });
  window.show();
  field.setFocus();
  return app.exec();
}
