# Performance benchmarks

[RLOverlay](../README.md)

For the Windows benchmark, [build with Visual Studio](build.md#windows-with-visual-studio-2022), put the PresentMon console executable at `build-msvc\PresentMon.exe` and run `.\benchmark.cmd` from the repository root with Rocket League running.

## Automated frame-time benchmark

Build Release first. Close all copies of RLOverlay. Start the game, use a repeatable free-play scene or long replay, and keep it focused. For a first pass, use synthetic overlay traffic so no game settings need changing. The **game must still be running** for this pass. The runner detects the selected monitor's refresh rate. Use `--hz` only to override the budget calculation. Specify the output with `--monitor DP-2` if the game is on a secondary monitor, using the exact name printed by Qt.

```sh
./build/rloverlay --list-monitors
python tools/benchmark.py --simulate-hz 120 --seconds 15 --rounds 3
```

Switch back to Rocket League within ten seconds and keep it focused until all trials finish. The runner probes capture, shuffles the cases and rotates the starting case each round. It leaves the overlay closed during baseline. The simulated listener measures JSON decoding without a socket. The dynamic cases use the same generated six-player workload. No game inputs, launches or replay controls are automated.

On Windows, put the PresentMon x64 console executable at `build-msvc\PresentMon.exe`. Run `.\benchmark.cmd` from PowerShell on the primary monitor. The launcher uses the Release build, all six widgets and a 120 Hz simulation. Allow about seven minutes for three rounds of baseline, listener, static HUD, Competitive, Balanced and Quality. Windows defaults to `--animation-profile all`. Pass `--animation-profile balanced` or `--animation-profile quality` for the shorter comparison against Competitive. Linux retains the five-case Balanced default.

Windows samples resources once per second during each timed trial, excluding warm-up and the two-second shutdown margin. The runner uses the PID of the overlay it launched. No additional Python packages are required. Use `--no-resources` to skip sampling.

- CPU is the process's user and kernel time as a percentage of total logical CPU capacity. RAM is the resident working set in MiB, including shared pages.
- GPU is the busiest Windows GPU engine attributed to that process at each sample. The system GPU column takes the busiest engine across all processes, including the game and desktop compositor. The baseline has only system GPU readings. Missing counters or a missing process instance appear as `n/a`. Only valid samples contribute to averages.
- System GPU delta compares each trial's average to the same round's baseline in percentage points. The report shows the median and range across pairs with complete system GPU samples. This measures changes across all processes.
- The report shows the median of the per-trial averages and the highest sampled value across trials. Inspect `*.resources.csv` for individual samples and `results.json` for sample counts, process IDs and counter errors. Offscreen measurements omit the game's workload and desktop composition.

With `--all-widgets`, each HUD trial starts with isolated settings in the results folder. Dynamic trials replay the same eight-second sequence of simulated matches with changing ball speeds, shots, goals, a 20-demolition streak, an overtime winner and a returning opponent. This is a stress test. Keep these results separate from the lighter simulation that repeats each state for one second. The static trial stays frozen and the updates trial disables motion. Each animated trial must trigger effects and repaint all six widgets. The report lists minimum trigger counts after warm-up, including the capture margin. Triggers count individual label animations, so one demolition can trigger several effects.

For live testing, [enable the Stats API](setup.md#live-data). Keep a match with changing stats active throughout. Three rounds of 60-second trials take roughly 20 minutes with all profiles or 17 minutes with one animated profile. Shorten trials as needed. A replay ending, disconnect or inactive scoreboard can invalidate a run.

```sh
python tools/benchmark.py --rounds 3 --seconds 60
```

- Pass `--ini PATH` for an optional read-only check of PacketSendRate and WebPort. Live mode also probes actual UpdateState traffic. Simulated mode does not touch live history. Live trials use your usual profile.
- Linux uses a separate XCB Present observer for X11 and XWayland game windows. The HUD itself can run under Wayland. The collector finds Rocket League by WM_CLASS and follows the busiest matching window or child. Use `--xid 0x12345` to select an explicit game window. Native Wayland game windows and paths without usable Present events need an independent frame-time source. The observer groups completions sharing the same positive server timestamp and counts extras as `shared_ust`. It preserves long gaps, reports skipped pixmaps separately, and rejects missing or backward timestamps. These intervals measure distinct completion times and cannot recover individual game render times within a group.
- Windows requires the [PresentMon console application](https://github.com/GameTechDev/PresentMon/blob/main/README-ConsoleApplication.md) on PATH or `--presentmon PATH`. It uses v1 MsBetweenPresents for the busiest RocketLeague.exe swap chain. Windows present-call intervals and Linux X server completion intervals measure different stages. Neither measures physical scanout or input-to-photon latency.
- Inspect `build/bench-*/report.txt`, raw CSVs, settings.json, results.json and per-trial logs. Each trial includes an extra two seconds of overlay lifetime to keep capture inside the active period. Overlay metrics include this margin. They omit warm-up, keep up to 131072 samples per timing series, and report a truncation flag. Dispatch includes profile processing and plugin delivery. It excludes deferred painting and compositor work. Hyprland monitor state is sampled once before capture when available.
- Inspect p99, p99.9, worst frames, skipped presentations and the fractions over 1.5 and 2 refresh intervals. The lower threshold includes near-double intervals that can fall just below the strict 2× cutoff. These are long gaps in the observed timing stream, not counts of dropped game frames. Compare the per-round p99 deltas and baseline variability. A recurring regression with static surfaces suggests a composition cost. Check VRR and direct scanout before blaming plugin code. A regression only with animations warrants checking redraws. Keep the same monitor, FPS cap, camera, settings and background load. Repeat the series for each VRR setting. A clean run cannot guarantee no future stutter.

To reprint a completed benchmark with the current report format, use `python tools/benchmark.py --report build/bench-YYYYMMDD-HHMMSS`. Keep the original CSV files for older in-game runs. This command reads the saved results without launching the overlay or writing to the capture directory.

The overlay table shows medians of per-trial measurements. Peak dispatch is the slowest measured event across all rounds. Paints per second count repaints across all widgets. The display comparison lists each field that changed, so a change in the reported reasons for blocking direct scanout can be distinguished from a change in the actual scanout target.

The offscreen check uses the default scoreboard and keeps its settings in the benchmark output directory. You can run it without a desktop or game.

```sh
python tools/benchmark.py --offscreen --rounds 1 --seconds 5 --warmup 1
```

Run `python tools/motion_benchmark.py` to compare all three animation profiles offscreen. Each trial replays two short synthetic matches through all six HUD widgets, including 20 demolitions per match. The report shows median paint counts, p99 dispatch time (excluding deferred painting) and, on POSIX, process CPU time including startup. This cannot measure game frame pacing or GPU contention.

For a single instrumented run, add `--warmup 2000 --duration 62000 --diagnostics build/stress.json` to the overlay command. `--simulate-hz 120` works with live and listener modes. Times in these three flags are milliseconds. Per-plugin `callbacks` counts Lua event handler calls, including handlers that return nothing. Visibility rules are separate. Compare with `updates` (widget changes) and `paints` (rendering). Screen-aware layout and the customize mode are tracked in [ROADMAP.md](../ROADMAP.md).

## Manual frame-time experiment

Use the same replay segment, game settings, warm-up, display refresh, FPS cap and VRR state. Capture actual **game** frame intervals with a consistent external measurement setup. Keep measurement overlays off. Repeat each case at least three times in varying order, then repeat with VRR toggled.

| Case | Command after starting the game |
| --- | --- |
| Baseline | No overlay process |
| Decode only | `./build/rloverlay --mode listener --duration 90000` |
| Static surface, no network | `./build/rloverlay --mode static --duration 90000` |
| Live updates | `./build/rloverlay --no-motion --duration 90000` |
| Live with fades | `./build/rloverlay --duration 90000` |

Confirm the listener and live cases report packets. The static case paints sample data once, subject to OS expose events. Paint counters are Qt widget events, not game frames. Compare the baseline to static first to isolate composition costs. Compare live with and without fades to isolate animation cost.

Export one frame per CSV row, with a header identifying the frame interval in milliseconds. Use the first file as baseline.

```sh
python tools/frametimes.py --hz 240 --column frametime baseline.csv listener.csv static.csv live.csv fades.csv
```

The report shows nearest-rank tail percentiles, p99 change and the fraction exceeding two refresh intervals. Compare repeated runs against baseline variation. These numbers cannot establish input latency or guarantee stutter-free play.
