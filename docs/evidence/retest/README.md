# N8 corrective pass

**Release remains blocked.** The seeded regression gates passed. The profile and input hashes, sample counts, settings, latency and flush lengths were held constant. Human listening and a dedicated reference-machine repeat are pending. This is a review of DSP changes, with no host qualification or release authorization.

[Original results](../../validation.md) · [Protocol](../README.md) · [Consumer build](machine.json) · [Joint review build](review-machine.json)

## Which checkout produced each result?

- [Mixture rows](matrix.csv) and [three-seed summaries](summary.csv) use noise1 `6f27a0ad2caf86d71bafcf08a49355fe46e98104` with the existing merged Plugkit pin `fd49d9a653297f2688f19caa9c3724c5ba457dcf`. These results are reproducible before any dependency merge. They do not incorporate the proposed detector changes.
- [Tone measurements](hum.csv) and [timing runs](cost.csv) use the same consumer with [Plugkit PR #548](https://github.com/Patrick-M-Bourget/plugkit/pull/548) at `e206f01e800af344c8b698bdd0e38dec6e150893`. This test-only build used a separate checkout and the explicit source override. The committed consumer pin stays on main. A reviewed pin update and integration rerun are still needed after that dependency merges.

The joint run also repeated all 1,776 mixtures. Replace the gated and adaptive rows with the [216 joint measurements](review-matrix.csv) and [72 summaries](review-summary.csv), preserving row order. The other 1,560 rows and 520 summaries are identical, including rendered audio hashes in the raw rows. Both builds pass 288 checks and report 304 additional points. SHA-256 of the complete joint matrix is `f4827c74475abaf5a46e51ee022839ba05c77f4ccd99d00ebb26d99965041de3` and of its summary is `abef000f404ccf7248221f9f68b74985f8e31346173e206709cfb49ae350837c`.

## Changes and limits

The detector links channels and reads the post-Hum signal delayed by exactly the prepared FFT latency. It ignores the startup zeros, then initializes its baseline from the first 40 ms of actual samples. Onsets within that interval get no special protection. The next stages preserve the Hum result and leave the Learn input untouched.

1. Compare 1 ms and 80 ms power. A rise from three to seven times the baseline progressively reduces spectral correction by up to 65% with a 25 ms release. The expander keys from that result.
2. When 5 ms power exceeds 3.5 times baseline, remember its peak for up to 400 ms after the last trigger. As energy drops from 75% to 25% of peak, restore up to 90% of the low/mid residual, using a 3.5 kHz one-pole filter, an 8 ms rise and a 200 ms return. This depends on actual spectral correction, the requested Amount and an active expander. It leaves expansion alone with a missing profile or zero Amount in settled operation. Reset clears the detector, filter and reference delay.
3. Record the two actual mixture weights in the offline probe, alongside the spectral, notch and gate decisions. Apply them to the two independent stems with the same filter and initial conditions. Compare the mixture against the uninstrumented Engine as before.

These are engineering choices for review. An energy rise may also be a burst of noise. Protection can retain noise under the note and briefly after it. The new returnPause column measures the final 200 ms of the mixture separately. The original 250–400 ms pause, attack labels, tail intervals and decision thresholds are unchanged.

| Synthetic screen | Original | Corrective run |
| --- | ---: | ---: |
| Studio attacks over 2 dB p95 at +10/+20 dB | 8/48 | 0/48 |
| Worst Studio Wiener p95 | 2.857 dB | 0.962 dB |
| Worst Studio subtraction p95 | 2.288 dB | 0.734 dB |
| Combined median tail losses over 2 dB | 42/48 | 0/48 |
| Largest combined median tail change | 6.987 dB | 1.958 dB |
| Adaptive steady mains below 15 dB | 1/12 | 0/12 with #548 |
| Rates failing the gated hold screen | 4/6 | 0/6 with #548 |

The 1,776 measurements yield 592 operating points. All 288 thresholded points pass, with 304 report-only points. All dry/bypass pairs match, removed null peak is zero and maximum mixture reconstruction RMS is below 5.44e−9 FS. The original second attack at 48 kHz, Studio Wiener, +10 dB pink, seed 20261218 changed by 0.988 dB versus 2.871 dB before. Full-amount same-source denoising delivered 3.28–6.50 dB median reduction in initial pauses and 3.30–6.61 dB in returning pauses. Quiet probes retained 0 dB pause change. The 50% default remains gentler.

**Listen for background returning during decays.** On soft 44.1 kHz pink noise at +20 dB, median reduction under the target fell from 5.19 to 1.27 dB while tail loss improved from 4.30 to 1.62 dB. Across all chain cells the smallest median overlap reduction is 1.05 dB. Some soft chain p95 attacks still change by up to 3.17 dB. The 2 dB attack gate belongs to isolated denoising. Standalone spectral processing can still change quiet tails by up to 4.96 dB median. The chain tail gate does not apply to that path. These limitations need listening review.

The proposed shared detectors integrate at least one rounded mains cycle, improving phase independence at high rates. Read intervals increase to about 17–20 ms for 60/50 Hz, so check short notes and changes of pitch. Settled notch designs are reused. Across 192 tone cases, adaptive steady reduction reached 26.36–27.92 dB with acquisition by 0.343 s. Sweep tail reduction stayed above 17 dB. After silence the first movement was on the third qualifying window and settling within 2 Hz on the fourth. Approaching −60 dBFS from the quiet and loud sides produced 30.02 and 0.02 dB attenuation respectively at every rate. Maximum wanted-note loss in the gated probes was 0.087 dB or less. No real-instrument claim follows from a sine test.

## Runtime decision

**Fail on this machine.** With 48 kHz and 128 frames, synchronized processors exceeded the 2.667 ms deadline on 4,503 of 405,000 callbacks. All 18 paced intervals had misses. Eight intervals also missed the p99 limit of less than 70% of budget. Zero all-silent channel blocks were detected. This harness measures callback elapsed time, with no hardware dropout counter.

| Workload | Editor | Range of p99 across three runs, % of deadline | Misses |
| --- | --- | ---: | ---: |
| 8 mono Live | closed | 47.06–52.72 | 17 |
| 8 mono Live | open | 67.66–69.61 | 139 |
| 4 stereo Monitor | closed | 58.60–77.39 | 159 |
| 4 stereo Monitor | open | 35.49–83.13 | 260 |
| 4 stereo Studio | closed | 115.30–136.52 | 2,697 |
| 4 stereo Studio | open | 85.31–122.90 | 1,231 |

The 324 unpaced single-instance intervals had 102 misses in 17,678,916 callbacks across 33 intervals with zero gaps. Worst p99 was 31.875% of budget. Across both workloads spectral configurations received 30–31 profile replacement requests each after warm-up. Peak estimated prepared memory was 1,740,800 bytes per instance, within 8 MiB. The largest positive heap change was 381,264 bytes across the process including UI and test code. Latencies remained 0, 1,024 and 4,096 samples for Live, Monitor and Studio.

The [first six complete intervals](before-fft.csv) were captured with Plugkit `bb158602043b8fcd51aaa6f49f05bc0b59d9e4db`. We stopped that preliminary run to precompute FFT roots and improve butterfly traversal, then restarted the entire benchmark. The published 342 intervals all use the revised FFT. Machine load varied, so the change from 6,534 aggregate misses in the original report cannot be attributed to the optimization alone. Repeat on a dedicated machine and profile aligned Studio FFT bursts before reconsidering the decision.

## Verification

With the merged pin the consumer passed 61 CTests, five evidence tests, documentation and design checks, plus the Engine ThreadSanitizer and RealtimeSanitizer suites. AU and VST3 passed pluginval and AU passed auval with the existing program index warning. CLAP reported 32 passes, 11 skips and one random invalid-state warning. The optional SDK VST3 validator was unavailable. AAX and standalone were build-only. The joint build passed the five evidence tests and 29 processor tests. The two extra runtime tests verify measurement geometry. Their completion does not override the failed timing criteria.

## Reproduce

Follow the [original protocol](../README.md) from the measured consumer commit. For the pinned matrix use a fresh checkout and the same Engine-only configuration, substituting `--jobs 3` for the survey. Use the new report.py to include the return pause. For the worst observed tradeoff, render each seed 20261217 through 20261219 separately using

```sh
python tests/evidence/evidence.py render build/soft-pink --mode chain --condition soft --source pink --rate 44100 --snr 20 --seed 20261217
python tests/evidence/evidence.py verify build/soft-pink
```

For joint review use disposable checkouts at the exact two commits above. Set KIT to the absolute path of the Plugkit checkout. Only in the disposable consumer checkout, set PLUGKIT_TAG in plugkit.conf to the exact revision of KIT so the manifest verifies the dependency. Keep that provisional pin out of main. On macOS build Release as follows, with the usual dependencies available. The measurement build reused the local JUCE, Catch2 and CLAP source caches.

```sh
cmake -S . -B build-review -G Ninja -DCMAKE_BUILD_TYPE=Release \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DNOISE1_LTO=OFF -DNOISE1_STRIP=OFF \
  -DFETCHCONTENT_SOURCE_DIR_PLUGKIT="$KIT"
cmake --build build-review --target noise1_plugin_tests noise1_reference noise1_probe
export EVIDENCE_BUILD="$PWD/build-review"
mkdir build-review/results
python tests/evidence/evidence.py machine build-review/results/machine.json
python -m unittest discover tests/evidence
python tests/evidence/evidence.py survey build-review/results/matrix.csv --jobs 3
python tests/evidence/tones.py build-review/results/hum.csv
build-review/tests/noise1_plugin_tests
build-review/tests/noise1_plugin_tests '[.aggregate]' >build-review/results/aggregate.log
build-review/tests/noise1_plugin_tests '[.sweep-cost]' >build-review/results/sweep.log
python tests/evidence/report.py build-review/results build-review/results/sweep.log build-review/results/aggregate.log
```

Keep the two machine records distinct. The original generic cpu comparison still lacks a baseline budget target. Neither measurement set uses recordings. Independent reproduction and two-listener held-out review remain pending.
