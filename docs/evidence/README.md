# Reproduce the noise1 measurements

The [validation plan](https://github.com/Patrick-M-Bourget/plugkit/blob/noise1-plan/docs/noise1-validation.md) defines proposed thresholds. The data here use generated stereo material only. No recording, learned profile or listening vote is distributed.

## Run

Use the noise1 revision recorded in machine.json for the executables and generators. The reporting script on the review branch reads their outputs. Use the pinned Plugkit checkout from the consumer build, Python 3.12 or newer and the exact NumPy wheel version in tests/evidence/requirements.txt. The measurement machine used Python 3.14.9. Start in a clean consumer checkout with the usual dependencies. The initial build can also use an external checkout at the pin to invoke the harness.

```sh
.deps/plugkit-src/scripts/check.sh build
.deps/plugkit-src/scripts/check.sh test
.deps/plugkit-src/scripts/check.sh docs
.deps/plugkit-src/scripts/check.sh design
.deps/plugkit-src/scripts/check.sh validate
python -m venv build/measure
. build/measure/bin/activate
python -m pip install -r tests/evidence/requirements.txt
python -m unittest discover tests/evidence
mkdir build/results
python tests/evidence/evidence.py machine build/results/machine.json
python tests/evidence/evidence.py render build/results/example --seed 20261217 --mode denoise --snr 10
python tests/evidence/evidence.py verify build/results/example
python tests/evidence/evidence.py survey build/results/matrix.csv --jobs 2
python tests/evidence/tones.py build/results/hum.csv
build/tests/noise1_plugin_tests '[.sweep-cost]' >build/results/sweep.log
build/tests/noise1_plugin_tests '[.aggregate]' >build/results/aggregate.log
python tests/evidence/report.py build/results build/results/sweep.log build/results/aggregate.log
```

For Engine-only reproduction of the quality run, configure a detached checkout at the measurement revision with the existing dependency cache. Confirm the actual checkout under that cache matches the pin. The generator rejects a different pin when writing the machine record. Run the Python commands above with the fresh build.

```sh
cmake -S . -B build -G Ninja -DNOISE1_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DFETCHCONTENT_BASE_DIR="$CACHE" -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build --target noise1_probe noise1_reference
```

On Windows use the Ninja build in a developer environment and the virtual environment’s Scripts/python.exe. Use EVIDENCE_BUILD to select a build other than build. Exact byte verification is local to a revision, compiler, platform and dependency set. Compare signal tolerances across machines. Use a new directory for each run. The CLI rejects overwrites. The measurement commands generate only synthetic inputs. Never point them at private recordings.

## Reading the measurements

Each row of matrix.csv plus machine.json and the fixed protocol below describes one deterministic run. The nine WAV columns are SHA-256 digests of canonical little-endian stereo IEEE float WAVs. To materialize a row pass its first ten columns as named options to render. This writes the nine WAVs and a bounded JSON manifest. Verify regenerates expected outputs, checks the entire WAV including headers, samples and length and compares the entire manifest. Rewriting digests cannot validate a changed sample. CI runs the controls on macOS and Windows. The CSV retains hashes in place of a large audio archive.

- Stereo left/right with independent random channels, zero offsets. PCG64 seeds 20261217–19. The first three seconds are an independent noise-only capture. A separate two-second mixture contains two 500 ms events starting at 0.5 and 1 s. Each has bending 120, 127 and 997 Hz components, a short burst and a frication interval. The second is quieter. These are synthetic probes. They cannot demonstrate intelligibility.
- Both stems and capture get one common calibration gain to cap peak at −3.01 dBFS. The SNR applies to the active second before condition changes. Same uses a new draw. Raised doubles background amplitude. Different exchanges white and pink spectra. Quiet lowers background 60 dB without changing the captured profile. Soft trims the entire setup by about 32 dB to engage expansion during decays. activeSNR records the actual ratio.
- Block 512, unity trim and full wet. Quality 1 Monitor uses W/H 1024/512 and 2 Studio uses 4096/2048. Live 0 skips the FFT. Declared latency L equals W. Flush the Engine’s entire budget, check the leading zeros and retain exactly the input length starting at L. No alignment search. Static uses four harmonics at 60 Hz, Q 12 and depth 30 dB. Gated floor −60 dB, hysteresis 3 dB. Adaptive scans 30–120 Hz. Expand uses Gentle Expansion. Chain is Static, Wiener at full amount, then Gentle Expansion. Denoise alone uses algorithm 0 Wiener or 1 subtraction, sensitivity 0, floor 12 dB, subtraction factor 1. The 50% setting is reported separately. Disabled controls in the CSV have no effect.
- The probe compiles the same Engine with build-directory copies of four pinned headers. It records the actual spectral correction, gate reduction with fixed on-share and run-by-run notch coefficients. It replays these on each stem from the same initial state. The fixed bank is linear. The production reference has no taps. The mixture must match its wet output byte for byte. Separate production passes measure removed and bypass. The survey aborts on a mismatch, incomplete replay, nonfinite sample, RMS reconstruction error above 1e−5 FS, nonexact bypass or removed null peak over 1e−6 FS.
- Positive dB denotes attenuation. Pause compares background to actual wet from 250 to 400 ms. Overlap compares background to attributed background from 0.5 to 1.5 s. Loss compares target to attributed target there. Tail uses the last 120 ms of both events. Attacks use peak over the first 12 ms of each event. Error is whole-render RMS of wet minus wanted in FS. Empty or zero-energy ratios produce no score and cannot pass the reducer. Summary uses the median and range of three seeds per cell, absolute target changes and linear-interpolated p95 across six attacks. A small-sample p95 is a screen, not a population estimate. Results marked report have no acceptance threshold in this run. A failing label identifies the failed gate.
- hum.csv uses deterministic equal channels, Live, blocks of 256 except recovery. Full and tail project onto the exact known phase over the entire signal and last 1.5 s. Mains includes four harmonics with 1/k amplitude and a 997 Hz probe. Sweep and drift cover ten seconds. Acquire is the first observed estimate within 2 Hz at confidence ≥0.5. Recovery uses seven 50 Hz scan windows, four silent, then seven at 70 Hz. FirstMove and resumed distinguish first tracking movement from settling within 2 Hz. Gated notes use two levels, three phases, unison, octave and a nearby tone against −76 dBFS peak hum. The hold probes approach −60 dBFS from either side. Expansion at steady 1 kHz uses an independent hard-knee reference capped at 6 dB. Blank fields are inapplicable.

## Runtime protocol

The opt-in Catch2 workloads use Release processors directly. One visible editor on the first instance represents open. The message thread services timers. This does not measure host compositing. The audio worker feeds deterministic 60 Hz plus noise, 32 adaptive harmonics, expansion and the prepared spectral path. It warms for ten audio seconds and captures three consecutive 60-audio-second intervals rounded up to blocks. All instances start together. Learn runs at startup and the controller requests replacement about every six audio seconds. The last column for requests repeats the configuration total across runs, excluding the initial request. It counts requests, not exact FFT adoption times.

The single-instance sweep is unpaced. The synchronized workload sleeps to the block schedule, with no real-time priority. Median, p95, p99, maximum and synchronized hop maximum (burst) are elapsed microseconds in the processor callbacks. Live has no FFT. The deadline is block/rate. Misses count callbacks taking longer than that budget. Gaps count all-zero output channel blocks after warm-up. Neither is a hardware underrun counter. Prepared is the macOS live malloc byte delta per instance around prepare before editor creation. Growth is the process-wide change since warm-up in bytes, including UI, test and allocator activity. These are estimates. The heap probe is unavailable on Windows. Use an idle dedicated machine, run each command separately and record scheduler and host conditions before a release decision.
