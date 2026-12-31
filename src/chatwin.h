#pragma once
#include <windows.h>

// Use real virtual keys for the game's chat binding and Enter. Text uses
// Unicode so its spelling doesn't depend on the Windows keyboard layout.
inline bool sendChatKey(wchar_t character, bool control, bool pressed) {
  INPUT event{};
  event.type = INPUT_KEYBOARD;
  if (control)
    event.ki.wVk = character == L'\r' ? VK_RETURN : character - L'a' + L'A';
  else {
    event.ki.wScan = character;
    event.ki.dwFlags = KEYEVENTF_UNICODE;
  }
  if (!pressed)
    event.ki.dwFlags |= KEYEVENTF_KEYUP;
  return SendInput(1, &event, sizeof(INPUT)) == 1;
}
