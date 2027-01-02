#include "platform.h"
#include <QApplication>
#include <memory>
#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <windows.h>
#else
#include "waylandkeys.h"
#include <QSocketNotifier>
#include <xcb/xcb_keysyms.h>
#endif

#ifdef Q_OS_WIN
struct Keys : QObject, QAbstractNativeEventFilter {
  Bindings bindings;
  std::function<void(int)> action;
  QList<int> registered;

  bool nativeEventFilter(const QByteArray &, void *message,
                         qintptr *) override {
    auto *msg = static_cast<MSG *>(message);
    if (msg->message != WM_HOTKEY || !registered.contains(int(msg->wParam)))
      return false;
    action(int(msg->wParam));
    return true;
  }
  void enable(bool active) {
    for (int id : registered)
      UnregisterHotKey(nullptr, id);
    registered.clear();
    if (!active)
      return;
    QStringList failed;
    for (int i = 0; i < int(bindings.size()); ++i) {
      const auto &b = bindings[i];
      if (b.key.isEmpty())
        continue;
      UINT mods = MOD_NOREPEAT;
      if (b.modifiers & Binding::Ctrl)
        mods |= MOD_CONTROL;
      if (b.modifiers & Binding::Shift)
        mods |= MOD_SHIFT;
      if (b.modifiers & Binding::Alt)
        mods |= MOD_ALT;
      if (b.modifiers & Binding::Super)
        mods |= MOD_WIN;
      UINT key;
      if (b.key == "Bar") {
        const SHORT mapping = VkKeyScanW(L'|');
        if (mapping == -1) {
          failed << b.display();
          continue;
        }
        key = LOBYTE(mapping);
        if (HIBYTE(mapping) & 1)
          mods |= MOD_SHIFT;
        if (HIBYTE(mapping) & 2)
          mods |= MOD_CONTROL;
        if (HIBYTE(mapping) & 4)
          mods |= MOD_ALT;
      } else if (b.key == "Grave")
        key = VK_OEM_3;
      else if (b.key.size() == 1)
        key = b.key.front().unicode();
      else
        key = VK_F1 + b.key.mid(1).toInt() - 1;
      if (RegisterHotKey(nullptr, i + 1, mods, key))
        registered << i + 1;
      else
        failed << b.display();
    }
    const auto detail =
        failed.isEmpty()
            ? QString("Windows registered %1 shortcuts").arg(registered.size())
            : "Windows unavailable: " + failed.join(", ");
    shortcutStatus =
        ShortcutStatus::registration(detail, registered.size(), failed);
  }
  ~Keys() override {
    qApp->removeNativeEventFilter(this);
    enable(false);
  }
};
#endif

ShortcutSwitch registerKeys(QObject &owner, const Bindings &keys,
                            std::function<void(int)> action) {
#ifdef Q_OS_WIN
  auto *hook = new Keys;
  hook->setParent(&owner);
  hook->bindings = keys;
  hook->action = std::move(action);
  qApp->installNativeEventFilter(hook);
  return [hook](bool active) { hook->enable(active); };
#else
  if (QGuiApplication::platformName().startsWith("wayland"))
    return WaylandKeys::start(owner, keys, std::move(action));
  if (QGuiApplication::platformName() != "xcb")
    return {};
  int screen = 0;
  auto *c = xcb_connect(nullptr, &screen);
  if (xcb_connection_has_error(c)) {
    xcb_disconnect(c);
    return {};
  }
  auto roots = xcb_setup_roots_iterator(xcb_get_setup(c));
  while (screen-- > 0)
    xcb_screen_next(&roots);
  auto root = roots.data->root;
  auto *symbols = xcb_key_symbols_alloc(c);
  if (!symbols) {
    xcb_disconnect(c);
    return {};
  }
  // Match both keycode and modifiers so Ctrl+K and Alt+K can coexist.
  struct Grab {
    int code, mods, id;
  };
  QList<Grab> grabs;
  QStringList missing;
  int configured = 0;
  for (int i = 0; i < int(keys.size()); ++i) {
    const auto &b = keys[i];
    if (b.key.isEmpty())
      continue;
    ++configured;
    xcb_keysym_t symbol = b.key == "Bar"     ? '|'
                          : b.key == "Grave" ? '`'
                          : b.key.size() == 1
                              ? b.key.front().toLower().unicode()
                              : 0xffbe + b.key.mid(1).toInt() - 1;
    auto *codes = xcb_key_symbols_get_keycode(symbols, symbol);
    const auto before = grabs.size();
    if (codes) {
      for (auto *code = codes; *code; ++code) {
        int mods = b.modifiers;
        // Avoid grabbing unrelated base keys that produce | only via AltGr.
        if (b.key == "Bar" &&
            xcb_key_symbols_get_keysym(symbols, *code, 0) != symbol) {
          if (xcb_key_symbols_get_keysym(symbols, *code, 1) != symbol)
            continue;
          mods |= Binding::Shift;
        }
        grabs.append({*code, mods, i + 1});
      }
    }
    if (grabs.size() == before)
      missing << b.display();
    free(codes);
  }
  xcb_key_symbols_free(symbols);
  auto *watch = new QSocketNotifier(xcb_get_file_descriptor(c),
                                    QSocketNotifier::Read, &owner);
  QObject::connect(watch, &QObject::destroyed, [c] { xcb_disconnect(c); });
  // X11 only reports failed grabs. Keep requests asynchronous on focus changes.
  struct Requests {
    QMap<unsigned, QString> keys;
    QStringList failed;
  };
  auto requests = std::make_shared<Requests>();
  QObject::connect(watch, &QSocketNotifier::activated, watch, [=] {
    while (auto *event = xcb_poll_for_event(c)) {
      if (event->response_type == 0) {
        const auto key = requests->keys.value(event->full_sequence);
        if (!key.isEmpty() && !requests->failed.contains(key)) {
          requests->failed << key;
          shortcutStatus = ShortcutStatus::registration(
              "X11 unavailable: " + requests->failed.join(", "), configured,
              requests->failed);
        }
      }
      if (event->response_type == XCB_KEY_PRESS) {
        auto *press = reinterpret_cast<xcb_key_press_event_t *>(event);
        int mods =
            press->state & ~(XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2 | 0xff00);
        for (auto grab : grabs)
          if (grab.code == press->detail && grab.mods == mods)
            action(grab.id);
      }
      free(event);
    }
    if (xcb_connection_has_error(c)) {
      watch->setEnabled(false);
      shortcutStatus = ShortcutStatus{
          "X11 connection lost", "Shortcuts disconnected. Restart RLOverlay.",
          ShortcutStatus::Warning};
    }
  });
  return [=](bool active) {
    requests->keys.clear();
    requests->failed = missing;
    if (!active)
      xcb_ungrab_key(c, XCB_GRAB_ANY, root, XCB_MOD_MASK_ANY);
    else {
      for (auto grab : grabs)
        for (int locks : {0, 2, 16, 18}) {
          const auto request =
              xcb_grab_key(c, 0, root, grab.mods | locks, grab.code,
                           XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
          requests->keys.insert(request.sequence, keys[grab.id - 1].display());
        }
      if (!missing.isEmpty())
        shortcutStatus = ShortcutStatus::registration(
            "X11 missing keycodes: " + missing.join(", "), configured, missing);
      else
        shortcutStatus = ShortcutStatus{
            QString("X11 requested %1 shortcuts").arg(configured),
            configured == 1
                ? QString("1 shortcut configured")
                : QString("%1 shortcuts configured").arg(configured)};
    }
    xcb_flush(c);
  };
#endif
}
