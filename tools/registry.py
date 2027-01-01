"""Prepare and review RLOverlay registry entries without executing downloaded Lua."""
import argparse
import hashlib
import io
import json
import re
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / "registry/plugins.json"
OFFICIAL = "s1gh/RLOverlay"
MAX_SIZE = 8 * 1024 * 1024
VERSION = r"(?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){2}"


def check(entry):
    if set(entry) - {"minCore"} != {"id", "version", "repository", "api", "sha256"}:
        raise ValueError("Expected id, version, repository, api and sha256")
    if "minCore" in entry and not re.fullmatch(VERSION, entry["minCore"]):
        raise ValueError("Invalid minimum Core version")
    plugin = entry["id"]
    if not re.fullmatch("[a-z][a-z0-9_-]{0,47}", plugin) or re.fullmatch("stop|con|aux|prn|nul|com[0-9]|lpt[0-9]", plugin):
        raise ValueError("Invalid plugin id")
    if entry["api"] != 1 or type(entry["api"]) is not int or not re.fullmatch(VERSION, entry["version"]):
        raise ValueError("Expected API 1 and an X.Y.Z version")
    if not re.fullmatch("[0-9a-f]{64}", entry["sha256"]):
        raise ValueError("Invalid SHA-256")
    repo = entry["repository"]
    if not re.fullmatch("[a-zA-Z0-9-]{1,39}/[a-zA-Z0-9_-][a-zA-Z0-9._-]{0,99}", repo):
        raise ValueError("Expected GitHub owner/repository")
    if (ROOT / "plugins" / plugin).exists() and repo != OFFICIAL:
        raise ValueError("Only RLOverlay can update a bundled widget")
    tag = ("plugin-" + plugin + "-" if repo == OFFICIAL else "") + "v" + entry["version"]
    return f"https://github.com/{repo}/releases/download/{tag}/{plugin}.rlplugin"


def describe(data, repo):
    if len(data) > MAX_SIZE:
        raise ValueError("Maximum package size is 8 MiB")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        items = archive.infolist()
        if len(items) > 128 or any(x.compress_type != zipfile.ZIP_STORED or x.file_size > MAX_SIZE for x in items):
            raise ValueError("Use the RLOverlay packer")
        if archive.testzip() or not {"plugin.json", "main.lua", "style.qss"}.issubset(archive.namelist()):
            raise ValueError("Incomplete or damaged package")
        manifest = json.loads(archive.read("plugin.json"))
    entry = {key: manifest[key] for key in ("id", "version", "api")}
    if "minCore" in manifest:
        entry["minCore"] = manifest["minCore"]
    entry.update(repository=repo, sha256=hashlib.sha256(data).hexdigest())
    check(entry)
    return entry


def verify(catalog, fetch=False):
    if len(catalog) > 512 * 1024:
        raise ValueError("Registry too large")
    obj = json.loads(catalog)
    entries = obj["plugins"]
    if obj["schema"] != 1 or not isinstance(entries, list) or len(entries) > 500:
        raise ValueError("Unsupported registry")
    seen = set()
    for entry in entries:
        url = check(entry)
        if entry["id"] in seen:
            raise ValueError("Duplicate plugin id")
        seen.add(entry["id"])
        if fetch:
            with urllib.request.urlopen(url, timeout=30) as response:
                data = response.read(MAX_SIZE + 1)
            if describe(data, entry["repository"]) != entry:
                raise ValueError(f"Package metadata or checksum mismatch for {url}")
    return obj


def propose(catalog, entry_bytes, tag, release):
    """Prepare one official registry change from a verified CI artifact."""
    entry = json.loads(entry_bytes)
    check(entry)
    plugin, version = entry["id"], entry["version"]
    if entry["repository"] != OFFICIAL or not (ROOT / "plugins" / plugin / "plugin.json").is_file():
        raise ValueError("Expected an official bundled plugin")
    if tag != f"plugin-{plugin}-v{version}" or release["tag_name"] != tag:
        raise ValueError("Release tag does not match the plugin ID and version")
    if release["draft"] or not release["prerelease"]:
        raise ValueError("Expected a published plugin prerelease")
    # A rerun can encounter existing assets. Check the same digest the launcher
    # will see before asking for review, even if the upload step was skipped.
    assets = {asset["name"]: asset.get("digest") for asset in release["assets"]}
    for name, digest in ((plugin + ".rlplugin", entry["sha256"]),
                         ("entry.json", hashlib.sha256(entry_bytes).hexdigest())):
        if assets.get(name) != "sha256:" + digest:
            raise ValueError(f"Missing or mismatched release asset: {name}")

    obj = verify(catalog)
    entries = obj["plugins"]
    for index, current in enumerate(entries):
        if current["id"] != plugin:
            continue
        if current == entry:
            return catalog
        if tuple(map(int, version.split("."))) <= tuple(map(int, current["version"].split("."))):
            raise ValueError("Cannot replace a published version or downgrade a plugin")
        entries[index] = entry
        break
    else:
        entries.append(entry)
    updated = (json.dumps(obj, indent=2) + "\n").encode()
    verify(updated)
    return updated


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--package", type=Path)
    action.add_argument("--fetch", action="store_true")
    action.add_argument("--propose", nargs=3, metavar=("ENTRY", "TAG", "RELEASE"),
                        help="Update the registry from a CI entry, tag and GitHub release JSON")
    parser.add_argument("--repository", default=OFFICIAL)
    args = parser.parse_args()
    if args.package:
        item = describe(args.package.read_bytes(), args.repository)
        if args.package.name != item["id"] + ".rlplugin":
            parser.error("Use <id>.rlplugin as the asset name")
        print(json.dumps(item, indent=2))
    elif args.propose:
        entry, tag, release = args.propose
        catalog = CATALOG.read_bytes()
        updated = propose(catalog, Path(entry).read_bytes(), tag, json.loads(Path(release).read_bytes()))
        if catalog != updated:
            CATALOG.write_bytes(updated)
    else:
        verified = verify(CATALOG.read_bytes(), args.fetch)
        print(f"Checked {len(verified['plugins'])} registry entries")
