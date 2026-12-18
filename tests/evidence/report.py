"""Reduce raw rows without pooling across operating points."""
import csv
import itertools
import math
import sys
from pathlib import Path

import numpy as np

from evidence import RATES, SEEDS, check, matrix


def write(path, rows):
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, rows[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def summaries(path):
    with path.open() as stream:
        rows = list(csv.DictReader(stream))
    keys = [key for key in next(matrix()) if key != "seed"]
    group = lambda r: tuple(r[key] for key in keys)
    for r, case in zip(rows, matrix(), strict=True):
        check(all(r[k] == str(v) for k, v in case.items()), "incomplete or reordered matrix")
        check(float(r["reconstruction"]) <= 1e-5 and float(r["nullPeak"]) <= 1e-6, "alignment")
        check(r["dry.wav"] == r["bypass.wav"], "bypass")
    for values, items in itertools.groupby(sorted(rows, key=group), group):
        m = dict(zip(keys, values))
        cases = list(items)
        check(tuple(int(r["seed"]) for r in cases) == SEEDS, "seeds")
        fields_to_report = ["pause", "overlap", "loss", "tail", "error", "attack"]
        if "returnPause" in cases[0]:
            fields_to_report.append("returnPause")
        for field in fields_to_report:
            fields = ("attack1", "attack2") if field == "attack" else (field,)
            numbers = [float(r[k]) for r in cases for k in fields]
            check(all(map(math.isfinite, numbers)), "empty or nonfinite score")
            if field in ("loss", "tail", "attack"):
                numbers = list(map(abs, numbers))
            for suffix, x in zip(("Min", "Median", "Max"), np.percentile(numbers, [0, 50, 100])):
                m[field+suffix] = round(float(x), 8)
            if field == "attack":
                m["attack95"] = float(np.percentile(numbers, 95))
        failures = []
        eligible = False
        if m["mode"] == "denoise" and m["amount"] == "100":
            if m["condition"] == "quiet":
                eligible = True
                if m["pauseMin"] < -.1:
                    failures.append("amplification")
            if m["condition"] == "same":
                eligible = True
                if m["pauseMedian"] < 3:
                    failures.append("pause")
                if m["snr"] != "0":
                    if m["lossMedian"] > 1:
                        failures.append("level")
                    if m["attack95"] > 2:
                        failures.append("attack")
        if m["mode"] in ("chain", "expand"):
            eligible = True
            if m["tailMedian"] > 2:
                failures.append("tail")
        m["result"] = "+".join(failures) if failures else ("pass" if eligible else "report")
        yield m


def costs(logs):
    keys = "rate block channels quality count open run latency callbacks median p95 p99 max burst misses gaps prepared growth".split()
    data = {}
    swaps = {}
    for path in logs:
        lines = path.read_text().splitlines()
        check(any("All tests passed" in line for line in lines), str(path))
        for row in csv.reader(lines):
            if not row or row[0] not in ("COST", "SWAPS"):
                continue
            if row[0] == "SWAPS":
                swaps[tuple(map(int, row[1:6]))] = int(row[6])
                continue
            r = {k: float(v) if "." in v else int(v) for k, v in zip(keys, row[1:], strict=True)}
            key = tuple(r[k] for k in ("rate", "block", "quality", "count", "open", "run"))
            check(key not in data, "duplicate cost cell")
            data[key] = r
    for rate, block, q, count, opened, run in itertools.product(RATES, [64, 128, 512], range(3), [1, 4, 8], range(2), [1, 2, 3]):
        if count != 1 and (rate != 48000 or block != 128 or count != (4 if q else 8)):
            continue
        key = (rate, block, q, count, opened)
        r = data.pop((*key, run))
        check(r["latency"] == [0,1024,4096][q] and r["callbacks"] == math.ceil(rate*60/block), "cost geometry")
        r["requestsAfterWarmupAcrossRuns"] = swaps[key]
        r["p99Percent"] = round(r["p99"]*rate/block/1e4, 4)
        r["decision"] = "report" if count == 1 else (
            "pass" if r["p99Percent"] < 70 and not r["misses"] and not r["gaps"] else "fail")
        yield r
    check(not data, "unexpected run")


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    write(folder / "summary.csv", list(summaries(folder / "matrix.csv")))
    if len(sys.argv) > 2:
        write(folder / "cost.csv", list(costs(map(Path, sys.argv[2:]))))
