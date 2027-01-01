"""Exercise the shipping CLI, plugin upgrades and standalone launcher."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

binary = Path(sys.argv[1]).resolve()
root = Path.cwd()
bundled = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else root / "plugins"
env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_FORCE_STDERR_LOGGING="1")


if os.name == "nt":
    env["QT_QPA_FONTDIR"] = str(Path(os.environ["WINDIR"]) / "Fonts")
    env.pop("QT_PLUGIN_PATH", None)


def run(*args, expect=0):
    result = subprocess.run([binary, *args], env=env, cwd=tmp, capture_output=True, timeout=8)
    assert result.returncode == expect, (args, result.stderr)


with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)
    expected = {p.parent.name for p in (root / "plugins").glob("*/plugin.json")}
    assert {p.parent.name for p in bundled.glob("*/plugin.json")} == expected, bundled
    for group in (root / "examples", bundled):
        for manifest in group.glob("*/plugin.json"):
            plugin = manifest.parent
            package = tmp / (plugin.name + ".rlplugin")
            run("--pack-plugin", plugin, "--output", package)
            with zipfile.ZipFile(package) as z:
                assert z.testzip() is None
                assert json.loads(z.read("plugin.json"))["id"] == plugin.name
                assert all(not x.startswith("/") for x in z.namelist())
                if plugin.name == "bingo":
                    assert z.read("overview.json") == (root / "plugins/bingo/overview.json").read_bytes()
    sample = tmp / "starter.rlplugin"
    output = subprocess.check_output(
        [sys.executable, root / "tools/registry.py", "--package", sample, "--repository", "demo/widgets"]
    )
    entry = json.loads(output)
    assert entry["sha256"] == hashlib.sha256(sample.read_bytes()).hexdigest()
    assert entry["version"] == json.loads((root / "examples/starter/plugin.json").read_bytes())["version"]
    settings = ["--plugin-store", tmp / "installed", "--layout-file", tmp / "layouts.json"]
    run("--install-plugin", sample, *settings)
    run("--install-plugin", sample, *settings, expect=2)
    run("--install-plugin", tmp / "session.rlplugin", *settings, expect=2)

    def active_plugins():
        report = tmp / "test.json"
        run("--mode", "static", "--preview", "--duration", "400", "--no-shortcuts",
            "--diagnostics", report, *settings)
        return json.loads(report.read_bytes())["plugins"]

    assert set(active_plugins()) == {"starter", "scoreboard"}
    stored = tmp / "installed" / sample.name
    assert sample.read_bytes() == stored.read_bytes()

    # Exercise an upgrade across separate launches with a real user override.
    prefs = tmp / "plugins-preview.json"
    config = {"installed": {"starter": {"enabled": False, "visibility": {"freeplay": True}}}}
    prefs.write_text(json.dumps(config))
    source = shutil.copytree(root / "examples/starter", tmp / "starter")
    manifest = source / "plugin.json"
    spec = json.loads(manifest.read_bytes())
    major, minor, patch = spec["version"].split(".")
    spec["version"] = f"{major}.{minor}.{int(patch) + 1}"
    manifest.write_text(json.dumps(spec))
    newer = tmp / "upgrade.rlplugin"
    run("--pack-plugin", source, "--output", newer)
    run("--install-plugin", newer, *settings)
    run("--install-plugin", sample, *settings, expect=2)
    broken = tmp / "broken.rlplugin"
    broken.write_bytes(newer.read_bytes()[:32])
    run("--install-plugin", broken, *settings, expect=2)
    assert stored.read_bytes() == newer.read_bytes()
    assert "starter" not in active_plugins()
    assert json.loads(prefs.read_bytes())["installed"]["starter"] == config["installed"]["starter"]
    config["installed"]["starter"]["enabled"] = True
    prefs.write_text(json.dumps(config))
    assert "starter" in active_plugins()

    # The window must render even if GitHub has no published release yet.
    screenshot = tmp / "updates.png"
    run("--updates", "--duration", "400", "--snapshot", screenshot, *settings)
    assert screenshot.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
    assert not (tmp / "rloverlay.source").exists()
