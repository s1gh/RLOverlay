"""Exercise the shipping CLI, packaged files, and registry tooling offline."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

binary = Path(sys.argv[1]).resolve()
root = Path.cwd()
env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_FORCE_STDERR_LOGGING="1")


if os.name == "nt":
    env["QT_QPA_FONTDIR"] = str(Path(os.environ["WINDIR"]) / "Fonts")
    env.pop("QT_PLUGIN_PATH", None)


def run(*args, expect=0):
    result = subprocess.run([binary, *args], env=env, cwd=tmp, capture_output=True, timeout=8)
    assert result.returncode == expect, (args, result.stderr)


with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)
    for group in ("examples", "plugins"):
        for manifest in (root / group).glob("*/plugin.json"):
            plugin = manifest.parent
            package = tmp / (plugin.name + ".rlplugin")
            run("--pack-plugin", plugin, "--output", package)
            with zipfile.ZipFile(package) as z:
                assert z.testzip() is None
                assert json.loads(z.read("plugin.json"))["id"] == plugin.name
                assert all(not x.startswith("/") for x in z.namelist())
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
    run("--mode", "static", "--preview", "--duration", "400", "--no-shortcuts",
        "--diagnostics", tmp / "test.json", *settings)
    installed = json.loads((tmp / "test.json").read_text())["plugins"]
    assert {"starter", "scoreboard", "shots"}.issubset(installed)
    assert sample.read_bytes() == (tmp / "installed" / sample.name).read_bytes()
    assert not (tmp / "rloverlay.source").exists()
