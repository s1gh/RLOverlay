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
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#ifdef HAVE_XTEST
#include <xcb/xcb_keysyms.h>
#include <xcb/xtest.h>
#endif
#endif

struct ChatKeyboard {
  const QString message;
  const int holdMs;
  static constexpr int gapMs = 20;
  const bool chat = false;
  bool down = false;

#ifdef Q_OS_WIN
  HWND target = nullptr;
  bool prepare() { return true; }
  bool start() {
    target = GetForegroundWindow();
    return target != nullptr;
  }
  void stop() {}

  bool send(int index, bool pressed) {
    if (pressed && GetForegroundWindow() != target)
      return false;
    return sendChatKey(message.at(index).unicode(),
                       chat && (index == 0 || index == message.size() - 1),
                       pressed);
  }
#else
  zwp_virtual_keyboard_manager_v1 *manager = nullptr;
  zwp_virtual_keyboard_v1 *device = nullptr;
  QList<uint32_t> keys;
  QByteArray keymap;
  uint32_t shiftMask = 0;

#ifdef HAVE_XTEST
  xcb_connection_t *x11 = nullptr;
  xcb_keycode_t shift = 0;
  bool prepareX11() {
    auto *native = qApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!native || qEnvironmentVariableIsSet("WAYLAND_DISPLAY"))
      return false;
    x11 = native->connection();
    auto *extension = xcb_get_extension_data(x11, &xcb_test_id);
    if (!extension || !extension->present)
      return false;
    auto *symbols = xcb_key_symbols_alloc(x11);
    if (!symbols)
      return false;
    auto *shifts = xcb_key_symbols_get_keycode(symbols, XKB_KEY_Shift_L);
    if (shifts)
      shift = *shifts;
    free(shifts);
    for (auto c : message) {
      const xcb_keysym_t sym = c == '\r' ? XKB_KEY_Return : c.unicode();
      auto *codes = xcb_key_symbols_get_keycode(symbols, sym);
      if (codes && *codes && (!c.isUpper() || shift) &&
          xcb_key_symbols_get_keysym(symbols, *codes, c.isUpper() ? 1 : 0) ==
              sym)
        keys.append(*codes);
      free(codes);
    }
    xcb_key_symbols_free(symbols);
    return keys.size() == message.size();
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
    const auto shiftIndex = xkb_keymap_mod_get_index(map, XKB_MOD_NAME_SHIFT);
    if (shiftIndex < 32)
      shiftMask = 1u << shiftIndex;
    // Uppercase letters use the Shift level of the virtual layout. XKB codes
    // start eight positions above Wayland's evdev codes.
    for (auto letter : message) {
      if (letter.isUpper() && !shiftMask)
        break;
      for (auto code = xkb_keymap_min_keycode(map);
           code <= xkb_keymap_max_keycode(map); ++code) {
        const xkb_keysym_t *symbols;
        if (xkb_keymap_key_get_syms_by_level(
                map, code, 0, letter.isUpper() ? 1 : 0, &symbols) == 1 &&
            (letter == '\r'
                 ? *symbols == XKB_KEY_Return
                 : xkb_keysym_to_utf32(*symbols) == letter.unicode())) {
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
    const bool upper = message.at(index).isUpper();
#ifdef HAVE_XTEST
    if (x11) {
      auto key = [this](xcb_keycode_t code, bool press) {
        xcb_test_fake_input(x11, press ? XCB_KEY_PRESS : XCB_KEY_RELEASE, code,
                            XCB_CURRENT_TIME, XCB_NONE, 0, 0, 0);
      };
      // Pair Shift with this letter so cancellation releases both keys.
      if (upper && pressed)
        key(shift, true);
      key(keys.at(index), pressed);
      if (upper && !pressed)
        key(shift, false);
      return xcb_flush(x11) > 0;
    }
#endif
    // Keep timestamps monotonic across separate shortcut activations.
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now);
    if (upper && pressed)
      zwp_virtual_keyboard_v1_modifiers(device, shiftMask, 0, 0, 0);
    zwp_virtual_keyboard_v1_key(device, uint32_t(ms.count()), keys.at(index),
                                pressed ? WL_KEYBOARD_KEY_STATE_PRESSED
                                        : WL_KEYBOARD_KEY_STATE_RELEASED);
    if (upper && !pressed)
      zwp_virtual_keyboard_v1_modifiers(device, 0, 0, 0, 0);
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
