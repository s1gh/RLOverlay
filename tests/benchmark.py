"""Exercise the report, file adapters and invalid-run checks without a display."""

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import benchmark as runner
from tools.frametimes import frame_stats, read_column


class Benchmark(unittest.TestCase):
    def test_monitor(self):
        listing = (
            "DP-2  2560x1440 scale 1  164.998 Hz (primary)\nDP-3  1920x1080 scale 1  144.001 Hz\n"
        )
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
            path.write_text(
                "ProcessID,SwapChainAddress,MsBetweenPresents\na,s,0\na,s,4\na,s,5\nb,y,30\n"
            )
            self.assertEqual(runner.frames(path, 240, True)["median"], 4.5)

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
        self.assertEqual(
            lines[2].split(), ["updates", "3", "120.0", "0.010", "0.400", "2.000", "2.0"]
        )
        self.assertIn("Offscreen only", lines[-1])

    def test_saved_capture(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            settings = dict(hz=165, rounds=1, offscreen=False)
            (path / "settings.json").write_text(json.dumps(settings))
            rows = []
            for case in runner.CASES:
                rows.append(dict(case=case, trial=f"01-{case}", round=1, game=dict(xid="0x1")))
                (path / f"01-{case}.csv").write_text(
                    "frametime,xid,skips\n6.06,0x1,0\n12.10,0x1,0\n"
                )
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
