"""Summarize game frame-time CSVs in milliseconds. First file is the baseline."""

import argparse
import csv
import math
from pathlib import Path
from statistics import median


def frame_stats(intervals, hz):
    """Use the same nearest-rank percentiles for CSV reports and live trials."""
    values = sorted(intervals)
    if not values or not all(math.isfinite(v) and v > 0 for v in values):
        raise ValueError("Invalid frame intervals")
    n = len(values)
    return dict(
        frames=n,
        seconds=sum(values) / 1000,
        median=median(values),
        p99=values[math.ceil(0.99 * n) - 1],
        p999=values[math.ceil(0.999 * n) - 1],
        worst=values[-1],
        # Timestamp jitter can put a double-refresh gap slightly below 2x.
        over_1_5_pct=100 * sum(v > 1500 / hz for v in values) / n,
        over_two_pct=100 * sum(v > 2000 / hz for v in values) / n,
    )


def read_column(path, column):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.reader(stream, skipinitialspace=True)
        header = next((row for row in rows if column in row), None)
        if header is None:
            raise ValueError(f"missing column {column}")
        index = header.index(column)
        for row in rows:
            if row:
                yield float(row[index])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="+")
    parser.add_argument("--column", default="frametime")
    parser.add_argument("--hz", type=float, default=240)
    args = parser.parse_args()
    if not math.isfinite(args.hz) or args.hz <= 0:
        parser.error("hz must be positive")
    baseline = None
    print("file | frames | median ms | p99 ms | p99.9 ms | delta p99 ms | >2 budgets")
    for path in args.files:
        try:
            stats = frame_stats(read_column(path, args.column), args.hz)
        except (OSError, ValueError, IndexError, csv.Error) as error:
            parser.error(f"{path}: {error}")
        p99 = stats["p99"]
        if baseline is None:
            baseline = p99
        print(
            f"{path.name} | {stats['frames']} | {stats['median']:.3f} | {p99:.3f} | "
            f"{stats['p999']:.3f} | {p99 - baseline:+.3f} | {stats['over_two_pct']:.3f}%"
        )


if __name__ == "__main__":
    main()
