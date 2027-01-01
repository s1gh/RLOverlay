# Package and publish a plugin

[RLOverlay](../../README.md) · [First widget](getting-started.md) · [Manifest](manifest.md) · [App releases](../releases.md)

A single `.rlplugin` works on Windows and Linux. It contains Lua, the manifest, styles and SVG artwork. Installed packages cannot send Stats API commands. Plugins run inside RLOverlay, so install only code you trust.

## Try a local package

From the repository root on Windows, pack the starter example.

```powershell
.\build-msvc\Release\rloverlay.exe --pack-plugin examples/starter
```

On Linux, use `./build/rloverlay --pack-plugin examples/starter`. The packer runs the offline validator, then writes `starter.rlplugin` in the working directory. You can set a different output with `--output path/to/starter.rlplugin`.

1. Launch RLOverlay normally or use the standalone demo.
2. Open **Settings → Plugins → Install from file**, pick the package and confirm the plugin ID and version.
3. Select **Shot Race**. Enable it if needed and choose its visibility. Save a layout or setting to test that an update preserves it.
4. Change the example version to `1.0.1`, repack and install again. The active widget reloads. An equal or older version is rejected.

For a non-interactive install of a trusted file, close any running copy and run `rloverlay --install-plugin starter.rlplugin`. This command authorizes the Lua code to run. Use the path to the executable on your platform.

The default package store is Qt's per-user local data directory plus `plugins/`, typically `%LOCALAPPDATA%\rloverlay\plugins` or `~/.local/share/rloverlay/plugins`. It stores the package itself. The loader validates and extracts it to a fresh temporary directory on each launch. **Remove** keeps preferences and data. **Revert** removes a packaged update of an official widget and leaves the bundled copy available to enable.

A custom `--plugins` directory and developer mode isolate source projects from installed packages. A custom `--layout-file` also isolates tests from the real store. Use `--plugin-store PATH` alongside it for installation tests.

## Prepare your widget

Use a permanent ID that matches the directory name. In `plugin.json`, include these fields alongside the [layout and other widget settings](manifest.md).

```json
{
  "id": "boost-tracker",
  "version": "1.0.0",
  "api": 1
}
```

- Use a lowercase letter followed by up to 47 lowercase letters, digits, underscores or hyphens. Avoid reserved names and collisions with existing widgets.
- Increase the numeric `X.Y.Z` version for every release. The API field identifies the required host API. Current packages use API 1.
- Include `plugin.json`, `main.lua`, `style.qss`, optional SVGs and optionally `LICENSE` or `LICENSE.txt`. Use relative paths inside the plugin or the built-in platform resources.
- Use the built-in packer. It emits a deterministic ZIP with stored entries, a maximum of 128 files and a total limit of 8 MiB. Ordinary ZIP tools can inspect it. Repacking with a general-purpose utility changes the format and will fail validation.

## Submit a community release

1. Publish the source in a public GitHub repository. Create a release tagged `v1.0.0` for version `1.0.0`. Attach the exact `boost-tracker.rlplugin` produced by RLOverlay.
2. Generate the registry entry from the uploaded file. Replace `owner/repo` with your GitHub repository.

```sh
python tools/registry.py --package boost-tracker.rlplugin --repository owner/repo
```

3. Add the resulting object to the `plugins` array in [registry/plugins.json](../../registry/plugins.json). For an update, replace the existing entry for the same ID. Run `python tools/registry.py --fetch`.
4. Submit a pull request with the source tag, changelog and validation results. Once reviewed and merged, users can find the plugin in **Settings → Updates**. The registry is independent of the release cycle of the overlay.

## Publish a bundled widget

Before tagging, commit one to three short, player-facing bullets in `docs/changelog/plugin-velocity-v1.0.1.md`, replacing the example tag with the exact release tag. Start each bullet with `- `. GitHub Actions reads the file from the tagged commit. When using the Releases UI, paste the same notes into the description.

For example, change the `velocity` manifest version to `1.0.1` and merge that change. Tag that commit with `plugin-velocity-v1.0.1`. Push that tag to run the widget build.

```sh
git tag plugin-velocity-v1.0.1
git push origin plugin-velocity-v1.0.1
```

If publishing an existing tag through GitHub’s Releases UI, mark the plugin as a prerelease. The workflow verifies the SHA-256 digest of the latest stable Linux archive and uses its packer to validate the widget. If a widget needs a newer host, release that app version first. The workflow checks the widget version, then uploads `velocity.rlplugin` and `entry.json` as a GitHub prerelease. This keeps the application update channel separate.

The official repository then checks both asset digests and opens a pull request against `main` from `registry/plugin-velocity-v1.0.1`. Approve the workflow run if GitHub prompts you. Review the package and merge the registry change to make the update available. The launcher checks the approved version against its GitHub Release before offering it.

Under **Settings → Actions → General → Workflow permissions**, enable **Allow GitHub Actions to create and approve pull requests**. The workflow only creates the proposal. A maintainer reviews and merges it. If PR creation was blocked, correct the setting and rerun the failed job. Reruns leave existing proposals, including closed ones, alone. Reopen a closed PR manually if needed. When publishing several new IDs, merge each registry addition before pushing the next tag to avoid conflicting edits.

Only the official repository may publish registry updates for bundled IDs. The installed override wins while newer. A later app release with an equal or newer bundled widget uses the shipped version. Manual file installs cannot replace a bundled widget.

## Review checklist

Enable a GitHub ruleset requiring pull requests and code-owner approval for main. [CODEOWNERS](../../.github/CODEOWNERS) requests review. It cannot enforce approval alone.

- Check ID ownership, version progression, source changes, licensing, assets, command usage and any data the Lua stores.
- Rebuild the tagged source from a clean checkout with matching line endings. Compare its SHA-256 against the proposed entry and the exact release asset.
- Review Lua and styles before running anything. The automated registry check inspects package metadata and the hash without running downloaded Lua. The validator and installers execute plugin code.
- Try the widget offline, install it, update a previous version, and verify settings, live reload and removal. A damaged archive or failed load should leave the working version intact.
- Never replace published assets in place. To withdraw an entry, remove it from the registry. This stops future offers and leaves existing installations under user control.
