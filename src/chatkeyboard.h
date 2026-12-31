#pragma once
#include <QApplication>
#include <QDebug>
#include <chrono>
#ifdef Q_OS_WIN
#include "chatwin.h"
#else
#include "virtual-keyboard.h"
#include <QTemporaryFile>
#include <QtGui/qguiapplication_platform.h>
#include <linux/input-event-codes.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#ifdef HAVE_XTEST
#include <xcb/xtest.h>
#include <xkbcommon/xkbcommon-x11.h>
#endif
#endif

struct ChatKeyboard {
  const QString message;
  const int holdMs;
  static constexpr int gapMs = 20;
  const bool chat = false;
  bool down = false;
  QChar unsupported;

#ifdef Q_OS_WIN
  HWND target = nullptr;
  bool scanText = chat;
  HKL layout = nullptr;
  QList<ChatScanKey> scans;
  bool prepare() { return true; }
  bool resolve(HKL gameLayout) {
    layout = gameLayout;
    scans.clear();
    unsupported = {};
    if (!layout || (chat && (message.size() < 3 || !message.endsWith('\r'))))
      return false;
    for (int i = 0; i < message.size(); ++i) {
      const auto c = message.at(i);
      ChatScanKey key;
      if (chat && i == 0) {
        if (c < 'a' || c > 'z')
          return false;
        key = chatBindingScan(c.unicode() - 'a' + 'A', layout);
      } else if (chat && i == message.size() - 1) {
        key = chatBindingScan(VK_RETURN, layout);
      } else {
        key = chatTextScan(c.unicode(), layout);
      }
      if (!key.scan) {
        unsupported = c;
        scans.clear();
        return false;
      }
      scans.append(key);
    }
    return true;
  }
  bool start() {
    target = GetForegroundWindow();
    if (!scanText || !target)
      return target != nullptr;
    const DWORD thread = GetWindowThreadProcessId(target, nullptr);
    return thread && resolve(GetKeyboardLayout(thread));
  }
  void stop() {}

  bool send(int index, bool pressed) {
    if (pressed && GetForegroundWindow() != target)
      return false;
    if (scanText) {
      if (pressed) {
        const DWORD thread = GetWindowThreadProcessId(target, nullptr);
        if (!thread || GetKeyboardLayout(thread) != layout ||
            (GetKeyState(VK_CAPITAL) & 1) ||
            (GetAsyncKeyState(VK_CONTROL) & 0x8000) ||
            (GetAsyncKeyState(VK_MENU) & 0x8000) ||
            (GetAsyncKeyState(VK_SHIFT) & 0x8000) ||
            (GetAsyncKeyState(VK_LWIN) & 0x8000) ||
            (GetAsyncKeyState(VK_RWIN) & 0x8000))
          return false;
      }
      return sendChatScan(scans.at(index), pressed);
    }
    return sendChatUnicode(message.at(index).unicode(), pressed);
  }
#else
  zwp_virtual_keyboard_manager_v1 *manager = nullptr;
  zwp_virtual_keyboard_v1 *device = nullptr;
  struct Key {
    xkb_keycode_t code, modifier;
    xkb_mod_mask_t mask;
  };
  QList<Key> keys;
  QByteArray keymap;

  static QByteArray readKeymap(int fd, uint32_t size) {
    // Compositors can share the file offset between clients. Always read
    // from byte zero without moving the offset for the next reader.
    QByteArray data(size, Qt::Uninitialized);
    if (pread(fd, data.data(), size, 0) != size)
      return {};
    return data;
  }

  // Prefer plain keys, then Shift and AltGr. Never turn a message into
  // arbitrary key combinations or send a partial message.
  bool resolve(xkb_keymap *map) {
    auto *state = xkb_state_new(map);
    if (!state)
      return false;
    QHash<QChar, Key> available;
    const auto shift = xkb_keymap_key_by_name(map, "LFSH");
    const auto altGr = xkb_keymap_key_by_name(map, "RALT");
    for (auto modifier : {0u, shift, altGr}) {
      if (modifier == XKB_KEYCODE_INVALID ||
          (modifier == altGr && xkb_state_key_get_one_sym(state, modifier) !=
                                    XKB_KEY_ISO_Level3_Shift))
        continue;
      if (modifier)
        xkb_state_update_key(state, modifier, XKB_KEY_DOWN);
      const auto mask =
          xkb_state_serialize_mods(state, XKB_STATE_MODS_DEPRESSED);
      // Extended evdev codes include phone keys like NUMERIC_POUND.
      // XWayland can only deliver XKB keycodes up to 255.
      for (auto code = xkb_keymap_min_keycode(map);
           code <= 255 && code <= xkb_keymap_max_keycode(map); ++code) {
        const auto sym = xkb_state_key_get_one_sym(state, code);
        // Keypad parentheses have ordinary symbols, so the keysym range
        // alone would prefer these uncommon keys over Shift + a digit.
        if ((sym >= XKB_KEY_KP_Space && sym <= XKB_KEY_KP_Equal) ||
            code == KEY_KPLEFTPAREN + 8 || code == KEY_KPRIGHTPAREN + 8)
          continue;
        const auto value = xkb_keysym_to_utf32(sym);
        if (!value || value > 0xffff ||
            (value == '\r' && sym != XKB_KEY_Return))
          continue;
        const QChar c(static_cast<char16_t>(value));
        if (!available.contains(c))
          available.insert(c, {code, modifier, mask});
      }
      if (modifier)
        xkb_state_update_key(state, modifier, XKB_KEY_UP);
    }
    xkb_state_unref(state);
    for (auto c : message) {
      if (!available.contains(c)) {
        unsupported = c;
        return false;
      }
      keys.append(available.value(c));
    }
    return true;
  }

#ifdef HAVE_XTEST
  xcb_connection_t *x11 = nullptr;
  bool prepareX11() {
    auto *native = qApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!native || qEnvironmentVariableIsSet("WAYLAND_DISPLAY"))
      return false;
    x11 = native->connection();
    auto *extension = xcb_get_extension_data(x11, &xcb_test_id);
    if (!extension || !extension->present ||
        !xkb_x11_setup_xkb_extension(x11, 1, 0,
                                     XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS,
                                     nullptr, nullptr, nullptr, nullptr))
      return false;
    auto *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context)
      return false;
    auto *map = xkb_x11_keymap_new_from_device(
        context, x11, xkb_x11_get_core_keyboard_device_id(x11),
        XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!map)
      return false;
    const bool ok = resolve(map);
    xkb_keymap_unref(map);
    return ok;
  }
#endif
  ~ChatKeyboard() {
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

  bool prepare() {
#ifdef HAVE_XTEST
    if (qApp->platformName() == "xcb")
      return prepareX11();
#endif
    auto *wayland =
        qApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wayland)
      return false;
    auto *display = wayland->display();
    static const wl_registry_listener listener = {
        [](void *data, wl_registry *registry, uint32_t id, const char *name,
           uint32_t) {
          auto &self = *static_cast<ChatKeyboard *>(data);
          const auto *type = &zwp_virtual_keyboard_manager_v1_interface;
          if (!self.manager && QByteArrayView(name) == type->name)
            self.manager = static_cast<zwp_virtual_keyboard_manager_v1 *>(
                wl_registry_bind(registry, id, type, 1));
        },
        [](void *, wl_registry *, uint32_t) {}};
    auto *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, this);
    // Read the seat layout in the same round trip. Ignore input events.
    static const wl_keyboard_listener layout = {
        [](void *data, wl_keyboard *, uint32_t format, int fd, uint32_t size) {
          if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1)
            static_cast<ChatKeyboard *>(data)->keymap = readKeymap(fd, size);
          close(fd);
        },
        [](void *, wl_keyboard *, uint32_t, wl_surface *, wl_array *) {},
        [](void *, wl_keyboard *, uint32_t, wl_surface *) {},
        [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t) {},
        [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t,
           uint32_t) {},
        [](void *, wl_keyboard *, int32_t, int32_t) {}};
    auto *seat = wayland->seat();
    auto *keyboard = seat && !qEnvironmentVariableIsSet("XKB_DEFAULT_LAYOUT")
                         ? wl_seat_get_keyboard(seat)
                         : nullptr;
    if (keyboard)
      wl_keyboard_add_listener(keyboard, &layout, this);
    const int result = wl_display_roundtrip(display);
    if (keyboard) {
      if (wl_keyboard_get_version(keyboard) >=
          WL_KEYBOARD_RELEASE_SINCE_VERSION)
        wl_keyboard_release(keyboard);
      else
        wl_keyboard_destroy(keyboard);
    }
    wl_registry_destroy(registry);
    if (result < 0 || !manager || (keyboard && keymap.isEmpty()))
      return false;

    auto *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context)
      return false;
    auto *map = keymap.isEmpty()
                    ? xkb_keymap_new_from_names(context, nullptr,
                                                XKB_KEYMAP_COMPILE_NO_FLAGS)
                    : xkb_keymap_new_from_string(context, keymap.constData(),
                                                 XKB_KEYMAP_FORMAT_TEXT_V1,
                                                 XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!map)
      return false;
    if (!keymap.isEmpty()) {
      const bool ok = resolve(map);
      xkb_keymap_unref(map);
      return ok;
    }
    auto *text = resolve(map)
                     ? xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1)
                     : nullptr;
    xkb_keymap_unref(map);
    if (!text)
      return false;
    keymap = QByteArray(text);
    keymap.append('\0');
    free(text);
    return true;
  }

  bool start() {
#ifdef HAVE_XTEST
    if (x11)
      return true;
#endif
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

  bool send(int index, bool pressed) {
    const auto &key = keys.at(index);
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now);
    auto emitKey = [&](xkb_keycode_t code) {
#ifdef HAVE_XTEST
      if (x11) {
        xcb_test_fake_input(x11, pressed ? XCB_KEY_PRESS : XCB_KEY_RELEASE,
                            code, XCB_CURRENT_TIME, XCB_NONE, 0, 0, 0);
        return;
      }
#endif
      // Wayland uses evdev codes, eight below XKB keycodes.
      zwp_virtual_keyboard_v1_key(device, uint32_t(ms.count()), code - 8,
                                  pressed ? WL_KEYBOARD_KEY_STATE_PRESSED
                                          : WL_KEYBOARD_KEY_STATE_RELEASED);
    };
    // Games can track physical key events separately from Wayland modifiers.
    // Release in reverse order, including when focus loss cancels typing.
    if (key.modifier && pressed) {
      emitKey(key.modifier);
      if (device)
        zwp_virtual_keyboard_v1_modifiers(device, key.mask, 0, 0, 0);
    }
    emitKey(key.code);
    if (key.modifier && !pressed) {
      emitKey(key.modifier);
      if (device)
        zwp_virtual_keyboard_v1_modifiers(device, 0, 0, 0, 0);
    }
#ifdef HAVE_XTEST
    if (x11)
      return xcb_flush(x11) > 0;
#endif
    return true;
  }
#endif

  // Keep the index on the current letter until its release succeeds.
  bool advance(int &index) {
    if (!send(index, !down))
      return false;
    down = !down;
    if (!down)
      ++index;
    return true;
  }

  void cancel(int &index) {
    if (down && !advance(index))
      qWarning("Could not release the held key");
    stop();
  }
};
