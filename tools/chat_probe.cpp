// Standalone typing test. Only --game registers a desktop shortcut.
#include "focus.h"
#include "platform.h"
#include <QApplication>
#include <QCommandLineParser>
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

struct Keyboard {
  const QString message;
  const int holdMs;
  static constexpr int gapMs = 20;
  bool down = false;

#ifdef Q_OS_WIN
  bool start() { return true; }
  void stop() {}

  bool send(int index, uint32_t, bool pressed) {
    // Unicode input avoids guessing physical keys on different layouts.
    INPUT event{};
    event.type = INPUT_KEYBOARD;
    event.ki.wScan = message.at(index).unicode();
    event.ki.dwFlags = KEYEVENTF_UNICODE | (pressed ? 0 : KEYEVENTF_KEYUP);
    return SendInput(1, &event, sizeof(INPUT)) == 1;
  }
#else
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
    if (!device)
      return;
    zwp_virtual_keyboard_v1_destroy(device);
    device = nullptr;
    // Cancellation can exit the event loop before Qt flushes the release.
    wl_display_flush(
        qApp->nativeInterface<QNativeInterface::QWaylandApplication>()
            ->display());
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

  bool send(int index, uint32_t time, bool pressed) {
    zwp_virtual_keyboard_v1_key(device, time, keys.at(index),
                                pressed ? WL_KEYBOARD_KEY_STATE_PRESSED
                                        : WL_KEYBOARD_KEY_STATE_RELEASED);
    return true;
  }
#endif

  // Keep the index on the current letter until its release succeeds.
  bool advance(int &index, qint64 ms) {
    if (!send(index, ms, !down))
      return false;
    down = !down;
    if (!down)
      ++index;
    return true;
  }

  void cancel(int &index, const QElapsedTimer &elapsed) {
    if (down && !advance(index, elapsed.elapsed()))
      qWarning("Could not release the held key");
    stop();
  }
};

// The Stats API cannot tell us whether chat is open. Require a manual
// shortcut, never send Enter, and exit after a single attempt.
int gameTest(QApplication &app, Keyboard &keyboard) {
  Focus::Gate gate;
  QTimer step;
  step.setTimerType(Qt::PreciseTimer);
  QElapsedTimer elapsed;
  int sent = 0;
  QObject owner;
  Bindings keys{};
  keys[0] = {"console", "Run the one-shot chat test", "F8"};
  auto enable = registerKeys(owner, keys, [&](int action) {
    if (action != 1 || !gate.active || step.isActive())
      return;
    if (!keyboard.start()) {
      qCritical("Could not create the virtual keyboard");
      app.exit(1);
      return;
    }
    qInfo().noquote() << "F8 received. Testing" << keyboard.message;
    elapsed.start();
    step.start(250); // Let the user release F8 before typing.
  });
  if (!enable)
    return 1;
  gate.changed = [&](bool active) {
    if (!active && step.isActive()) {
      step.stop();
      keyboard.cancel(sent, elapsed);
      qWarning("Stopped · Rocket League lost focus");
      app.exit(1);
    }
    enable(active);
  };
  QObject::connect(&step, &QTimer::timeout, &owner, [&] {
    if (sent == keyboard.message.size()) {
      step.stop();
      qInfo("Requested %d characters. Check chat and press Esc to discard.",
            sent);
      app.quit();
      return;
    }
    const auto ms = elapsed.elapsed();
    const auto letter = keyboard.message.at(sent);
    if (!gate.active || !keyboard.advance(sent, ms)) {
      qWarning("Stopped · Game focus or input unavailable");
      app.exit(1);
      return;
    }
    step.start(keyboard.down ? keyboard.holdMs : Keyboard::gapMs);
    qInfo().noquote() << (letter.isSpace() ? QStringLiteral("Space")
                                           : QString(letter))
                      << (keyboard.down ? "down" : "up") << ms << "ms";
  });
  QTimer::singleShot(60000, &owner, [&] {
    qWarning("Test timed out");
    app.exit(1);
  });
  qInfo("Open Rocket League chat manually and press F8 within 60 seconds. No "
        "Enter key will be sent.");
  Focus::watch(owner, gate);
  const int result = app.exec();
  keyboard.cancel(sent, elapsed);
  return result;
}
} // namespace

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QCommandLineParser parser;
  parser.addHelpOption();
  parser.addOption(
      {"game", "Test gg once in manually opened Rocket League chat."});
  parser.addOption({"phrase", "Use the fixed sample “good luck have fun”."});
  parser.addOption(
      {"hold", "Key hold in milliseconds (20, 30 or 40). The gap is 20 ms.",
       "ms", "20"});
  parser.process(app);
  const bool game = parser.isSet("game");
  const int hold = parser.value("hold").toInt();
  if (hold != 20 && hold != 30 && hold != 40) {
    qCritical("Use --hold 20, 30 or 40.");
    return 1;
  }
  const QString text = parser.isSet("phrase")
                           ? QStringLiteral("good luck have fun")
                           : (game ? QStringLiteral("gg") : sample);
  Keyboard keyboard{text, hold};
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
  timer.setTimerType(Qt::PreciseTimer);
  QElapsedTimer elapsed;
  int sent = 0;
  auto finish = [&](QString status) {
    timer.stop();
    keyboard.cancel(sent, elapsed);
    elapsed.invalidate();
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
    if (!keyboard.down && field.text() != message.left(sent))
      return finish("Stopped · Unexpected input or missing character");
    if (sent == message.size())
      return finish(QString("Passed · %1 characters in %2 ms")
                        .arg(sent)
                        .arg(elapsed.elapsed()));
    if (!keyboard.advance(sent, elapsed.elapsed()))
      return finish("Stopped · Keyboard input failed");
    timer.start(keyboard.down ? keyboard.holdMs : Keyboard::gapMs);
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
  const int code = app.exec();
  keyboard.cancel(sent, elapsed);
  return code;
}
