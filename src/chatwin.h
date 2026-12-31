#pragma once
#include <windows.h>

struct ChatScanKey {
  WORD scan = 0;
  WORD shift = 0;
};

inline ChatScanKey chatBindingScan(WORD vk, HKL layout) {
  const UINT scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, layout);
  if (!scan || scan > 0xff)
    return {};
  return {WORD(scan), 0};
}

// Resolve printable text on the game's layout. Never synthesize
// Ctrl/Alt shortcuts, dead-key sequences or Enter for a text character.
inline ChatScanKey chatTextScan(wchar_t character, HKL layout) {
  if (character < L' ' || !layout)
    return {};
  const SHORT key = VkKeyScanExW(character, layout);
  if (key == -1 || HIBYTE(key) > 1 || LOBYTE(key) == VK_RETURN)
    return {};
  auto result = chatBindingScan(LOBYTE(key), layout);
  BYTE state[256]{};
  if (HIBYTE(key)) {
    result.shift = chatBindingScan(VK_LSHIFT, layout).scan;
    if (!result.shift)
      return {};
    state[VK_SHIFT] = 0x80;
  }
  // Check for a single exact character without changing dead-key state.
  constexpr UINT preserveState = 1u << 2;
  wchar_t text[4]{};
  if (!result.scan ||
      ToUnicodeEx(LOBYTE(key), result.scan, state, text, 4, preserveState,
                  layout) != 1 ||
      text[0] != character)
    return {};
  return result;
}

inline INPUT chatScanInput(WORD scan, bool pressed) {
  INPUT event{};
  event.type = INPUT_KEYBOARD;
  event.ki.wScan = scan;
  event.ki.dwFlags = KEYEVENTF_SCANCODE | (pressed ? 0 : KEYEVENTF_KEYUP);
  return event;
}

inline UINT chatScanEvents(ChatScanKey key, bool pressed, INPUT (&events)[2]) {
  UINT count = 0;
  if (key.shift && pressed)
    events[count++] = chatScanInput(key.shift, true);
  events[count++] = chatScanInput(key.scan, pressed);
  if (key.shift && !pressed)
    events[count++] = chatScanInput(key.shift, false);
  return count;
}

inline bool sendChatScan(ChatScanKey key, bool pressed) {
  INPUT events[2]{};
  const UINT count = chatScanEvents(key, pressed, events);
  const UINT sent = SendInput(count, events, sizeof(INPUT));
  if (sent == count)
    return true;
  if (sent == 1 && key.shift) {
    // A partial pair left Shift held. Undo it even if typing is cancelled.
    auto release = chatScanInput(key.shift, false);
    if (SendInput(1, &release, sizeof(INPUT)) == 1)
      return !pressed;
  }
  return false;
}

// Retain Unicode input for the standalone comparison probe.
inline bool sendChatUnicode(wchar_t character, bool pressed) {
  INPUT event{};
  event.type = INPUT_KEYBOARD;
  event.ki.wScan = character;
  event.ki.dwFlags = KEYEVENTF_UNICODE;
  if (!pressed)
    event.ki.dwFlags |= KEYEVENTF_KEYUP;
  return SendInput(1, &event, sizeof(INPUT)) == 1;
}
