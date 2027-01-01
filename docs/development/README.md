# Build and try

[RLOverlay](../../README.md) · [Roadmap](roadmap.md) · [Lua widgets](../plugins/getting-started.md) · [Tests](#tests) · [Publishing](#publishing)

For normal play, [download a release](../setup.md). To build a demo without Rocket League, choose [Visual Studio](#windows-with-visual-studio-2022), [MSYS2](#windows-with-msys2-ucrt64) or [Linux](#linux). Run commands from the repository root. Type `quit` in the demo console to exit.

## Windows with Visual Studio 2022

Install Desktop development with C++, C++ CMake tools for Windows, vcpkg, Git and Python 3. From PowerShell in the repository root, run

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1
```

The script uses the bundled CMake and vcpkg to install Qt and Lua, build x64 Release in `build-msvc`, run CTest and launch a standalone preview. The first run needs internet access and may spend a while compiling Qt. Enter `quit` in the overlay console before rebuilding. Append `-NoPreview` to stop after tests or `-Jobs 2` to limit the project build to two parallel jobs.

The x64 vcpkg build deploys Qt plugins and SQLite next to the executable. To start another preview without rebuilding, run this from the repository root.

```powershell
.\build-msvc\Release\rloverlay.exe --mode demo --preview --console
```

No `QT_PLUGIN_PATH` setting is needed. Keep the DLLs and Qt plugin directories next to the executable.

## Windows with MSYS2 UCRT64

Install [MSYS2](https://www.msys2.org/), open **MSYS2 UCRT64** and run `pacman -Syu`. If prompted to close the terminal, reopen UCRT64 and repeat the update. Install the build tools and libraries in that shell.

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,python,qt6-base,qt6-svg,qt6-websockets,lua54,zlib}
```

Change to the repository root (for example, `cd /c/Users/yourname/Desktop/RLOverlay`). Stay in UCRT64 so Windows can find the Qt and Lua DLLs. Use a fresh build directory when switching compilers.

```sh
export PYTHONUTF8=1
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_CHAT_PROBE=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/rloverlay.exe --mode demo --preview --console
```

The preview runs without Rocket League. After quitting the preview, run `./build/chat_tests.exe --input` separately to test native input in a dedicated test window. For live play, use borderless mode, run `./build/rloverlay.exe --console` and focus Rocket League.

## Linux

Install the development packages for your distribution.

- CMake 3.22+, Ninja, a C++23 compiler, Python 3, Lua 5.4 and zlib.
- Qt 6.5+ with Widgets, SVG, WebSockets, SQL, QSQLITE and Test.
- LayerShellQt and its Wayland integration, wayland-client, wayland-server, wayland-scanner, libxkbcommon, libportal 0.11+, XCB, xcb-present and xcb-keysyms.
- For KDE Plasma focus support, install Qt 6 KWayland before configuring CMake.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build
ctest --test-dir build --output-on-failure
./build/rloverlay --mode demo --preview --console
```

For native Wayland use `QT_QPA_PLATFORM=wayland ./build/rloverlay --mode demo --preview --console`. Wayland requires layer shell plus a supported focus source. GNOME Wayland is unsupported. On X11 use a compositing window manager. Surface stacking, focus return, click-through and VRR need verification on each desktop.

## Tests

After building, run `ctest --test-dir build --output-on-failure`. For Visual Studio, run `.\build.ps1 -NoPreview`. To focus on plugin changes, add `-R "sdk|api|preview"` to CTest.

[Manual game checks](../../tests/README.md) · [Performance benchmarks](../../tests/README.md#benchmarks) · [Bingo server tests](../../server/protocol.md#local-checks)

<details>
<summary>Test chat input without sending a message</summary>

```sh
cmake -S . -B build/chat-probe -G Ninja -DBUILD_CHAT_PROBE=ON -DBUILD_TESTING=OFF
cmake --build build/chat-probe --target rl-chat-probe
```

Run `rl-chat-probe` from the build folder, focus its test field and press **F8**. Keep focus there until typing stops. The probe never presses Enter. On Wayland, set `QT_QPA_PLATFORM=wayland` and `XKB_DEFAULT_LAYOUT` to your keyboard layout.

</details>

## Formatting

Run `python tools/format.py` to check tracked files. Use `--write` to apply fixes. Stage new files first.

<details>
<summary>Install pinned formatters on Linux</summary>

```sh
python3 -m venv build/format-ci
. build/format-ci/bin/activate
python -m pip install clang-format==23.1.8 ruff==0.17.7
npm install --prefix build/format-ci @johnnymorganz/stylua-bin@2.7.0 @biomejs/biome@2.6.10
export PATH="$PWD/build/format-ci/node_modules/.bin:$PATH"
python tools/format.py
```

</details>

## Publishing

<details>
<summary>Release the desktop app</summary>

[GitHub workflow](../../.github/workflows/release.yml)

### Desktop releases

Ordinary pushes and pull requests run lightweight checks. Changes to server code also run the .NET and WebSocket tests. Use **Actions → Build, test and package → Run workflow** for a full Windows and Linux build without publishing. A Core tag builds and tests the tagged sources before publishing. Publishing a release for an existing tag does not start a second build.

1. Set the version in [CMakeLists.txt](../../CMakeLists.txt). Add one to three bullets to `docs/changelog/vX.Y.Z.md`, each starting with `- `.
2. Push to `main` and check CI. **Pushing the version tag publishes a public release.** Replace the example version and commit with the tested values.

```sh
git tag vX.Y.Z COMMIT_SHA
git push origin refs/tags/vX.Y.Z
```

Verify all five downloads and `SHA256SUMS`. Rerun failed jobs against the same tag. Inspect partial uploads before retrying. Ship corrections under a new version.

For local packaging, run `.\packaging\windows.ps1` after the MSVC build with Inno Setup 6, or add `-ZipOnly`. Use `bash packaging/linux.sh arch` as a regular user on Arch or `bash packaging/linux.sh portable` in the Debian build environment. Test clean installs, upgrades, uninstall and reinstall.

</details>

## Community plugins

1. [Pack the widget](../plugins/getting-started.md#package-a-widget). Keep the ID stable and match the directory name. Use the packer’s output unchanged. Packages allow up to 128 files and 8 MiB.
2. Publish the source and attach the package to a GitHub release matching its version, such as `v1.0.0`.
3. Run `python tools/registry.py --package mywidget.rlplugin --repository owner/repo`. Add or replace the entry in [registry/plugins.json](../../registry/plugins.json) and run `python tools/registry.py --fetch`.
4. Submit a pull request with the source tag, changes and test results. Review the Lua, license and ID ownership before running it. Rebuild from the tag and compare the package digest with the release and registry.

## Bundled widgets

Only the official repository can publish updates for bundled IDs. Release any required host changes first.

1. Bump the manifest version and add one to three bullets to `docs/changelog/plugin-ID-vX.Y.Z.md`.
2. Tag the merged commit with `plugin-ID-vX.Y.Z` and push that tag. CI publishes a prerelease containing the package and `entry.json`.
3. CI verifies the tag, package and metadata digests, then updates the registry on main automatically. The workflow needs contents write access to main. If that write fails, fix the permission or conflict and rerun the failed job. Clients offer only newer versions.

The stable Linux packer validates plugin changes without compiling Core. Set the optional `minCore` manifest field to an X.Y.Z version when using newer host features. Release a compatible Core and packer before using this field. Earlier clients may still display the offer and reject the package at installation.

The first push adding `registry/initial.json` publishes the listed missing versions together. Their packages must match the pinned versions and have individual changelogs. Leave that file unchanged after initialization. Use plugin tags for subsequent releases. Prefer pushing a tag directly. If creating a plugin tag from GitHub's release form, select **Pre-release**.

Never overwrite published files. Removing a registry entry stops future offers and leaves existing installations intact.
