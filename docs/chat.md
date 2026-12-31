# Chat

[RLOverlay](../README.md)

Chat is a built-in plugin available in live mode. It starts disabled and has no HUD widget. Lua plugins have no access to keyboard input.

1. Open **Settings → Plugins → Chat**. Choose **All** or **Team** beside each message.
2. Edit the three messages and click **Enable**. Each accepts up to 64 printable characters on one line. Capitalization is preserved.
3. Open **Shortcuts** and assign an unused function key to a message, or use `bind chat1 F8` in the console. All three start unbound. Use `bind chat1 off` to release a shortcut.
4. Test in a private bot match with chat closed. The macro waits 100 ms after the shortcut, opens chat, waits 100 ms after releasing the chat key, then types the phrase and **sends it with Enter**. The opening key and Enter are held for 80 ms each. Message text uses 5 ms key presses and 5 ms gaps.

**Auto GG** starts **Off**. Choose **All** or **Team** and press **Done** to send `gg` automatically. The three shortcut messages are independent of Auto GG. Switching tabs or plugins also saves your edits. No shortcut is needed. With your account selected, the plugin tries once at match end if you were on a team and the match has an ID. It skips spectators, saved replays and matches already over when you connect. Keep chat closed at match end. The game cannot tell the overlay whether you are already typing.

The plugin needs a connected Stats API and a focused match. It ignores overlapping requests and stops on focus loss or when an overlay panel opens. A key already in flight can reach another window. The API cannot confirm that chat opened. If the binding is wrong, chat is disabled or another field is open, input may trigger game controls or submit unintended text. Check the game's rules before using macros online.

Messages and channels are stored in `chat.json` beside the layout file. If you remapped chat in Rocket League, close the overlay and update `allKey` and `teamKey` in that file to match your single-letter bindings. Function keys are stored in `shortcuts.json`. Disabling the plugin releases its bindings and keeps the saved settings.

Windows uses `SendInput` scan codes with Rocket League's keyboard layout. Turn Caps Lock off and release modifier keys before triggering a message. Chat supports plain keys and Shift on Windows. Characters requiring AltGr or a dead key are unsupported.

Wayland needs a compositor exposing `zwp_virtual_keyboard_manager_v1`. Native X11 requires the `xcb-xtest` and `xkbcommon-x11` development packages at build time. Linux uses the first layout in the keyboard map and supports plain keys, Shift and AltGr. On Wayland, `XKB_DEFAULT_LAYOUT` overrides the compositor layout. If a character needs a compose sequence or is unavailable, Chat stops before opening the input and names the character in the console.

## Optional typing test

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

### One-shot game compatibility check

Close RLOverlay first because the test reuses its shortcut registration. In a private bot match, run the same probe command with `--game` appended. Focus Rocket League, open an empty chat field manually and tap **F8** within 60 seconds. The probe waits 250 ms after F8, types `gg` once and exits. Add `--phrase` to try `Good Luck, Have Fun!` instead. Both test modes hold each key for 20 ms by default, then wait 20 ms before the next press. Use `--hold 30` or `--hold 40` to test a longer press with the same gap. Check the field visually and press **Esc** to discard the draft.

On Windows, use `--game --scan` for `gg` or `--game --scan --phrase` for `Good Luck, Have Fun!`. The probe uses Rocket League's keyboard layout to select scan codes and press Shift as needed. Turn Caps Lock off and release any modifier keys before testing. Timing stays the same as the default Unicode test. This option only affects the probe.

The probe checks game focus. It cannot detect an open chat field or confirm delivery. Outside chat, the game may treat the letters as controls. This test does not establish permission to use macros in online play.
