# Publish a release

[Contributing](contributing.md) · [Workflow](../.github/workflows/release.yml) · [Release a widget](plugins/distribution.md#publish-a-bundled-widget)

## Publish from a version tag

1. Set the three-part version in [CMakeLists.txt](../CMakeLists.txt). Add one to three player-facing bullets to `docs/changelog/vX.Y.Z.md`. Each must start with `- `.
2. Push to `main`. Check the platform tests, registry and packages for that commit.
3. **Pushing the tag publishes a public release.** Replace the example version and commit below with the tested values.

```sh
git tag vX.Y.Z COMMIT_SHA
git push origin refs/tags/vX.Y.Z
```

Verify the five downloads and `SHA256SUMS`. If publication fails, inspect the assets and rerun the failed job on the same tag. Keep published files immutable. Ship corrections under a new version.

## What CI runs

- Server-only pushes skip desktop CI. Registry-only changes run planning and registry checks. Plugin-only changes validate affected widgets with the stable packer.
- Full builds test Windows, Arch and Debian. Fresh jobs exercise the Windows ZIP and installer, the Arch package and the Debian archive and AppImage.
- Tag builds reuse successful artifacts from the exact main commit or rebuild missing artifacts. A failed check blocks publication. Existing complete releases are left intact. Partial uploads require review.

## Local packaging

On Windows, install Inno Setup 6 and complete the [MSVC build](build.md#windows-with-visual-studio-2022). Run the following from the project root. Add `-ZipOnly` if Inno Setup is unavailable.

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\packaging\windows.ps1
```

Find the results in `build-msvc\packages`. The script stages the release and runs a smoke test from a separate working directory. For Linux, build Release in `build/` and use the environment matching the target in the [workflow](../.github/workflows/release.yml).

- On Arch run `bash packaging/linux.sh arch` as a regular user. The PKGBUILD consumes the staged tree.
- For the AppImage and archive run `bash packaging/linux.sh portable` in the Debian 13 build environment. CI builds libportal 0.11 from a pinned commit for the global shortcuts API. The script checks the official Type 2 runtime against its published SHA-256, assembles the AppImage and tests it in extract-and-run mode.

All Linux files go to `build/packages/`. Mark the AppImage executable again after downloading a workflow artifact.

## Before shipping

Test a fresh install, a second install over the first, a plugin update with non-default settings, uninstall and reinstall. Check Stats API reconnect, overlay focus and keyboard shortcuts in a live game. Try the mounted AppImage and Linux archive on both Wayland and X11, including a machine without system Qt development packages. Check redistribution terms for bundled dependencies before publishing binaries.
