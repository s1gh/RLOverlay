"""Find tested core packages for this release, without trusting PR artifacts."""

import json
import os
from pathlib import Path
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


def plan(env, request, find=source_run):
    if env["GITHUB_EVENT_NAME"] not in {"push", "release"}:
        return {}
    ref = env["GITHUB_REF"]
    if ref.startswith("refs/tags/plugin-"):
        return {"tag": env["GITHUB_REF_NAME"]}
    if ref.startswith("refs/tags/v"):
        sha, tag = env["GITHUB_SHA"], env["GITHUB_REF_NAME"]
    elif (env["GITHUB_EVENT_NAME"] == "push" and ref == "refs/heads/main"
          and request.get("commit") == env["BEFORE"]):
        # A release request names the previous main commit. Subsequent
        # pushes cannot publish it again or silently move it to newer code.
        sha, tag = request["commit"], request["tag"]
    else:
        return {}
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag):
        raise SystemExit("Expected a core tag such as v0.1.0")
    run_id = find(sha)
    if run_id:
        return {"tag": tag, "target": sha, "run_id": run_id}
    if ref == "refs/heads/main":
        raise SystemExit("No complete build for the requested commit. Rerun its main workflow.")
    print("No retained build for this tag. Building from source.")
    return {"tag": tag}


if __name__ == "__main__":
    request = Path(".github/release.json")
    outputs = plan(os.environ, json.loads(request.read_text()) if request.exists() else {})
    with open(os.environ["GITHUB_OUTPUT"], "a") as out:
        for key, value in outputs.items():
            print(f"{key}={value}", file=out)
