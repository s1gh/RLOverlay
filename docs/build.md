# Build and try

[RLOverlay](../README.md) · [Install and update](releases.md)

For normal play, [download a release](releases.md). To build a demo without Rocket League, choose [Visual Studio](#windows-with-visual-studio-2022), [MSYS2](#windows-with-msys2-ucrt64) or [Linux](#linux). Run commands from the repository root. Type `quit` in the demo console to exit.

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
