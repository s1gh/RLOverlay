"""Summarize game frame-time CSVs in milliseconds. First file is the baseline."""

import argparse
import csv
import math
from pathlib import Path
from statistics import median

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
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.reader(stream, skipinitialspace=True)
        header = next((row for row in rows if args.column in row), None)
        if header is None:
            parser.error(f"{path}: missing column {args.column}")
        index = header.index(args.column)
        try:
            values = sorted(float(row[index]) for row in rows if row)
        except (ValueError, IndexError):
            parser.error(f"{path}: malformed frame time")
    if not values or not all(math.isfinite(v) and v > 0 for v in values):
        parser.error(f"{path}: expected positive frame times")
    n = len(values)
    p99 = values[math.ceil(n * 0.99) - 1]
    tail = values[math.ceil(n * 0.999) - 1]
    if baseline is None:
        baseline = p99
    spikes = sum(v > 2000 / args.hz for v in values)
    print(
        f"{path.name} | {n} | {median(values):.3f} | {p99:.3f} | "
        f"{tail:.3f} | {p99 - baseline:+.3f} | {spikes / n:.3%}"
    )
