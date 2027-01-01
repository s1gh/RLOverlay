# Test keyboard input

[Chat setup](chat.md) · [Build guide](build.md)

This test runs independently of the overlay and Rocket League. Windows uses Unicode keyboard input via `SendInput`. Linux uses the same keyboard backends as Chat.

Build on either platform with the project's dependencies installed.

```sh
cmake -S . -B build/chat-probe -G Ninja -DBUILD_CHAT_PROBE=ON -DBUILD_TESTING=OFF
cmake --build build/chat-probe --target rl-chat-probe
```

- Windows — run `.\build\chat-probe\rl-chat-probe.exe`.
- Wayland — run `QT_QPA_PLATFORM=wayland XKB_DEFAULT_LAYOUT=no ./build/chat-probe/rl-chat-probe`. Use `no` for Norwegian or another XKB layout such as `us`.

Focus the test field and press **F8**. The probe types “Amazing Save!” and checks the field after every character. It never presses Enter or uses the clipboard.

For a cancellation test, press **F8** again and switch to an empty workspace mid-phrase. The probe should report that focus changed. The desktop routes keys to the focused window, so a key already in flight can reach another application.

## One-shot game compatibility check

Close RLOverlay first because the test reuses its shortcut registration. In a private bot match, run the same probe command with `--game` appended. Focus Rocket League, open an empty chat field manually and tap **F8** within 60 seconds. The probe waits 250 ms after F8, types `gg` once and exits. Add `--phrase` to try `Good Luck, Have Fun!` instead. Both test modes hold each key for 20 ms by default, then wait 20 ms before the next press. Use `--hold 30` or `--hold 40` to test a longer press with the same gap. Check the field visually and press **Esc** to discard the draft.

On Windows, use `--game --scan` for `gg` or `--game --scan --phrase` for `Good Luck, Have Fun!`. The probe uses Rocket League's keyboard layout to select scan codes and press Shift as needed. Turn Caps Lock off and release any modifier keys before testing. Timing stays the same as the default Unicode test. This option only affects the probe.

The probe checks game focus. It cannot detect an open chat field or confirm delivery. Outside chat, the game may treat the letters as controls. This test does not establish permission to use macros in online play.
