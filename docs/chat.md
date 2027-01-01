# Chat

[Controls](overlay.md) · [Player setup](setup.md)

Chat types a saved message into Rocket League and presses **Enter** to send it. It starts disabled and has no HUD widget.

1. Open **Plugins → Chat** and choose **All** or **Team** for each message.
2. Enter up to three messages, each on one line with at most 64 characters. Click **Enable**.
3. In **Shortcuts**, assign an unused function key to each message you want.
4. Test in a private bot match with chat closed. Focus the game and press your shortcut.

**Keep chat closed before using a shortcut.** RLOverlay can’t tell whether chat opened. A wrong key binding can trigger game controls or send unintended text. Check game rules before using macros online.

## Auto GG

[Select your account](setup.md#select-your-account), choose **All** or **Team** under **Auto GG**, then click **Done**. This sends `gg` once at match end when you played on a team. No shortcut is required. Choose **Off** to disable it.

## If nothing happens

- Check the Stats API connection and close any overlay panel.
- If you changed Rocket League’s chat keys, exit RLOverlay and set `allKey` and `teamKey` in `chat.json` to match the game’s single-letter bindings.
- On Windows, release modifiers and turn off Caps Lock. Characters requiring AltGr or dead keys are unsupported.
- On Wayland, the compositor needs virtual keyboard support. On X11, builds need `xcb-xtest` and `xkbcommon-x11`. Check the console for unsupported characters.

[Developer keyboard test](chat-probe.md)
