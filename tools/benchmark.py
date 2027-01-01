"""Run balanced overlay trials without game injection or changing game settings."""

import argparse
import configparser
import csv
import json
import math
import os
import random
import re
import shutil
import socket
import statistics
import subprocess
import sys
import time
from pathlib import Path

if __package__:
    from .frametimes import frame_stats
    from .motion_benchmark import PLAYER, PROFILES, WIDGETS, enable_all_widgets
else:
    from frametimes import frame_stats
    from motion_benchmark import PLAYER, PROFILES, WIDGETS, enable_all_widgets

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = os.name == "nt"
CASES = ("baseline", "listener", "static", "updates", "animated")
PROFILE_CASES = (*CASES[:3], *PROFILES)


def trial_cases(offscreen, profile):
    cases = PROFILE_CASES if profile == "all" else CASES
    return cases[1:] if offscreen else cases


def report_cases(results):
    names = {row["case"] for row in results}
    return PROFILE_CASES if names.intersection(PROFILES) else CASES


def display_rate(listing, monitor):
    for line in listing.splitlines():
        match = re.fullmatch(r"(.*?)  [0-9]+x[0-9]+ scale [0-9.]+  ([0-9.]+) Hz( \(primary\))?", line)
        if match and (match[1] == monitor if monitor else match[3]):
            rate = float(match[2])
            if rate > 0 and math.isfinite(rate):
                return rate
    raise ValueError("Unknown monitor or refresh rate. Check rloverlay --list-monitors.")


def preflight(args):
    if args.offscreen:
        return
    if WINDOWS and not shutil.which(args.presentmon):
        raise ValueError("Provide --presentmon pointing to the PresentMon console executable")
    if not WINDOWS and not (args.build / "rl-present").is_file():
        raise ValueError("Build rl-present first")
    if not WINDOWS:
        for task in Path("/proc").glob("[0-9]*/exe"):
            try:
                if task.samefile(args.binary):
                    raise ValueError("Close the existing rloverlay before measuring the baseline.")
            except OSError:
                continue
    listing = subprocess.check_output([args.binary, "--list-monitors"], text=True, timeout=5)
    print(listing, end="", flush=True)
    detected = display_rate(listing, args.monitor)
    if args.hz is None:
        args.hz = detected
    elif abs(args.hz - detected) > 1:
        print(
            f"Warning: --hz {args.hz:g} overrides the selected monitor's {detected:g} Hz. "
            "Omit --hz to use its refresh rate.",
            flush=True,
        )
    print(f"Using {args.hz:g} Hz for refresh budgets.", flush=True)
    if not args.simulate_hz:
        if args.ini:
            cfg = configparser.ConfigParser(interpolation=None, strict=False)
            cfg.read(args.ini, encoding="utf-8-sig")
            section = cfg["TAGame.MatchStatsExporter_TA"]
            if section.getfloat("PacketSendRate", 0) <= 0 or section.getint("WebPort", 49124) != args.port:
                raise ValueError("Check PacketSendRate and WebPort in " + str(args.ini))
        print("Checking live Stats API traffic. Keep a match or replay active.", flush=True)
        path = args.output / "preflight.json"
        subprocess.run(
            [
                args.binary,
                "--mode",
                "listener",
                "--duration",
                "4000",
                "--port",
                str(args.port),
                "--diagnostics",
                path,
            ],
            cwd=ROOT,
            check=True,
            timeout=10,
        )
        metrics = json.loads(path.read_text())
        if metrics["ticks"] < 2:
            raise ValueError(
                "No sustained Stats API feed. Enable PacketSendRate, restart the game "
                "and enter a match, or use --simulate-hz 120 for synthetic workload."
            )


def frames(path, hz, windows=False):
    with path.open(encoding="utf-8-sig", newline="") as src:
        rows = list(csv.DictReader(src, skipinitialspace=True))
    if not rows:
        raise ValueError("No game frames")
    key = "frametime"
    if windows:
        # PresentMon v1 CSV headers vary in case across releases.
        columns = {name.strip().casefold(): name for name in rows[0] if name}
        try:
            pid = columns["processid"]
            chain = columns["swapchainaddress"]
            key = columns["msbetweenpresents"]
        except KeyError as exc:
            raise ValueError(
                f"PresentMon CSV missing column {exc.args[0]} in {path.name}. Check --v1_metrics."
            ) from exc
        # PresentMon can report more than one swap chain for the same process.
        chains = {}
        for row in rows:
            chains.setdefault((row[pid], row[chain]), []).append(row)
        rows = max(chains.values(), key=len)[1:]
    elif any(int(rows[-1].get(key, 0)) for key in ("missing_ust", "backwards_ust")):
        raise ValueError("Missing or backward Present timestamps")
    return dict(
        **frame_stats((float(row[key]) for row in rows), hz),
        shared_ust=None if windows else int(rows[-1].get("shared_ust", 0)),
        skipped=None if windows else int(rows[-1]["skips"]),
        xid=None if windows else rows[-1]["xid"],
    )


def capture(args, path, seconds, measure=None):
    if WINDOWS:
        cmd = [
            args.presentmon,
            "--process_name",
            "RocketLeague.exe",
            "--timed",
            str(seconds),
            "--terminate_after_timed",
            "--v1_metrics",
            "--output_file",
            str(path),
        ]
        if measure is None:
            subprocess.run(cmd, check=True, timeout=seconds + 15)
        else:
            # PresentMon captures the game while this process samples RLOverlay.
            with subprocess.Popen(cmd) as observer:
                try:
                    measure()
                    if observer.wait(timeout=15):
                        raise subprocess.CalledProcessError(observer.returncode, cmd)
                finally:
                    if observer.poll() is None:
                        observer.kill()
    else:
        cmd = [args.build / "rl-present", str(seconds)]
        if args.xid:
            cmd.append(args.xid)
        with path.open("x") as out:
            subprocess.run(cmd, stdout=out, check=True, timeout=seconds + 10)
    result = frames(path, args.hz, WINDOWS)
    if not seconds * 0.90 <= result["seconds"] <= seconds * 1.1:
        raise ValueError(f"Game capture covers {result['seconds']:.2f}s of {seconds}s")
    return result


def monitors():
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    instance = os.environ.get("HYPRLAND_INSTANCE_SIGNATURE")
    if WINDOWS or not runtime or not instance:
        return None
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
            client.settimeout(2)
            client.connect(f"{runtime}/hypr/{instance}/.socket.sock")
            client.sendall(b"j/monitors")
            data = bytearray()
            while chunk := client.recv(65536):
                data.extend(chunk)
        keys = (
            "name",
            "width",
            "height",
            "scale",
            "refreshRate",
            "vrr",
            "directScanoutTo",
            "directScanoutBlockedBy",
        )
        return [{k: m[k] for k in keys if k in m} for m in json.loads(data)]
    except (OSError, ValueError):
        return None


def validate(metrics, case, seconds, all_widgets=False):
    if metrics["invalid"] or metrics["disconnects"]:
        raise ValueError("Bad packets or lost Stats API connection")
    if any(p["error"] for p in metrics["plugins"].values()):
        raise ValueError("Plugin error")
    if case != "static" and (metrics["ticks"] < 2 or metrics["tick_span_ms"] < seconds * 800):
        raise ValueError("Insufficient UpdateState coverage. Check PacketSendRate and WebPort.")
    if case != "listener" and not metrics["plugins"]:
        raise ValueError("No widgets enabled. Enable a widget before benchmarking.")
    if all_widgets and case != "listener":
        shown = {name for name, p in metrics["plugins"].items() if p["visibleInMatch"] and not p["hidden"]}
        if shown != set(WIDGETS):
            raise ValueError(f"Expected all six bundled widgets, saw {sorted(shown)}")
        for name, widget in metrics["plugins"].items():
            if case in ("updates", "animated") and not (widget["updates"] and widget["paints"]):
                raise ValueError(f"{name} did not update and repaint during {case}")
            if case == "animated" and not widget.get("animations"):
                raise ValueError(f"No animation triggers recorded for {name} during the animated trial")
    if case in ("updates", "animated") and not any(p["updates"] for p in metrics["plugins"].values()):
        raise ValueError("No widget changes during dynamic trial")
    if metrics.get("focus_losses"):
        raise ValueError("Rocket League lost focus during measurement")
    if case != "listener" and not metrics["visible"]:
        raise ValueError("HUD was hidden")


def trial(args, case, prefix):
    result = {"case": case, "trial": prefix.name}
    proc = None
    sampler = None
    diagnostics = prefix.with_suffix(".json")
    # Keep the old updates/animated pair for single-profile runs and reports.
    if case in PROFILES:
        profile = case
        case = "updates" if profile == "competitive" else "animated"
    else:
        profile = args.animation_profile if case == "animated" else "competitive"
    if case != "baseline":
        mode = case if case in ("listener", "static") else "live"
        cmd = [
            args.binary,
            "--no-shortcuts",
            "--mode",
            mode,
            "--port",
            str(args.port),
            "--duration",
            str((args.warmup + args.seconds + 2) * 1000),
            "--warmup",
            str(args.warmup * 1000),
            "--diagnostics",
            diagnostics,
        ]
        if args.monitor:
            cmd += ["--monitor", args.monitor]
        if case == "animated":
            cmd += ["--profile", profile]
        if case == "updates":
            cmd.append("--no-motion")
        if args.simulate_hz and case != "static":
            cmd += ["--simulate-hz", str(args.simulate_hz)]
            if args.all_widgets:
                cmd.append("--simulate-motion")
        if args.all_widgets and case != "listener":
            # Session Tracker deduplicates match IDs. Start every trial with
            # empty storage so identical events animate in every round.
            prefix.mkdir()
            enable_all_widgets(prefix)
            cmd += ["--plugins", ROOT / "plugins", "--player-id", PLAYER, "--layout-file", prefix / "layouts.json"]
        elif args.offscreen or args.all_widgets:
            cmd += ["--layout-file", args.output / "layouts.json"]
        env = os.environ.copy()
        if args.offscreen:
            cmd.append("--preview")
            env["QT_QPA_PLATFORM"] = "offscreen"
        with prefix.with_suffix(".log").open("w") as log:
            proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=log, stderr=log)
    try:
        ready = time.perf_counter() + args.warmup
        if WINDOWS and args.resources:
            if __package__:
                from .win_resources import Sampler
            else:
                from win_resources import Sampler
            sampler = Sampler(proc.pid if proc else None)
        time.sleep(max(0, ready - time.perf_counter()))
        if proc and proc.poll() is not None:
            raise ValueError("Overlay exited during warm-up")

        def measure():
            result["resources"] = sampler.sample(args.seconds)

        if not args.offscreen:
            result["monitors"] = monitors()
            result["game"] = capture(args, prefix.with_suffix(".csv"), args.seconds, measure if sampler else None)
            if proc and proc.poll() is not None:
                raise ValueError("Overlay exited before game capture ended")
        elif sampler:
            measure()
        if proc:
            if proc.wait(timeout=args.seconds + 10):
                raise ValueError("Overlay returned an error")
            metrics = json.loads(diagnostics.read_text())
            validate(metrics, case, args.seconds, args.all_widgets)
            if case in ("animated", "updates") and metrics["profile"] != profile:
                raise ValueError(f"Expected {profile}, got {metrics['profile']}")
            result["overlay"] = metrics
        if sampler:
            samples = result["resources"]["samples"]
            with prefix.with_suffix(".resources.csv").open("w", newline="", encoding="utf-8") as stream:
                writer = csv.DictWriter(stream, fieldnames=samples[0].keys())
                writer.writeheader()
                writer.writerows(samples)
    finally:
        if sampler:
            sampler.close()
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
    return result


def display_changes(results):
    """Compare display fields independently, ignoring monitor enumeration order."""
    snapshots = [{m["name"]: m for m in row["monitors"]} for row in results if row.get("monitors") is not None]
    if not snapshots:
        return []
    lines = []
    if len(snapshots) != len(results):
        lines.append("Monitor data unavailable for some trials.")
    for name in sorted(set().union(*snapshots)):
        if any(name not in s for s in snapshots):
            lines.append(f"{name} was missing from some trials.")
            continue
        for key in sorted(set().union(*(s[name] for s in snapshots))):
            values = []
            for snapshot in snapshots:
                value = snapshot[name].get(key)
                if key == "directScanoutBlockedBy" and isinstance(value, list):
                    value = sorted(value)
                if value not in values:
                    values.append(value)
            if len(values) > 1:
                text = " / ".join(json.dumps(v) for v in values)
                lines.append(f"{name} {key} varied across trials ({text}).")
    return lines


def overlay_summary(results):
    lines = []
    for case in report_cases(results)[1:]:
        runs = [row["overlay"] for row in results if row["case"] == case and "overlay" in row]
        if not runs:
            continue
        if not lines:
            lines.extend(
                [
                    "Overlay timing in ms. Medians across runs except for peak dispatch.",
                    "case        runs   ticks/s   decode p99   dispatch p99   peak dispatch   paints/s",
                ]
            )

        def rate(m, count):
            return count * 1000 / m["measured_ms"]

        ticks = statistics.median(rate(m, m["ticks"]) for m in runs)
        paints = statistics.median(rate(m, sum(p["paints"] for p in m["plugins"].values())) for m in runs)
        decode = statistics.median(m["decode"]["p99_ms"] for m in runs)
        dispatch = statistics.median(m["dispatch"]["p99_ms"] for m in runs)
        peak = max(m["dispatch"]["max_ms"] for m in runs)
        lines.append(
            f"{case:11} {len(runs):4} {ticks:9.1f} {decode:12.3f} {dispatch:14.3f} {peak:15.3f} {paints:10.1f}"
        )
        if case in ("animated", "balanced", "quality") and runs[0]["plugins"] and all(
            "animations" in p for m in runs for p in m["plugins"].values()
        ):
            names = sorted(set().union(*(m["plugins"] for m in runs)))
            counts = [f"{name}={min(m['plugins'].get(name, {}).get('animations', 0) for m in runs)}" for name in names]
            lines.append(f"Minimum triggers per {case} trial: " + ", ".join(counts))
    return lines


def system_gpu_deltas(results):
    # Compare complete trials within the same round. The system counter
    # includes the game, compositor and other apps, even without an overlay PID.
    readings = {}
    for row in results:
        data = row.get("resources")
        if not data:
            continue
        gpu = data["summary"]["system_gpu_pct"]
        if gpu["count"] and gpu["count"] == len(data["samples"]):
            readings[row["round"], row["case"]] = gpu["mean"]
    deltas = {}
    for (number, case), mean in readings.items():
        baseline = readings.get((number, "baseline"))
        if case != "baseline" and baseline is not None:
            deltas.setdefault(case, []).append(mean - baseline)
    return deltas


def resource_summary(results):
    if not any("resources" in row for row in results):
        return []
    lines = [
        "",
        "Windows resources sampled every second. Median of trial averages and highest sample.",
        "CPU is % of total logical capacity. RAM is the working set in MiB. GPU is the busiest engine.",
        "case          RLOverlay CPU %   RLOverlay GPU %   RLOverlay RAM MiB    System GPU %",
        "                 avg     peak      avg     peak       avg      peak      avg     peak",
    ]
    warnings = set()
    missing = set()
    overlay_valid = overlay_total = 0
    deltas = system_gpu_deltas(results)
    if deltas:
        lines[-2] += "     System GPU delta (pp)"
        lines[-1] += "     median [min,max]   pairs"
    for case in report_cases(results):
        trials = [row for row in results if row["case"] == case]
        if not trials:
            continue
        runs = [row["resources"] for row in trials if "resources" in row]
        warnings.update(r["gpu_error"] for r in runs if r.get("gpu_error"))

        def pair(field, width=8):
            stats = [r["summary"][field] for r in runs if r["summary"][field]["count"]]
            if not stats:
                return f"{'n/a':>{width}} {'n/a':>{width}}"
            mean = statistics.median(s["mean"] for s in stats)
            peak = max(s["peak"] for s in stats)
            return f"{mean:{width}.2f} {peak:{width}.2f}"

        name = trials[0]["overlay"]["profile"] if case in ("updates", "animated") else case
        line = f"{name:11} {pair('cpu_pct')} {pair('gpu_pct')} {pair('ram_mib', 9)} {pair('system_gpu_pct')}"
        if case in deltas:
            values = deltas[case]
            line += f"   {statistics.median(values):+6.2f} [{min(values):+.2f},{max(values):+.2f}]  {len(values):3}"
        elif deltas:
            line += "      n/a"
        lines.append(line)
        if len(runs) != len(trials):
            warnings.add("Some trials have no resource samples.")
        for field, label in (("gpu_pct", "Overlay GPU"), ("system_gpu_pct", "System GPU")):
            if case == "baseline" and field == "gpu_pct":
                continue
            count = sum(r["summary"][field]["count"] for r in runs)
            total = sum(len(r["samples"]) for r in runs)
            if field == "gpu_pct":
                overlay_valid += count
                overlay_total += total
            if count < total:
                missing.add(label)
    if deltas:
        lines.append("System GPU delta in percentage points vs. the same round's baseline includes all processes.")
    if "Overlay GPU" in missing and "System GPU" not in missing:
        lines.append(f"Valid RLOverlay GPU samples: {overlay_valid}/{overlay_total}. Missing readings are excluded.")
    elif missing:
        lines.append(f"Missing samples for {', '.join(sorted(missing))}. Only valid readings count. No data = n/a.")
    lines.extend(sorted(warnings))
    return lines


def summarize(results):
    lines = overlay_summary(results) + resource_summary(results)
    if not any("game" in r for r in results):
        return "\n".join(lines + ["Offscreen only. Game pacing was not measured."])
    windows = results[0]["game"]["xid"] is None
    metric = "Present call" if windows else "Distinct X Present timestamp"
    lines.append(f"\n{metric} intervals in ms (medians across runs). Delta uses each round's baseline.")
    lines.append("case        runs    median     p99   p99.9   worst*  >1.5x%   >2x%   delta p99 [min,max]")
    baseline = {r["round"]: r["game"]["p99"] for r in results if r["case"] == "baseline"}
    for case in report_cases(results):
        group = [r for r in results if r["case"] == case]

        def mid(key):
            return statistics.median(r["game"][key] for r in group)

        delta = [r["game"]["p99"] - baseline[r["round"]] for r in group]
        worst = max(r["game"]["worst"] for r in group)
        lines.append(
            f"{case:11} {len(group):3} {mid('median'):9.3f} {mid('p99'):7.3f} "
            f"{mid('p999'):7.3f} {worst:8.3f} {mid('over_1_5_pct'):7.2f} {mid('over_two_pct'):6.2f} "
            f"{statistics.median(delta):+9.3f} [{min(delta):+.3f},{max(delta):+.3f}]"
        )
    if not windows:
        lines.append(
            "Extra completions sharing a timestamp by trial: "
            + ", ".join(f"{r['trial']}={r['game'].get('shared_ust', 0)}" for r in results)
        )
        lines.append(
            "Skipped pixmap counts by trial: " + ", ".join(f"{r['trial']}={r['game']['skipped']}" for r in results)
        )
    lines.append("* Maximum across all trials. Percentages count gaps above 1.5 and 2 refresh intervals.")
    if len(baseline) < 3 or any(r["game"]["frames"] < 1000 for r in results):
        lines.append("Exploratory only. Use at least 3 rounds and 1000 frames per trial.")
    if len({r["game"]["xid"] for r in results}) > 1:
        lines.append("WARNING: Game window changed between trials.")
    lines.extend(display_changes(results))
    return "\n".join(lines)


def load_results(directory):
    results = json.loads((directory / "results.json").read_text())
    settings = json.loads((directory / "settings.json").read_text())
    cases = trial_cases(settings["offscreen"], settings.get("animation_profile"))
    expected = {(i, case) for i in range(1, settings["rounds"] + 1) for case in cases}
    if not expected or len(results) != len(expected) or {(r["round"], r["case"]) for r in results} != expected:
        raise ValueError("Missing or duplicate trials in saved benchmark")
    # Old runs lack the 1.5x metric. Read their raw captures without modifying them.
    for row in results:
        if not settings["offscreen"] and "over_1_5_pct" not in row["game"]:
            csv_file = directory / f"{row['round']:02}-{row['case']}.csv"
            row["game"] = frames(csv_file, settings["hz"], row["game"]["xid"] is None)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--report",
        type=Path,
        help="Summarize an existing benchmark directory without starting trials",
    )
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--output", type=Path, default=ROOT / "build" / time.strftime("bench-%Y%m%d-%H%M%S"))
    parser.add_argument("--hz", type=float, help="Override detected monitor refresh rate for frame budgets")
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--warmup", type=int, default=5)
    parser.add_argument("--delay", type=int, default=10, help="Time to return focus to the game")
    parser.add_argument("--ini", type=Path, help="Optional read-only Stats API config check")
    parser.add_argument("--port", type=int, default=49124)
    parser.add_argument("--simulate-hz", type=int, default=0, help="Use synthetic packets instead of the Stats API")
    parser.add_argument("--all-widgets", action="store_true", help="Use all six bundled widgets in simulated trials")
    parser.add_argument("--offscreen", action="store_true", help="Overlay smoke benchmark without game or desktop")
    parser.add_argument(
        "--animation-profile",
        choices=("all", "balanced", "quality"),
        default="all" if WINDOWS else "balanced",
        help="Compare Competitive with both animated profiles or choose just one",
    )
    parser.add_argument(
        "--no-resources",
        dest="resources",
        action="store_false",
        default=WINDOWS,
        help="Skip Windows process and GPU sampling",
    )
    parser.add_argument("--monitor", help="Qt output name from rloverlay --list-monitors")
    parser.add_argument("--xid", help="Explicit X11 game window ID")
    parser.add_argument("--presentmon", default="PresentMon.exe")
    parser.add_argument("--seed", type=int, default=42)
    args = parser.parse_args()
    if args.report:
        print(summarize(load_results(args.report)))
        return
    if not (
        1 <= args.rounds <= 100
        and 2 <= args.seconds <= 3600
        and 1 <= args.warmup <= 120
        and 0 <= args.delay <= 600
        and 0 <= args.simulate_hz <= 120
        and 1 <= args.port <= 65535
    ):
        parser.error("Check rounds, duration (2–3600), warmup (1–120), delay, port or simulation rate")
    if args.offscreen:
        args.simulate_hz = args.simulate_hz or 120
    elif args.all_widgets and not args.simulate_hz:
        parser.error("--all-widgets requires --simulate-hz or --offscreen")
    elif args.hz is not None and (not math.isfinite(args.hz) or args.hz <= 0):
        parser.error("Specify --hz for the game monitor")
    if args.all_widgets and (args.seconds < 8 or args.simulate_hz < 10):
        parser.error("--all-widgets needs at least 8 seconds per trial and 10 simulated updates per second")
    args.output = args.output.resolve()
    args.build = args.build.resolve()
    args.binary = args.build / ("rloverlay.exe" if WINDOWS else "rloverlay")
    if not args.binary.is_file():
        parser.error("Build rloverlay first")
    args.output.mkdir(parents=True, exist_ok=False)
    if args.all_widgets:
        print("Testing all six widgets with scripted matches and isolated settings.", flush=True)
    print(f"Results in {args.output}", flush=True)
    cases = list(trial_cases(args.offscreen, args.animation_profile))
    if args.resources:
        print("Sampling RLOverlay CPU, GPU and RAM, plus system GPU usage.", flush=True)
    if not args.offscreen:
        duration = args.delay + 3 + args.rounds * (len(cases) * (args.warmup + args.seconds + 2) - 2)
        print(f"Allow about {math.ceil(duration / 60)} minutes for {args.rounds * len(cases)} trials.", flush=True)
    (args.output / "settings.json").write_text(json.dumps(vars(args), default=str, indent=2))
    if not args.offscreen:
        print(f"Focus the game now. Probing in {args.delay}s.", flush=True)
        time.sleep(args.delay)
        preflight(args)
        (args.output / "settings.json").write_text(json.dumps(vars(args), default=str, indent=2))
        probe = capture(args, args.output / "probe.csv", 3)
        print(
            f"Probe: {probe['frames']} intervals over {probe['seconds']:.3f}s, median {probe['median']:.3f} ms",
            flush=True,
        )
    random.Random(args.seed).shuffle(cases)
    results = []
    for i in range(args.rounds):
        for case in cases:
            name = f"{i + 1:02}-{case}"
            print(name, flush=True)
            row = trial(args, case, args.output / name)
            if not results and row.get("resources", {}).get("gpu_error"):
                print(f"{row['resources']['gpu_error']}. Unavailable samples will be marked n/a.", flush=True)
            row["round"] = i + 1
            results.append(row)
            (args.output / "results.json").write_text(json.dumps(results, indent=2))
        cases = cases[1:] + cases[:1]
    report = summarize(results)
    print(report)
    (args.output / "report.txt").write_text(report + "\n")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        sys.exit(f"Benchmark incomplete: {exc}")
