"""Run the public plugin validator on real widgets and isolated failures."""

import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def check(directory, problem=None):
    run = subprocess.run(
        [sys.argv[1], "--validate-plugin", directory], capture_output=True, timeout=5
    )
    output = run.stderr.decode(errors="replace")
    assert run.returncode == (2 if problem else 0), (directory, output)
    assert (problem or "passed validation") in output, (directory, output)


for root in ["plugins", "examples"]:
    for manifest in Path(root).glob("*/plugin.json"):
        check(manifest.parent)

with tempfile.TemporaryDirectory() as temporary:
    widget = Path(temporary) / "sample"
    shutil.copytree("examples/starter", widget)
    spec = widget / "plugin.json"
    valid = json.loads(spec.read_text(encoding="utf-8"))
    for change, message in [
        ({"visiblity": {}}, "visiblity"),
        ({"persistStorageWhen": "absent"}, "persistStorageWhen"),
        ({"persistStorageWhen": "opt", "settings": {"opt": True}}, "persistStorageWhen"),
        ({"persistStorageWhen": "opt", "settings": {"opt": 1}}, "persistStorageWhen"),
        ({"background": "missing.svg"}, "missing.svg"),
        ({"layout": {"children": [{"id": "title", "txet": "X"}]}}, "txet"),
    ]:
        spec.write_text(json.dumps({**valid, **change}))
        check(widget, message)
    style = {"style": {"default": "Basic", "choices": ["Basic", "Small"]}}
    for key, box in [("absent", [0, 0, 10, 10]), ("blue", [0, 0, 51, 10])]:
        small = {"width": 50, "height": 30, "boxes": {key: box}}
        spec.write_text(json.dumps({**valid, "settings": style, "designs": {"Small": small}}))
        check(widget, "Invalid Small box")
    spec.write_text(json.dumps(valid))
    script = widget / "main.lua"
    script.write_text('rl.on("Loaded", function() return {blue = {txet = "Hi"}} end)')
    check(widget, "txet")
    script.write_text('rl.on("PodiumStarted", function() return {typo = 1} end)')
    check(widget, "typo")
    script.write_text('rl.on("NoSuchEvent", function() end)')
    check(widget, "NoSuchEvent")
    script.write_text("broken syntax")
    check(widget, "main.lua")
    assert not (widget.parent / "plugins-preview.json").exists()
