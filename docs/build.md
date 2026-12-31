# Build and try

[RLOverlay](../README.md) · [Install, package and update](releases.md)

Use CMake 3.22+, Ninja, a C++23 compiler, Qt 6.5+ Widgets, SVG, WebSockets, SQL and the QSQLITE driver, Lua 5.4 and zlib development files, and Qt Test and Python 3 for tests. Linux also needs LayerShellQt and its Wayland shell integration, XCB, xcb-present, xcb-keysyms, wayland-client, wayland-scanner, libxkbcommon and libportal 0.11 or later for global shortcuts. Install the optional Qt 6 KWayland development package before configuring CMake for KDE Plasma focus support. Tests also use wayland-server. On Windows point CMake at Qt and Lua through your toolchain or CMAKE_PREFIX_PATH.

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

Run these commands from the repository root. Build trees use the source plugin directory. Installed copies find bundled plugins relative to the executable.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build
ctest --test-dir build --output-on-failure
./build/rloverlay --mode demo --console
```

For native Wayland use `QT_QPA_PLATFORM=wayland ./build/rloverlay --mode demo`. Wayland requires layer shell plus a supported focus source. GNOME Wayland is unsupported. On X11 use a compositing window manager. Surface stacking, focus return, click-through and VRR need verification on each desktop.
