# Contribute to RLOverlay

[Build](build.md) · [Manual tests](../BOT-TEST.md) · [Benchmarks](performance.md) · [Publish](publishing.md) · [Roadmap](../ROADMAP.md)

Run commands from the repository root. In Windows PowerShell with the Visual Studio build, use `.\build-msvc\Release\rloverlay.exe` wherever you see `./build/rloverlay`.

## Where to start in the host code

[main.cpp](../src/main.cpp) validates startup options and starts an [Overlay session](../src/overlay.cpp). [commands.cpp](../src/commands.cpp) handles console actions, suggestions and confirmations. [settings.cpp](../src/settings.cpp) builds the native controls when opened. [monitors.cpp](../src/monitors.cpp) handles monitor selection, resizing and hotplug.

To follow a packet from the game to a widget, start with `feed.receive` and `Overlay::send` in [overlay.cpp](../src/overlay.cpp).

1. [Feed](../src/feed.cpp) supplies live, recorded or simulated packets. [Api](../src/api.cpp) decodes each packet once. In the same file, `Profile` tracks the selected account and encounters.
2. [Events](../src/events.cpp) turns a packet into a batch of events. To add an event, update its name, payload, [Lua editor definition](../sdk/rloverlay.lua) and [event tests](../tests/events.cpp) together.
3. [Plugins](../src/plugins.cpp) manages loading, settings and storage. The [manifest reader](../src/manifest.cpp) checks settings and field names. Each [Plugin](../src/plugin.cpp) owns one Lua state. [Lua bindings](../src/luabindings.cpp) apply label updates and the [renderer](../src/widgetrenderer.cpp) handles resizing and artwork.
4. [Placement and presets](../src/layoutstore.cpp) supply the [editor](../src/layout.cpp). [Focus](../src/focus.h) controls when the HUD appears. Hidden widgets still receive their events.

[Metrics](../src/metrics.cpp) records optional timings. When a plugin reloads, its counters and delivery timings start over. Packet and dispatch timings cover the whole measurement period.

## Formatting

Run `python tools/format.py` to check tracked C/C++, Lua, Python and JSON files. Use `python tools/format.py --write` to apply the same rules, including Python import order. Stage new files first so Git lists them. The check skips local build output.

To install pinned formatter versions locally in an isolated environment on Linux, run these commands from the project root.

```sh
python3 -m venv build/format-ci
. build/format-ci/bin/activate
python -m pip install clang-format==23.1.8 ruff==0.17.7
npm install --prefix build/format-ci @johnnymorganz/stylua-bin@2.7.0 @biomejs/biome@2.6.10
export PATH="$PWD/build/format-ci/node_modules/.bin:$PATH"
python tools/format.py
```

## Repeatable tests

Windows developers can run `powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1 -NoPreview`. The `validate_plugins` test exercises the bundled plugins, examples and invalid inputs through the [command-line validator](plugins/getting-started.md#validate-a-plugin). [Developer scenarios](../src/scenarios.cpp) use the same [dispatch path](../src/dispatch.cpp) as live packets.

Use `ctest --test-dir build -R "sdk|api|preview" --output-on-failure` for a focused plugin check after building. The SDK test compares Lua function names, event names and raw subscriptions with the host, then exercises the starter and goal gap widgets in wide and portrait layouts. The API tests check command declarations. Run the `events` test for event payloads and `plugin` for layout validation.

```sh
QT_QPA_PLATFORM=offscreen ./build/rloverlay --preview --mode static --duration 500 --snapshot preview.png
./build/rloverlay --replay events.jsonl
```

Replay accepts one complete Stats API envelope per line and advances every 16 ms, independent of original timing. The smoke test generates synthetic packets and verifies duplicate suppression, reset, parse errors, script errors and runaway loop handling. Offscreen runs cannot measure desktop composition or gameplay latency.
