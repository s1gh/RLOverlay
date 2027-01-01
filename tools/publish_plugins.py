"""Publish verified official packages and update main in one conditional write."""
import base64
import json
import os
from pathlib import Path
import subprocess
import time
import urllib.error
import urllib.request

from tools import registry

CATALOG = "contents/registry/plugins.json"


def api(path, payload=None):
    request = urllib.request.Request(
        f"https://api.github.com/repos/{registry.OFFICIAL}/{path}",
        headers={"Authorization": "Bearer " + os.environ["GH_TOKEN"],
                 "Content-Type": "application/json"},
        data=json.dumps(payload).encode() if payload else None,
        method="PUT" if payload else "GET")
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            return json.load(response)
    except urllib.error.HTTPError as error:
        if error.code == 404 and not payload:
            return None
        raise


def register(releases):
    # Compare the registry blob, so parallel plugin tags cannot lose updates.
    for attempt in range(5):
        current = api(CATALOG + "?ref=main")
        original = updated = base64.b64decode(current["content"])
        for entry, tag, release in releases:
            updated = registry.propose(updated, entry, tag, release)
        if updated == original:
            return
        payload = dict(branch="main", sha=current["sha"],
                       message="Register " + ", ".join(tag for _, tag, _ in releases),
                       content=base64.b64encode(updated).decode())
        try:
            api(CATALOG, payload)
            return
        except urllib.error.HTTPError as error:
            if error.code != 409 or attempt == 4:
                raise
            time.sleep(2 ** attempt)


def prepare(directory, plugins, tag):
    initial = {} if tag else json.loads(Path("registry/initial.json").read_bytes())
    for plugin in plugins:
        folder = directory / plugin
        package = folder / (plugin + ".rlplugin")
        entry = registry.describe(package.read_bytes(), registry.OFFICIAL)
        expected = f"plugin-{plugin}-v{entry['version']}"
        if entry["id"] != plugin or (tag and tag != expected):
            raise ValueError("Package does not match release tag")
        if not tag and initial[plugin] != entry["version"]:
            raise ValueError("Initial version mismatch for " + plugin)
        notes = Path(f"docs/changelog/{expected}.md")
        if not any(line.startswith("- ") and line[2:].strip()
                   for line in notes.read_text(encoding="utf-8").splitlines()):
            raise ValueError("Missing release notes for " + expected)
        metadata = folder / "entry.json"
        metadata.write_bytes((json.dumps(entry, indent=2) + "\n").encode())
        yield expected, notes, package, metadata


def publish(directory, plugins, tag, sha):
    releases = []
    for name, notes, package, metadata in list(prepare(directory, plugins, tag)):
        ref = api("git/ref/tags/" + name)
        if ref and api("commits/" + name)["sha"] != sha:
            raise ValueError("Tag points at a different commit: " + name)
        release = api("releases/tags/" + name)
        if not release:
            subprocess.run(["gh", "release", "create", name, "--repo", registry.OFFICIAL,
                            "--target", sha, "--prerelease", "--latest=false",
                            "--notes-file", str(notes), str(package), str(metadata)], check=True)
            release = api("releases/tags/" + name)
        elif not release["assets"] and release["prerelease"] and not release["draft"]:
            subprocess.run(["gh", "release", "upload", name, "--repo", registry.OFFICIAL,
                            str(package), str(metadata)], check=True)
            release = api("releases/tags/" + name)
        if api("commits/" + name)["sha"] != sha:
            raise ValueError("Release commit changed: " + name)
        releases.append((metadata.read_bytes(), name, release))
    register(releases)


if __name__ == "__main__":
    if os.environ["GITHUB_REPOSITORY"] != registry.OFFICIAL:
        raise SystemExit("Only the official repository can publish")
    publish(Path("artifacts"), os.environ["PUBLISH"].split(),
            os.environ["RELEASE_TAG"], os.environ["GITHUB_SHA"])
