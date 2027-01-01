"""Select CI jobs and find tested core packages without trusting PR artifacts."""

import json
import os
import re
import subprocess
import time


PACKAGES = {"linux", "portable", "windows"}
CHECKS = PACKAGES | {"registry", "arch-runtime", "portable-runtime", "windows-runtime"}


def api(path):
    repo = os.environ["GITHUB_REPOSITORY"]
    return json.loads(subprocess.check_output(["gh", "api", f"repos/{repo}/actions/{path}"]))


def source_run(sha, fetch=api, wait=time.sleep):
    # Filter on both event and branch. A PR can build the same SHA with
    # different inputs, and a tag run must never wait on itself.
    query = f"workflows/release.yml/runs?branch=main&event=push&head_sha={sha}"
    runs = fetch(query)["workflow_runs"]
    run = next(
        (
            r for r in runs
            if r["head_sha"] == sha and r["event"] == "push"
            and r["head_branch"] == "main" and r["path"] == ".github/workflows/release.yml"
        ),
        None,
    )
    if not run:
        return None
    run_id = run["id"]
    print(f"Checking main build {run_id} for {sha}", flush=True)
    while run["status"] != "completed":
        wait(20)
        run = fetch(f"runs/{run_id}")
    if run["conclusion"] != "success":
        raise SystemExit(f"Build {run_id} did not pass. Fix or rerun it before publishing.")
    jobs = fetch(f"runs/{run_id}/jobs?per_page=100")["jobs"]
    artifacts = fetch(f"runs/{run_id}/artifacts")["artifacts"]
    if sorted(a["name"] for a in artifacts if not a["expired"]) != sorted(PACKAGES):
        return None
    if not CHECKS <= {job["name"] for job in jobs if job["conclusion"] == "success"}:
        raise SystemExit(f"Build {run_id} is missing required package checks.")
    return run_id


def changed_paths(base, head):
    # Include both sides of renames. A move out of src/ still needs desktop CI.
    result = subprocess.run(
        ["git", "diff", "--no-renames", "--name-only", "-z", base, head, "--"],
        stdout=subprocess.PIPE,
    )
    return os.fsdecode(result.stdout).split("\0")[:-1] if result.returncode == 0 else []


def change_plan(paths):
    if not paths:
        return {}
    plugins = set()
    for path in paths:
        if path == "registry/plugins.json":
            continue
        widget = re.fullmatch(r"plugins/([a-z][a-z0-9_-]{0,47})/.+", path)
        notes = re.fullmatch(r"docs/changelog/plugin-([a-z][a-z0-9_-]{0,47})-v[0-9]+\.[0-9]+\.[0-9]+\.md", path)
        if not (widget or notes):
            return {}
        plugins.add((widget or notes)[1])
    return {"plugins": " ".join(sorted(plugins))} if plugins else {"registry_only": "true"}


def plan(env, find=source_run, diff=changed_paths):
    event, ref = env["GITHUB_EVENT_NAME"], env["GITHUB_REF"]
    if event == "pull_request" or (event == "push" and ref == "refs/heads/main"):
        base = env.get("BASE_SHA", "")
        if re.fullmatch("[0-9a-f]{40}", base) and base != "0" * 40:
            return change_plan(diff(base, env["GITHUB_SHA"]))
        return {}
    if event not in {"push", "release"}:
        return {}
    if ref.startswith("refs/tags/plugin-"):
        tag = env["GITHUB_REF_NAME"]
        match = re.fullmatch(r"plugin-([a-z][a-z0-9_-]{0,47})-v[0-9]+\.[0-9]+\.[0-9]+", tag)
        if not match:
            raise SystemExit("Expected a plugin tag such as plugin-velocity-v1.0.1")
        return {"tag": tag, "plugins": match[1]}
    if not ref.startswith("refs/tags/v"):
        return {}
    sha, tag = env["GITHUB_SHA"], env["GITHUB_REF_NAME"]
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag):
        raise SystemExit("Expected a core tag such as v0.1.0")
    run_id = find(sha)
    if run_id:
        return {"tag": tag, "run_id": run_id}
    print("No retained build for this tag. Building from source.")
    return {"tag": tag}


if __name__ == "__main__":
    outputs = plan(os.environ)
    with open(os.environ["GITHUB_OUTPUT"], "a") as out:
        for key, value in outputs.items():
            print(f"{key}={value}", file=out)
