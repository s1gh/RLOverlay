"""Fetch the official x86-64 Type 2 runtime, checking its published digest."""
import hashlib
import json
from pathlib import Path
import sys
from urllib.request import urlopen

repo = "AppImage/type2-runtime"
name = "runtime-x86_64"
with urlopen(f"https://api.github.com/repos/{repo}/releases/tags/continuous", timeout=30) as response:
    assets = json.load(response)["assets"]
asset = next(item for item in assets if item["name"] == name)
with urlopen(f"https://github.com/{repo}/releases/download/continuous/{name}", timeout=60) as response:
    runtime = response.read(8 * 1024 * 1024)
digest = "sha256:" + hashlib.sha256(runtime).hexdigest()
if asset["digest"] != digest or runtime[8:11] != b"AI\x02":
    sys.exit("AppImage runtime integrity check failed")
print(name, digest)
Path(sys.argv[1]).write_bytes(runtime)
