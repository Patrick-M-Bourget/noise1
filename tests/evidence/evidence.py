"""Seeded noise1 offline evidence. All paths below are synthetic only."""
import argparse
import csv
import hashlib
import json
import os
import platform
import struct
import subprocess
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
BUILD = Path(os.getenv("EVIDENCE_BUILD", ROOT / "build")).resolve()
RATES = (44100, 48000, 88200, 96000, 176400, 192000)
SEEDS = (20261217, 20261218, 20261219)
MODES = ("dry", "static", "gated", "adaptive", "denoise", "expand", "chain")


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def encoded(obj):
    return json.dumps(obj, allow_nan=False, sort_keys=True, indent=2).encode()


def machine():
    def git(path, *args):
        return subprocess.check_output(["git", "-C", path, *args], text=True).strip()

    pin = (ROOT / "plugkit.conf").read_text()
    cache = (BUILD / "CMakeCache.txt").read_text()
    keys = ("CMAKE_BUILD_TYPE", "CMAKE_CXX_FLAGS", "CMAKE_CXX_FLAGS_RELEASE",
            "CMAKE_OSX_ARCHITECTURES", "plugkit_SOURCE_DIR", "CMAKE_CXX_COMPILER")
    fields = {s.split(":")[0]: s.split("=", 1)[1] for s in cache.splitlines()
              if s.split(":")[0] in keys}
    kit = git(fields.pop("plugkit_SOURCE_DIR"), "rev-parse", "HEAD")
    check("PLUGKIT_TAG=" + kit in pin.splitlines(), "pin")
    compiler = Path(fields.pop("CMAKE_CXX_COMPILER")).name
    for file in (BUILD / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"):
        for line in file.read_text().splitlines():
            if line.startswith(("set(CMAKE_CXX_COMPILER_ID ", "set(CMAKE_CXX_COMPILER_VERSION ")):
                compiler += " " + line.split('"')[1]
    cpu = platform.processor()
    if platform.system() == "Darwin":
        cpu = subprocess.check_output(["sysctl", "-n", "machdep.cpu.brand_string"], text=True).strip()
    return dict(commit=git(ROOT, "rev-parse", "HEAD"), pin=kit, config=digest(pin.encode()),
                os=platform.platform(), cpu=cpu, compiler=compiler, flags=fields,
                numpy=np.__version__, format="Engine stereo float32")


def case(rate=48000, seed=SEEDS[0], source="white", snr=10, mode="denoise",
         quality=1, algorithm=0, amount=100, condition="same", hz=60):
    return dict(rate=rate, seed=seed, source=source, snr=snr, mode=mode, quality=quality,
                algorithm=algorithm, amount=amount, condition=condition, hz=hz)


def validate(c):
    limits = dict(rate=RATES, seed=SEEDS, source=("white", "pink"), snr=(0, 10, 20),
                  mode=MODES, quality=(0, 1, 2), algorithm=(0, 1), amount=(50, 100),
                  condition=("same", "different", "raised", "quiet", "soft"), hz=(50, 60))
    check(isinstance(c, dict) and c.keys() == limits.keys(), "case")
    for k, domain in limits.items():
        check(type(c[k]) is type(domain[0]) and c[k] in domain, k)
    check(c["quality"] or c["mode"] not in ("chain", "denoise"), "Live cannot learn")


def rms(x):
    return np.sqrt(np.mean(np.square(x, dtype=np.float64))) if x.size else 0.


def db(a, b):
    return float(20 * np.log10(a / b)) if min(a, b) > 0 else None


def noise(rng, n, colour):
    x = rng.normal(size=(2, n))
    if colour == "pink":
        f = np.arange(n // 2 + 1)
        x = np.fft.irfft(np.fft.rfft(x) / np.sqrt(np.maximum(f, 1)), n)
    return x / rms(x)


def fixture(c):
    rate, colour = c["rate"], c["source"]
    rng = np.random.default_rng(c["seed"])
    capture = noise(rng, 3 * rate, colour)
    other = "pink" if colour == "white" else "white"
    b = noise(rng, 2 * rate, other if c["condition"] == "different" else colour)
    t = np.arange(2 * rate) / rate
    # One second labelled overlap. Two separate decays with bends, frication and bursts.
    s = np.zeros_like(b)
    for start, strength in ((.5, 1), (1., .28)):
        j = (t >= start) & (t < start + .5)
        u = t[j] - start
        tone = sum(np.sin(2*np.pi*(hz*u + 6*u*u)) for hz in (120, 127, 997))
        frication = rng.normal(size=(2, len(u)))
        s[:, j] = strength * (np.exp(-10*u) * tone + frication *
                              (.16*((u > .18) & (u < .26)) + .6*(u < .006)))
    active = slice(rate//2, 3*rate//2)
    s *= .05 / rms(s[:, active])
    b *= .05 * 10**(-c["snr"]/20) / rms(b[:, active])
    capture *= rms(b[:, active])
    if c["condition"] == "raised":
        b *= 2
    if c["condition"] == "quiet":
        b *= .001
    gain = 10**(-3.01/20) / max(np.max(abs(x)) for x in (s, b, s+b, capture))
    if c["condition"] == "soft":
        gain *= .025
    return [np.asarray(x * gain, dtype="<f4") for x in (capture, s, b)], float(gain)


def invoke(c, audio, route=0, probe=True, block=512):
    capture, s, b = audio
    mode = c["mode"]
    hum = {"static": 1, "gated": 2, "adaptive": 3, "chain": 1}.get(mode, 0)
    amount = c["amount"] if mode in ("denoise", "chain") else 0
    args = [c["rate"], s.shape[1], c["quality"], hum, c["hz"], c["algorithm"],
            amount, int(mode in ("expand", "chain")), route, block]
    stem = "noise1_probe" if probe else "noise1_reference"
    exe = BUILD / "tests" / (stem + (".exe" if os.name == "nt" else ""))
    data = b"".join(np.asarray(x, dtype="<f4").tobytes() for x in (audio if amount else (s, b)))
    p = subprocess.run([exe, *map(str, args)], input=data, capture_output=True)
    check(p.returncode == 0, p.stderr[-180:])
    log = p.stderr.decode().splitlines()
    counts = list(map(int, log.pop().split())) if probe else []
    latency, flush, length = map(int, log.pop().split())
    check(latency == (0, 1024, 4096)[c["quality"]] and flush >= latency, "delay")
    check((length > 0) == bool(amount) and length <= 65536, "profile")
    out = np.frombuffer(p.stdout[length:], "<f4").reshape(3 if probe else 1, *s.shape)
    check(np.isfinite(out).all(), "finite")
    if probe:
        check(all((x > 0 or not expected) for x, expected in
                  zip(counts, (bool(amount), bool(args[7]), hum in (2, 3)))), f"missing gain trace {counts}")
    return out, dict(profile=digest(p.stdout[:length]) if length else None, latency=latency,
                     flush=flush, trace=counts, arguments=args), np.array([row.split() for row in log], float)


def score(rate, s, b, y, target, residual):
    reconstruction = float(rms(y-target-residual))
    check(reconstruction <= 1e-5, "attribution")
    active = slice(rate//2, 3*rate//2)
    pause = slice(rate//4, rate//2 - rate//10)
    late = slice(round(1.8*rate), None)
    tails = np.r_[int(.88*rate):rate, int(1.38*rate):int(1.5*rate)]
    attacks = []
    for start in (rate//2, rate):
        k = slice(start, start + round(.012*rate))
        attacks.append(db(abs(s[:, k]).max(), abs(target[:, k]).max()))
    return dict(reconstruction=reconstruction, pause=db(rms(b[:, pause]), rms(y[:, pause])),
                returnPause=db(rms(b[:, late]), rms(y[:, late])),
                overlap=db(rms(b[:, active]), rms(residual[:, active])),
                loss=db(rms(s[:, active]), rms(target[:, active])),
                tail=db(rms(s[:, tails]), rms(target[:, tails])),
                attacks=attacks, error=float(rms(y-s)), activeSNR=db(rms(s[:, active]), rms(b[:, active])))


def wav(x, rate):
    data = np.asarray(x.T, dtype="<f4").tobytes()
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36+len(data), b"WAVE", b"fmt ", 16,
                       3, 2, rate, 8*rate, 8, 32, b"data", len(data)) + data


def run(c, export=False):
    validate(c)
    audio, gain = fixture(c)
    capture, s, b = audio
    out, info, _ = invoke(c, audio)
    y, target, residual = out
    metrics = score(c["rate"], s, b, *out)
    dry = s + b
    ref, meta, _ = invoke(c, audio, probe=False)
    check(meta["profile"] == info["profile"] and np.array_equal(ref[0], y), "shipping Engine")
    removed = invoke(c, audio, 1, False)[0][0]
    bypass = invoke(c, audio, 2, False)[0][0]
    check(np.array_equal(dry, bypass), "bypass")
    metrics["nullPeak"] = float(np.max(abs(dry-y-removed)))
    check(metrics["nullPeak"] <= 1e-6, "removed")
    streams = dict(capture=capture, wanted=s, background=b, dry=dry, wet=y,
                   removed=removed, bypass=bypass, target=target, residual=residual)
    files = {k+".wav": wav(x, c["rate"]) for k, x in streams.items()}
    if not export:
        return metrics, info, gain, {k: digest(v) for k, v in files.items()}
    doc = dict(schema=1, authorization="generated", split="synthetic", session="seed-"+str(c["seed"]),
               channels=["left", "right"], offsets=[0, 0], calibration=gain, rate=c["rate"],
               capture=[0, capture.shape[1]], samples=s.shape[1], W=info["latency"], H=info["latency"]//2,
               case=c, settings="v2 linked onset and decay protection, unity full-wet Q12 depth30 x4 hysteresis3 gate-60 sensitivity0 floor12 factor1 gentle",
               metrics=metrics, machine=machine(), hashes={k: digest(v) for k, v in files.items()}, **info)
    return files, doc


def render(root, c):
    files, doc = run(c, True)
    root.mkdir(parents=True, exist_ok=True)
    for name, data in {**files, "manifest.json": encoded(doc)}.items():
        with (root / name).open("xb") as f:
            f.write(data)


def verify(root):
    with (root/"manifest.json").open("rb") as f:
        raw = f.read(65537)
    check(len(raw) <= 65536, "manifest size")
    def unique(pairs):
        check(len(dict(pairs)) == len(pairs), "duplicate key")
        return dict(pairs)
    doc = json.loads(raw, object_pairs_hook=unique)
    check(isinstance(doc, dict) and "case" in doc, "manifest")
    files, expected = run(doc["case"], True)
    for name, data in files.items():
        with (root/name).open("rb") as f:
            check(f.read(len(data)+1) == data, name)
    check(encoded(doc) == encoded(expected), "manifest mismatch")


def matrix():
    for rate in RATES:
        for seed in SEEDS:
            for source in ("white", "pink"):
                for snr in (0, 10, 20):
                    for quality in (1, 2):
                        for alg in (0, 1):
                            for amount in (50, 100):
                                yield case(rate, seed, source, snr, "denoise", quality, alg, amount)
                            if snr == 10:
                                yield case(rate, seed, source, snr, "denoise", quality, alg, 100, "quiet")
                                if rate == 48000:
                                    for cond in ("raised", "different"):
                                        yield case(rate, seed, source, snr, "denoise", quality, alg, 100, cond)
                    for mode in ("expand", "chain"):
                        yield case(rate, seed, source, snr, mode)
                        if snr == 20:
                            yield case(rate, seed, source, snr, mode, condition="soft")
                    for mode in ("dry", "static", "gated", "adaptive"):
                        yield case(rate, seed, source, snr, mode)


def row(c):
    m, info, gain, hashes = run(c)
    a, b = m.pop("attacks")
    return dict(**c, **m, attack1=a, attack2=b, profile=info["profile"],
                latency=info["latency"], flush=info["flush"], gain=gain, **hashes)


def survey(path, jobs):
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(jobs) as pool, path.open("x", newline="") as f:
        for i, result in enumerate(pool.map(row, matrix())):
            if i == 0:
                writer = csv.DictWriter(f, result.keys(), lineterminator="\n")
                writer.writeheader()
            writer.writerow(result)
            f.flush()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["render", "verify", "survey", "machine"])
    parser.add_argument("path", type=Path)
    parser.add_argument("--jobs", type=int, choices=range(1, 9), default=1)
    for name, default in case().items():
        parser.add_argument("--"+name, type=type(default), default=default)
    args = parser.parse_args()
    if args.command == "render":
        render(args.path, {k: getattr(args, k) for k in case()})
    elif args.command == "verify":
        verify(args.path)
    elif args.command == "survey":
        survey(args.path, args.jobs)
    else:
        with args.path.open("xb") as f:
            f.write(encoded(machine()) + b"\n")


if __name__ == "__main__":
    main()
