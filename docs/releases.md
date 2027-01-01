# Releases and updates

[RLOverlay](../README.md) · [Build from source](build.md) · [Publish a plugin](plugins/distribution.md)

## Install RLOverlay

Choose a package from [GitHub Releases](https://github.com/s1gh/RLOverlay/releases). Stable application releases use tags such as `v0.1.0`. A release marked as a plugin prerelease contains one widget.

| Platform | File | How to start |
| --- | --- | --- |
| Windows x64 | `RLOverlay-Setup-x64.exe` | Run the per-user installer and launch RLOverlay from the Start menu. The default location is `%LOCALAPPDATA%\Programs\RLOverlay`. |
| Windows x64 ZIP | `RLOverlay-Windows-x64.zip` | Extract the entire ZIP into a new directory, then run `rloverlay.exe`. |
| **Linux x86-64 (recommended)** | `RLOverlay-x86_64.AppImage` | Put the file in a folder you own, mark it executable and launch it. No installation is required. |
| Arch Linux x86-64 | `rloverlay-X.Y.Z-1-x86_64.pkg.tar.zst` | Use `sudo pacman -U ./rloverlay-X.Y.Z-1-x86_64.pkg.tar.zst`, substituting the downloaded filename. Launch it from the applications menu or run `rloverlay`. |
| Linux x86-64 archive | `RLOverlay-Linux-x86_64.tar.gz` | Run `tar -xzf RLOverlay-Linux-x86_64.tar.gz` in a new directory, then `./RLOverlay/rloverlay`. Use the launcher so Qt finds the included libraries. |

### Desktop launcher

Start **RLOverlay** on Windows or Linux. **Home** shows your Stats API
connection, enabled widgets, layout, animation profile and shortcuts.
Home and Settings share the same resizable window. Use the tabs to manage
plugins, layouts, shortcuts, player settings, saved data, appearance and
updates in the same window. Press **Esc** to return home. Click the port
on **Home** to [change the Stats API connection](setup.md#launcher-connection-status).
On both platforms, [Player setup](setup.md#player-setup) guides you through game configuration and account selection. Open the HUD editor in game.

Minimize or close the window to keep the overlay running in the notification
area. Click the RL icon or launch RLOverlay again to restore the window.
Right-click the icon for **Plugins**, **Updates** or **Exit RLOverlay**.
If the notification area is unavailable, minimize keeps the window on the
taskbar and closing it exits the app.

If you also build from source, look for **Local build** beside the version.
Launching a second copy restores the running one. To switch copies, choose
**Exit RLOverlay** first, then launch the installed app from the Start menu.

### Run the AppImage

```sh
chmod +x RLOverlay-x86_64.AppImage
./RLOverlay-x86_64.AppImage
```

If FUSE is unavailable, try `./RLOverlay-x86_64.AppImage --appimage-extract-and-run` or use the Linux archive. For in-place upgrades, keep the AppImage in a writable directory.

The AppImage and archive use the same Debian 13 build targeting recent glibc distributions. The bundle includes Qt, Wayland and X11 integration plugins, Lua and runtime libraries. It uses the host's glibc, Fontconfig, graphics drivers, desktop portals and compositor. An older distribution may need a [local build](build.md#linux). The [desktop limitations](overlay.md#game-focus) still apply.

[Configure the Stats API](setup.md) for live play. The six bundled widgets travel with the application. Per-user settings, history and [installed plugins](plugins/distribution.md) stay outside the installation directory, including for archive builds.

## Check for updates

Open **Settings → Updates**. Live sessions check GitHub shortly after launch and every 12 hours. The console announces new versions and the Updates tab shows a count. Turn off **Check automatically** to use manual checks only.

Pending updates appear first. Review the version change and open **Release notes** before updating. Under **Installed**, select **Show versions** to see each plugin’s installed version. **Available plugins** lists optional installs separately.

Open **Updates** in the launcher at any time, even before starting Rocket League. For a standalone check, close the running overlay and open **RLOverlay Updates** from the Windows Start menu, use the **Check for updates** desktop action on Linux, or run one of the commands below. This opens only the update window. It checks immediately without connecting to the game or registering shortcuts.

```powershell
.\build-msvc\Release\rloverlay.exe --updates
```

```sh
./RLOverlay-x86_64.AppImage --updates
```

Click **Update** next to an installed widget or use the app update button between games. A click starts the download, verification and installation. Automatic checks never install anything.

- **AppImage** replaces the running file atomically, keeps a `.previous-*` backup next to it and restarts. If the new process cannot start, the launcher restores the previous file. If the new app exits after starting, use the backup to roll back manually.
- **Windows** runs the per-user installer and relaunches the app. ZIP builds open the setup wizard. To stay portable, download the ZIP from **Release notes**.
- **Arch** hands off to an interactive terminal with `sudo pacman -U`. This requires `xdg-terminal-exec`, a configured terminal and sudo. Approve the upgrade there, then relaunch. If the terminal cannot start, use **Show download** to find the file for manual installation.
- **Linux archive** extracts to a new sibling directory when possible and asks for a writable location otherwise. It starts the new copy and keeps the old directory intact.
- **Plugins** update independently and preserve settings. New installs require confirmation. The registry must approve each version. For available updates, the launcher also checks the tagged GitHub Release and its asset digest against the registry before offering the package.

The app uses GitHub's public latest release endpoint and the reviewed [registry](../registry/plugins.json) on the main branch. Downloads must match the advertised SHA-256 digest. If a release has no digest, the in-app installer refuses it. The trust boundary is GitHub and the repository maintainers. These checks do not provide an independent publisher signature. The current Windows installer is unsigned.

## Build and publish

[GitHub Actions](../.github/workflows/release.yml) chooses checks based on what changed.

- Registry-only pushes and pull requests run the release planner and registry checks.
- Changes confined to bundled plugins, their release notes and the registry validate the affected widgets with the latest stable Linux packer. Plugin tags use the same packer and upload only the tagged widget and its registry entry.
- Pushes that change only `server/**` skip the desktop build.
- Mixed changes involving desktop code, tests or build scripts run the full build. Manual runs and unknown change sets also use the full build.

The full build tests on Windows Server 2022 and in Arch Linux and Debian 13 containers. It runs plugin installation tests against all five packages and checks Windows uninstall. Ordinary builds upload artifacts to the run page.

Pushing a release tag creates a GitHub Release. Publishing an existing tag through the Releases UI also triggers the workflow. Use a stable release for a core tag and a prerelease for a plugin tag. The workflow leaves complete releases alone and stops if only some expected assets are present. The release job has write permission and runs after the required build and registry checks succeed.

Windows CI downloads the prebuilt Qt 6.9.1 MSVC kit and uses vcpkg for Lua, SQLite and zlib. The job saves the native dependency cache before compiling the application. Local `build.ps1` builds still use vcpkg for Qt. On both platforms the workflow checks packaging after a successful compile even when a test fails. Any failed check blocks publication.

Three fresh jobs download the packaged artifacts. Windows tests the ZIP, installs the application twice in place, uninstalls it and reinstalls it. Arch installs the package with its declared dependencies. Debian tests the archive and extracted AppImage without system Qt. Each package must load all six bundled widgets, preserve a disabled plugin and its visibility settings through an upgrade, reject older and damaged packages, and render the standalone updater. These checks run offscreen. They do not require an existing GitHub release.

### Publish from a version tag

Before tagging, commit one to three short, player-facing bullets in `docs/changelog/v0.1.7.md`, replacing the example tag with the exact release tag. Start each bullet with `- `. GitHub Actions reads the file from the tagged commit. When using the Releases UI, paste the same notes into the description.

Set the three-part application version in [CMakeLists.txt](../CMakeLists.txt) and push the change to `main`. A normal push builds and tests the packages without publishing a release. Plugin versions are independent.

**Pushing a version tag publishes a public release.** Tag the exact commit you want to ship. For example, if the current commit is the tested source for version 0.1.0, run

```sh
git tag v0.1.0 HEAD
git push origin refs/tags/v0.1.0
```

GitHub Actions waits for any active `main` push build of that commit and verifies the platform tests, package checks and registry job. A failed build blocks publication. Missing or expired artifacts trigger a fresh build from the tag. Pull request artifacts are never used.

The publish job verifies that the remote tag still points to the tested commit. If publication fails, inspect the run and release assets before retrying. Rerun the failed job for the same tag without moving it.

The workflow rejects mismatched versions and publishes five packages and `SHA256SUMS`. Keep release assets immutable. Use a new version to correct a shipped release. Protect release tags and require code-owner review for changes to the workflow and registry. [Widget release tags](plugins/distribution.md#publish-a-bundled-widget) follow a separate path.

### Local packaging

On Windows, install Inno Setup 6 and complete the [MSVC build](build.md#windows-with-visual-studio-2022). Run the following from the project root. Add `-ZipOnly` if Inno Setup is unavailable.

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\packaging\windows.ps1
```

Find the results in `build-msvc\packages`. The script stages the release and runs a smoke test from a separate working directory. For Linux, build Release in `build/` and use the environment matching the target in the [workflow](../.github/workflows/release.yml).

- On Arch run `bash packaging/linux.sh arch` as a regular user. The PKGBUILD consumes the staged tree.
- For the AppImage and archive run `bash packaging/linux.sh portable` in the Debian 13 build environment. CI builds libportal 0.11 from a pinned commit for the global shortcuts API. The script checks the official Type 2 runtime against its published SHA-256, assembles the AppImage and tests it in extract-and-run mode.

All Linux files go to `build/packages/`. Mark the AppImage executable again after downloading a workflow artifact.

### Before shipping

Test a fresh install, a second install over the first, a plugin update with non-default settings, uninstall and reinstall. Check Stats API reconnect, overlay focus and keyboard shortcuts in a live game. Try the mounted AppImage and Linux archive on both Wayland and X11, including a machine without system Qt development packages. Check redistribution terms for bundled dependencies before publishing binaries.
