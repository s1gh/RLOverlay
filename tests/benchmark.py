"""Exercise the report, file adapters and invalid-run checks without a display."""

import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import benchmark as runner, win_resources as resources
from tools.frametimes import frame_stats, read_column


class Benchmark(unittest.TestCase):
    def test_profile_cases(self):
        self.assertEqual(runner.trial_cases(False, "balanced"), runner.CASES)
        self.assertEqual(runner.trial_cases(True, "quality"), runner.CASES[1:])
        cases = ("baseline", "listener", "static", "competitive", "balanced", "quality")
        self.assertEqual(runner.trial_cases(False, "all"), cases)
        self.assertEqual(runner.trial_cases(True, "all"), cases[1:])

    def test_gpu_engines(self):
        def engine(pid, adapter, node, value, status=0):
            return (f"pid_{pid}_luid_0x0000_0x{adapter}_phys_0_eng_{node}_engtype_3D", status, value)

        counters = [
            engine(42, 0, 0, 7.0),
            engine(42, 0, 1, 18.0, 1),
            engine(42, 1, 0, 8.0),
            engine(420, 0, 0, 64.0),
            engine(42, 0, 2, 99.0, 0xC0000BC6),
            engine(42, 0, 3, float("nan")),
            ("_Total", 0, 99.0),
        ]
        self.assertEqual(resources.engine_usage(counters, 42), (18.0, 71.0))
        self.assertEqual(resources.engine_usage(counters, None), (None, 71.0))
        self.assertEqual(resources.engine_usage(counters, 12), (None, 71.0))
        self.assertEqual(resources.engine_usage([engine(42, 0, 0, 0.0)], 42), (0.0, 0.0))
        self.assertEqual(resources.engine_usage([], 42), (None, None))

    def test_process_samples(self):
        proc = Mock()
        proc.read.side_effect = [(1, 200), (1.25, 40), (2, 50)]
        gpu = Mock()
        gpu.read.side_effect = [None, (0.0, 30), (None, 45)]
        with (
            patch.object(resources, "_Process", return_value=proc) as open_process,
            patch.object(resources, "_Gpu", return_value=gpu),
            patch.object(resources.os, "cpu_count", return_value=4),
            patch.object(resources.time, "perf_counter", side_effect=[0, 0, 1, 1, 3]),
            patch.object(resources.time, "sleep"),
        ):
            sampler = resources.Sampler(42)
            report = sampler.sample(2)
            sampler.close()
        open_process.assert_called_once_with(42)
        proc.close.assert_called_once()
        gpu.close.assert_called_once()
        summary = report["summary"]
        self.assertAlmostEqual(summary["cpu_pct"]["mean"], 100 / 12)
        self.assertEqual(summary["cpu_pct"]["peak"], 9.375)
        self.assertEqual(summary["ram_mib"]["peak"], 50)
        self.assertEqual(summary["gpu_pct"], dict(mean=0.0, peak=0.0, count=1))
        self.assertEqual(summary["system_gpu_pct"]["mean"], 40)

    def test_system_gpu_deltas(self):
        def row(number, case, values):
            samples = [dict(interval_s=1, cpu_pct=None, ram_mib=None, gpu_pct=None, system_gpu_pct=v) for v in values]
            data = dict(samples=samples, summary=resources.summarize_samples(samples))
            return dict(round=number, case=case, resources=data)

        rows = [
            row(1, "balanced", [60.5]),
            row(2, "baseline", [40]),
            row(1, "baseline", [60]),
            row(2, "balanced", [39, 40]),
            row(3, "baseline", [20, None]),
            row(3, "balanced", [30]),
            row(1, "quality", [70, None]),
        ]
        self.assertEqual(runner.system_gpu_deltas(rows), {"balanced": [0.5, -0.5]})
        self.assertEqual(runner.system_gpu_deltas([rows[0]]), {})
        report = runner.resource_summary(rows)
        line = next(line for line in report if line.startswith("balanced"))
        self.assertEqual(line.split()[-3:], ["+0.00", "[-0.50,+0.50]", "2"])

    def test_all_profile_report(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            settings = dict(hz=165, rounds=2, offscreen=False, animation_profile="all")
            (path / "settings.json").write_text(json.dumps(settings))
            rows = []
            for i in (1, 2):
                for case in runner.PROFILE_CASES:
                    baseline = case == "baseline"
                    sample = dict(
                        interval_s=1,
                        cpu_pct=None if baseline else i,
                        ram_mib=None if baseline else 40 + i,
                        gpu_pct=None,
                        system_gpu_pct=None,
                    )
                    readings = dict(
                        samples=[sample], summary=resources.summarize_samples([sample]), gpu_error="PDH unavailable"
                    )
                    game = dict(xid=None, **frame_stats([3, 4], 165))
                    rows.append(dict(case=case, round=i, game=game, resources=readings))
            (path / "results.json").write_text(json.dumps(rows))
            report = runner.summarize(runner.load_results(path))
            self.assertIn("PDH unavailable", report)
            for case in runner.PROFILES:
                line = next(line for line in report.splitlines() if line.startswith(case))
                self.assertEqual(line.split()[1:7], ["1.50", "2.00", "n/a", "n/a", "41.50", "42.00"])
            (path / "results.json").write_text(json.dumps(rows[:-1]))
            with self.assertRaisesRegex(ValueError, "Missing"):
                runner.load_results(path)

    def test_baseline_gpu_recovers_without_overlay(self):
        gpu = Mock()
        gpu.read.side_effect = [None, OSError("counter missing"), (None, 51)]
        with patch.object(resources, "_Gpu", return_value=gpu), patch.object(resources.time, "sleep"):
            sampler = resources.Sampler(None)
            result = sampler.sample(2)
            sampler.close()
        self.assertEqual(result["gpu_error"], "counter missing")
        self.assertEqual(result["summary"]["system_gpu_pct"]["count"], 1)
        self.assertEqual(result["summary"]["system_gpu_pct"]["mean"], 51)
        for field in ("cpu_pct", "ram_mib", "gpu_pct"):
            self.assertIsNone(result["summary"][field]["mean"])

    def test_capture_samples_during_presentmon(self):
        args = Mock(hz=165, presentmon="PresentMon.exe")
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "capture.csv"
            path.write_text("ProcessID,SwapChainAddress,msBetweenPresents\n" + "3,1,5\n" * 601)
            with patch.object(runner, "WINDOWS", True), patch.object(runner.subprocess, "Popen") as start:
                process = start.return_value.__enter__.return_value
                process.wait.return_value = 0
                process.poll.return_value = 0

                def sample():
                    start.assert_called_once()
                    process.wait.assert_not_called()

                measure = Mock(side_effect=sample)
                result = runner.capture(args, path, 3, measure)
                measure.assert_called_once()
                self.assertEqual(result["frames"], 600)
                process.kill.assert_not_called()
                process.poll.return_value = None
                with self.assertRaisesRegex(ValueError, "sampling failed"):
                    runner.capture(args, path, 3, Mock(side_effect=ValueError("sampling failed")))
                process.kill.assert_called_once()

    def test_monitor(self):
        listing = "DP-2  2560x1440 scale 1  164.998 Hz (primary)\nDP-3  1920x1080 scale 1  144.001 Hz\n"
        self.assertEqual(runner.display_rate(listing, None), 164.998)
        self.assertEqual(runner.display_rate(listing, "DP-3"), 144.001)
        with self.assertRaises(ValueError):
            runner.display_rate(listing, "missing")

    def test_shared_present_time(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "frames.csv"
            header = "frametime,xid,skips,shared_ust,missing_ust,backwards_ust\n"
            path.write_text(header + "6.061,0x420003c,0,580,0,0\n" * 494)
            report = runner.frames(path, 165)
            self.assertEqual(report["shared_ust"], 580)
            self.assertEqual(report["frames"], 494)
            self.assertAlmostEqual(report["seconds"], 2.994134)
            path.write_text(header + "6.061,0x420003c,0,580,0,1\n")
            with self.assertRaises(ValueError):
                runner.frames(path, 165)

    def test_intervals(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "frames.csv"
            path.write_text("frametime,xid,skips\n" + "4,0x2,0\n" * 998 + "9,0x2,2\n12,0x2,2\n")
            frames = runner.frames(path, 240)
            self.assertEqual(frames["p99"], 4)
            self.assertEqual(frames["p999"], 9)
            self.assertEqual(frames["worst"], 12)
            self.assertEqual(frames["over_two_pct"], 0.2)
            self.assertEqual(frames["skipped"], 2)
            path.write_text("frametime,xid,skips\nnan,0x1,0\n")
            with self.assertRaises(ValueError):
                runner.frames(path, 240)

    def test_presentmon_headers(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "probe.csv"
            for key in ("MsBetweenPresents", "msBetweenPresents"):
                with self.subTest(key=key):
                    path.write_text(
                        f"ProcessID,SwapChainAddress,msInPresentAPI,{key}\n"
                        "a,s,0.1,0\na,s,0.2,4\na,s,0.3,5\na,y,0.4,30\nb,s,0.5,40\n"
                    )
                    result = runner.frames(path, 240, True)
                    self.assertEqual(result["frames"], 2)
                    self.assertEqual(result["median"], 4.5)
            path.write_text("ProcessID,SwapChainAddress,msInPresentAPI\na,s,0.1\n")
            with self.assertRaisesRegex(ValueError, "PresentMon CSV missing column.*--v1_metrics"):
                runner.frames(path, 240, True)

    def test_custom_csv(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "capture.csv"
            path.write_text("capture metadata\nframe, ms\n1, 4.0\n2, 12.0\n")
            report = frame_stats(read_column(path, "ms"), 240)
            self.assertEqual(report["median"], 8)
            self.assertEqual(report["over_two_pct"], 50)
            with self.assertRaisesRegex(ValueError, "missing column"):
                list(read_column(path, "unknown"))

    def test_compare(self):
        rows = []
        for i in range(3):
            for index, case in enumerate(runner.CASES):
                rows.append(
                    dict(
                        trial=case,
                        case=case,
                        round=i,
                        game=dict(
                            p99=4 + i + index,
                            frames=2000,
                            skipped=0,
                            xid="0x1",
                            median=4,
                            p999=9,
                            worst=12,
                            over_1_5_pct=0.3,
                            over_two_pct=0.2,
                        ),
                    )
                )
        self.assertIn("+4.000", runner.summarize(rows))

    def test_display_changes(self):
        main = dict(
            name="DP-2",
            refreshRate=165,
            vrr=True,
            directScanoutTo="0",
            directScanoutBlockedBy=["USER", "CANDIDATE"],
        )
        side = dict(name="DP-3", refreshRate=144)
        second = dict(main, directScanoutBlockedBy=["CANDIDATE", "USER"])
        rows = [dict(monitors=[main, side]), dict(monitors=[side, second])]
        self.assertEqual(runner.display_changes(rows), [])
        second["directScanoutBlockedBy"] = ["USER"]
        changes = runner.display_changes(rows)
        self.assertEqual(len(changes), 1)
        self.assertIn("DP-2 directScanoutBlockedBy", changes[0])
        second["vrr"] = False
        self.assertIn("DP-2 vrr", runner.display_changes(rows)[1])
        self.assertEqual(runner.display_changes([dict(monitors=None)]), [])

    def test_overlay_summary(self):
        rows = []
        for seconds, cost in [(2, 0.2), (4, 0.4), (8, 1.0)]:
            metrics = dict(
                measured_ms=seconds * 1000,
                ticks=120 * seconds,
                plugins={"a": dict(paints=2 * seconds)},
                decode=dict(p99_ms=0.01),
                dispatch=dict(p99_ms=cost, max_ms=cost + 1),
            )
            rows.append(dict(case="updates", overlay=metrics))
        lines = runner.summarize(rows).splitlines()
        self.assertEqual(lines[2].split(), ["updates", "3", "120.0", "0.010", "0.400", "2.000", "2.0"])
        self.assertIn("Offscreen only", lines[-1])

    def test_saved_capture(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            settings = dict(hz=165, rounds=1, offscreen=False)
            (path / "settings.json").write_text(json.dumps(settings))
            rows = []
            for case in runner.CASES:
                rows.append(dict(case=case, trial=f"01-{case}", round=1, game=dict(xid="0x1")))
                (path / f"01-{case}.csv").write_text("frametime,xid,skips\n6.06,0x1,0\n12.10,0x1,0\n")
            original = json.dumps(rows)
            (path / "results.json").write_text(original)
            result = runner.load_results(path)
            self.assertEqual(result[0]["game"]["over_1_5_pct"], 50)
            self.assertEqual(result[0]["game"]["over_two_pct"], 0)
            self.assertEqual((path / "results.json").read_text(), original)
            rows[-1] = rows[0]
            (path / "results.json").write_text(json.dumps(rows))
            with self.assertRaisesRegex(ValueError, "duplicate"):
                runner.load_results(path)

    def test_all_widgets(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            runner.enable_all_widgets(path)
            config = json.loads((path / "plugins-preview.json").read_text())
            widgets = config[(runner.ROOT / "plugins").as_posix()]
            self.assertEqual(set(widgets), {"scoreboard", "shots", "velocity", "demos", "session", "rivals"})
            self.assertTrue(all(w["enabled"] for w in widgets.values()))
        metrics = dict(invalid=0, disconnects=0, plugins={}, ticks=600, tick_span_ms=59999, visible=True)
        runner.validate(metrics, "listener", 60, all_widgets=True)
        for name in widgets:
            metrics["plugins"][name] = dict(error="", visibleInMatch=True, hidden=False, updates=1, paints=3, animations=1)
        runner.validate(metrics, "animated", 60, all_widgets=True)
        metrics["plugins"]["demos"]["animations"] = 0
        runner.validate(metrics, "updates", 60, all_widgets=True)
        with self.assertRaisesRegex(ValueError, "No animation triggers recorded for demos"):
            runner.validate(metrics, "animated", 60, all_widgets=True)
        metrics["plugins"]["demos"]["animations"] = 1
        metrics["plugins"]["velocity"]["hidden"] = True
        with self.assertRaisesRegex(ValueError, "all six"):
            runner.validate(metrics, "animated", 60, all_widgets=True)

    def test_incomplete(self):
        metrics = dict(invalid=0, disconnects=0, plugins={}, ticks=1, visible=True)
        with self.assertRaises(ValueError):
            runner.validate(metrics, "listener", 60)
        metrics.update(ticks=600, tick_span_ms=59999)
        with self.assertRaisesRegex(ValueError, "No widgets enabled"):
            runner.validate(metrics, "animated", 60)
        metrics["plugins"] = {"scoreboard": {"error": "", "updates": 0}}
        with self.assertRaisesRegex(ValueError, "lost focus"):
            runner.validate(dict(metrics, focus_losses=1), "static", 60)
        with self.assertRaisesRegex(ValueError, "No widget changes"):
            runner.validate(metrics, "animated", 60)


if __name__ == "__main__":
    unittest.main()
