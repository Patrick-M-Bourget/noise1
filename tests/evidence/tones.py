"""Deterministic tone, gate and acquisition references independent of the DSP."""
import csv
import sys
from pathlib import Path

import numpy as np

from evidence import RATES, case, check, db, invoke, rms


def projection(x, phase):
    return abs(np.mean(x[0] * np.exp(-1j * phase)))


def tone(rate, mode, name, start, phase, b, s=None, block=256):
    c = case(rate, mode=mode, quality=0, hz=start)
    x = np.zeros_like(b) if s is None else s
    x, b = [np.tile(v, (2, 1)).astype("<f4") for v in (x, b)]
    (y, wanted, spill), _, trace = invoke(c, (None, x, b), block=block)
    error = rms(y-wanted-spill)
    check(error <= 1e-5, "attribution")
    tail = slice(-int(1.5*rate), None)
    p = phase[tail]
    return dict(rate=rate, mode=mode, scenario=name, start=start,
                full=db(projection(b, phase), projection(spill, phase)),
                tail=db(projection(b[:, tail], p), projection(spill[:, tail], p)),
                wanted=db(rms(x[:, tail]), rms(wanted[:, tail])),
                residual=float(rms(y-x)), reconstruction=float(error),
                acquire=None, silent=None, firstMove=None, resumed=None, expected=None), trace


def rows(rate):
    for hz in (50, 60):
        t = np.arange(3*rate)/rate
        phase = 2*np.pi*hz*t
        mains = sum(.05/k*np.sin(k*phase) for k in range(1, 5))
        for mode in ("static", "adaptive"):
            row, trace = tone(rate, mode, f"mains{hz}", hz if mode == "static" else 110-hz,
                              phase, mains, .02*np.sin(2*np.pi*997*t))
            if mode == "adaptive":
                found = trace[(np.abs(trace[:, 1]-hz) <= 2) & (trace[:, 2] >= .5)]
                if len(found):
                    row["acquire"] = found[0, 0]/rate
            yield row
    t = np.arange(10*rate)/rate
    for name, phase in (("sweep", 2*np.pi*(55*t+2.25*t*t)),
                        ("drift", 2*np.pi*(59*t+.1*t*t))):
        yield tone(rate, "adaptive", name, 60, phase, .04*np.sin(phase))[0]
    # Seven complete scan windows, four silent, seven on the new fundamental.
    w = int(.085*rate+.5)
    t = np.arange(18*w)/rate
    phase = 2*np.pi*np.where(t < 11*w/rate, 50, 70)*t
    x = np.sin(phase)*.05
    x[7*w:11*w] = 0
    parts = 1 if w <= 8193 else 2
    row, trace = tone(rate, "adaptive", "recovery", 60, phase, x, block=w//parts)
    trace = trace[parts-1::parts]
    row["full"] = row["tail"] = None
    row["silent"] = np.max(trace[7:11, 2])
    moving = np.flatnonzero(np.abs(trace[11:, 1]-trace[10, 1]) > .01)
    row["firstMove"] = int(moving[0]+1) if len(moving) else None
    acquired = np.flatnonzero((trace[11:, 2] >= .5) & (np.abs(trace[11:, 1]-70) <= 2))
    row["resumed"] = int(acquired[0]+1) if len(acquired) else None
    yield row
    t = np.arange(3*rate)/rate
    phase = 2*np.pi*60*t
    quiet = 10**(-76/20)*np.sin(phase)
    yield tone(rate, "gated", "below", 60, phase, quiet)[0]
    for level in (-42, -18):
        for angle in (0, .5, 1):
            for hz in (60, 120, 127):
                wanted = 10**(level/20)*np.sin(2*np.pi*hz*t + angle*np.pi)
                yield tone(rate, "gated", f"note{hz}_{level}_{angle}pi", 60, phase, quiet, wanted)[0]
    # Approach the same mid band from both directions. Goertzel reads sine peak.
    for level in (-76, -36):
        x = np.sin(phase)*np.where(t < 1, 10**(level/20), .001)
        yield tone(rate, "gated", f"holdFrom{level}", 60, phase, x)[0]
    for level in (-76, -62, -59, -45):
        row, _ = tone(rate, "expand", f"level{level}", 60, 2*np.pi*1000*t,
                      10**(level/20)*np.sin(2*np.pi*1000*t))
        row["expected"] = min(6, max(0, (-55-level)*.5))
        yield row


def survey(path):
    with path.open("x", newline="") as f:
        for rate in RATES:
            for row in rows(rate):
                if f.tell() == 0:
                    writer = csv.DictWriter(f, row.keys(), lineterminator="\n")
                    writer.writeheader()
                writer.writerow(row)
                f.flush()


if __name__ == "__main__":
    survey(Path(sys.argv[1]))
