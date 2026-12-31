"""Replay the same burst-heavy workload through all six HUD widgets offscreen."""

import argparse
import json
import os
import statistics
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WIDGETS = ("scoreboard", "shots", "velocity", "demos", "session", "rivals")
PROFILES = ("competitive", "balanced", "quality")
PLAYER = "Steam|123|0"


def workload():
    # Compress two matches so that even a short run reaches the final demo tier.
    for match in range(2):
        guid = f"demo-{match}"
        yield "MatchCreated", {"MatchGuid": guid}
        yield "RoundStarted", {"MatchGuid": guid}
        players = [{"Name": f"Player {n}", "PrimaryId": f"Steam|{123 + n}|0", "TeamNum": n % 2} for n in range(6)]
        for tick in range(200):
            players[0]["Shots"] = tick // 20
            players[1]["Shots"] = tick // 31
            speed = tick + 10
            game = {
                "TimeSeconds": 295 - tick // 60,
                "Teams": [{"TeamNum": 0, "Score": tick // 60}, {"TeamNum": 1, "Score": 0}],
                "Ball": {"Speed": speed},
            }
            yield "UpdateState", {"MatchGuid": guid, "Game": game, "Players": players}
            if tick and tick % 60 == 0:
                yield "GoalScored", {"MatchGuid": guid, "Scorer": players[0], "GoalSpeed": speed}
            if tick < 160 and tick % 8 == 0:
                yield (
                    "StatfeedEvent",
                    {
                        "MatchGuid": guid,
                        "EventName": "Demolish",
                        "MainTarget": players[0],
                        "SecondaryTarget": players[1],
                    },
                )
        yield "MatchEnded", {"MatchGuid": guid, "WinnerTeamNum": 0}
        yield "MatchDestroyed", {}


def enable_all_widgets(folder):
    config = {name: {"enabled": True} for name in WIDGETS}
    (folder / "plugins-preview.json").write_text(json.dumps({(ROOT / "plugins").as_posix(): config}))


def trial(binary, folder, replay, profile):
    folder.mkdir()
    enable_all_widgets(folder)
    report = folder / "metrics.json"
    cmd = [
        binary,
        "--preview",
        "--no-shortcuts",
        "--profile",
        profile,
        "--player-id",
        PLAYER,
        "--layout-file",
        folder / "layouts.json",
        "--replay",
        replay,
        "--diagnostics",
        report,
    ]
    start = os.times()
    with (folder / "overlay.log").open("w") as log:
        subprocess.run(
            cmd,
            cwd=ROOT,
            env=dict(os.environ, QT_QPA_PLATFORM="offscreen"),
            check=True,
            timeout=20,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
    end = os.times()
    metrics = json.loads(report.read_text())
    widgets = metrics["plugins"]
    if metrics["invalid"] or metrics["ticks"] != 400 or set(widgets) != set(WIDGETS):
        raise ValueError(f"Incomplete workload in {folder}")
    for name, widget in widgets.items():
        if widget["error"] or not widget["paints"] or not widget["updates"]:
            raise ValueError(f"Check {name} in {report}")
    cpu = end.children_user + end.children_system - start.children_user - start.children_system
    return {
        "profile": profile,
        "dispatch_p99_ms": metrics["dispatch"]["p99_ms"],
        "paints": sum(w["paints"] for w in widgets.values()),
        "cpu_ms": round(cpu * 1000) if os.name == "posix" else None,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--rounds", type=int, choices=range(1, 11), default=3)
    args = parser.parse_args()
    binary = args.build.resolve() / ("rloverlay.exe" if os.name == "nt" else "rloverlay")
    output = Path(tempfile.mkdtemp(prefix="motion-", dir=binary.parent))
    print(f"Offscreen only. Results in {output}", flush=True)
    replay = output / "events.jsonl"
    with replay.open("w") as stream:
        for event, data in workload():
            print(json.dumps({"Event": event, "Data": data}), file=stream)
    rows = []
    for i in range(args.rounds):
        for j in range(len(PROFILES)):
            profile = PROFILES[(i + j) % len(PROFILES)]
            rows.append(trial(binary, output / f"{i + 1}-{profile}", replay, profile))
            print(f"Round {i + 1} {profile} complete", flush=True)
            (output / "results.json").write_text(json.dumps(rows, indent=2))
    print("Medians across runs")
    for profile in PROFILES:
        trials = [row for row in rows if row["profile"] == profile]
        print(
            profile,
            {
                key: statistics.median(t[key] for t in trials)
                for key in ("dispatch_p99_ms", "paints", "cpu_ms")
                if trials[0][key] is not None
            },
        )


if __name__ == "__main__":
    main()
