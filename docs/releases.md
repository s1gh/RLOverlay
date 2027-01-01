# Install RLOverlay

[Download the latest release](https://github.com/s1gh/RLOverlay/releases/latest) · [Connect Rocket League](setup.md)

Choose **one** file under **Assets**. The source archives are for developers.

## Windows

Run `RLOverlay-Setup-x64.exe`, then open **RLOverlay** from the Start menu. The installer is unsigned. Download it from the project’s GitHub release page.

For a portable copy, extract `RLOverlay-Windows-x64.zip` and run `rloverlay.exe` inside the folder. Keep the other files beside it.

## Linux

### Run the AppImage

Download `RLOverlay-x86_64.AppImage`. Open a terminal in the download folder and run

```sh
chmod +x RLOverlay-x86_64.AppImage
./RLOverlay-x86_64.AppImage
```

If FUSE is missing, use `./RLOverlay-x86_64.AppImage --appimage-extract-and-run`.

### Other Linux packages

- **Arch Linux** — install the downloaded package with `sudo pacman -U ./rloverlay-X.Y.Z-1-x86_64.pkg.tar.zst`. Replace `X.Y.Z` with the release version.
- **Archive** — extract `RLOverlay-Linux-x86_64.tar.gz`, then run `./RLOverlay/rloverlay`.

Check [desktop support](overlay.md#game-focus) before installing. Older Linux systems may need a [local build](build.md#linux).

## First launch

Follow [Player setup](setup.md#player-setup). Closing the launcher leaves RLOverlay running in the tray. To stop it, choose **Exit RLOverlay** from the tray icon.

## Check for updates

Open **Updates → Check now** between games. Automatic checks run at launch and every 12 hours. Click **Update** to install a version.

- **Windows ZIP** users should download the new ZIP to stay portable. The updater opens the installer.
- **AppImage** keeps a backup beside the original. The Linux archive keeps the old folder.
- **Arch** asks you to approve the upgrade in a terminal. Use **Show download** if the terminal doesn’t open.

The updater checks GitHub’s SHA-256 digest. Plugin updates also require an approved [registry entry](../registry/plugins.json). Install local `.rlplugin` files only from authors you trust.

[Build and publish releases](publishing.md)
