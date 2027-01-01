"""Select lightweight checks, desktop builds and independent plugin releases."""
import json
import os
import re
import subprocess
from pathlib import Path

ID = r"[a-z][a-z0-9_-]{0,47}"
VERSION = r"(?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){2}"


def changed_paths(base, head):
    # Include both sides of renames.
    return subprocess.check_output(
        ["git", "diff", "--no-renames", "--name-only", "-z", base, head]
    ).decode().split("\0")[:-1]


def plan(env, diff=changed_paths):
    event, ref = env["GITHUB_EVENT_NAME"], env["GITHUB_REF"]
    if event == "workflow_dispatch":
        return {"desktop": "true"}
    if event != "push" and event != "pull_request":
        return {}
    if event == "push" and ref.startswith("refs/tags/"):
        tag = ref.removeprefix("refs/tags/")
        if re.fullmatch("v" + VERSION, tag):
            return {"tag": tag, "desktop": "true"}
        match = re.fullmatch(f"plugin-({ID})-v{VERSION}", tag)
        if not match:
            raise SystemExit("Invalid release tag")
        return {"plugins": match[1], "publish": match[1], "tag": tag}

    base = env.get("BASE_SHA", "")
    paths = (diff(base, env["GITHUB_SHA"])
             if re.fullmatch("[0-9a-f]{40}", base) and base != "0" * 40
             else ["server/", "plugins/"])
    result = {}
    plugins = set()
    for path in paths:
        if path.startswith("server/") or path == ".github/workflows/release.yml":
            result["server"] = "true"
        match = re.fullmatch(f"plugins/({ID})/.+", path)
        if match and Path("plugins", match[1], "plugin.json").is_file():
            plugins.add(match[1])
        if path in ("plugins/", "sdk/plugin.schema.json", "tools/registry.py",
                    "tools/publish_plugins.py", "registry/initial.json"):
            plugins.update(p.parent.name for p in Path("plugins").glob("*/plugin.json"))
    if (event == "push" and ref == "refs/heads/main" and "registry/initial.json" in paths
            and Path("registry/initial.json").exists()):
        initial = json.loads(Path("registry/initial.json").read_bytes())
        if not initial or not set(initial).issubset(plugins):
            raise SystemExit("Invalid initial plugin selection")
        registered = json.loads(Path("registry/plugins.json").read_bytes())["plugins"]
        if set(initial).intersection(item["id"] for item in registered):
            raise SystemExit("Use a plugin tag for an existing widget")
        result["publish"] = " ".join(sorted(initial))
    if plugins:
        result["plugins"] = " ".join(sorted(plugins))
    return result


if __name__ == "__main__":
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        for key, value in plan(os.environ).items():
            print(f"{key}={value}", file=output)
