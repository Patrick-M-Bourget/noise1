# noise1 N8 decision

**No-go for release.** Full-strength Studio changed some attacks by more than the proposed limit. The combined chain shortened wanted decays. Hum tracking and gated behavior also have failing cases. The loaded-machine timing runs exceeded callback deadlines. Independent recording, listening and quiet-machine evidence is still pending. No defaults or DSP have been tuned against these results.

[Reproduction protocol](evidence/README.md) · [Build record](evidence/machine.json) · [1,776 mixtures and hashes](evidence/matrix.csv) · [592 three-seed summaries](evidence/summary.csv) · [192 tone cases](evidence/hum.csv) · [Callback runs](evidence/cost.csv)

## Current signal and processor evidence (2026-12-29, #56)

**N8 remains no-go.** The results below this update, including the original failures and loaded-machine timing, are historical baseline evidence, not measurements at the current revision. The subsequent [DSP retest](evidence/retest/README.md) and the new checks have different measured revisions; neither replaces the baseline files.

Noise1 revision [`a752ac1`](https://github.com/Patrick-M-Bourget/noise1/commit/a752ac13141459827c6604a799980e74386ff431) was measured twice, first with its configured Plugkit pin [`1803a26`](https://github.com/Patrick-M-Bourget/plugkit/commit/1803a2655dd30d3a3375281301a19f44d8ee8652) and then with the merged [Plugkit #680](https://github.com/Patrick-M-Bourget/plugkit/pull/680) dependency [`1daf7f8`](https://github.com/Patrick-M-Bourget/plugkit/commit/1daf7f8e413559a996dd95d6eb6dcd70be02c167) as a temporary source/build override. The actual product pin is still `1803a2655dd30d3a3375281301a19f44d8ee8652`; testing an override is not product adoption.

| Scope | Configured pin | Merged dependency override |
| --- | --- | --- |
| Seeded synthetic matrix, Linux GCC 14.2 / NumPy 2.3.5 | 1,776 cases, 592 summary cells: 288 thresholded passes, 304 report-only, zero failures | Same counts and decisions; 1,560 unaffected rows field/hash-exact, 216 Gated/Adaptive rows changed; 246 previously reviewed subset rows match exactly |
| Production Engine / instrumented comparison | 1,776 exact dry/bypass pairs and matching production/probe output/profile, removed null 0 FS, maximum stem replay error 5.42162e-9 FS | Same exact input/profile/geometry/bypass comparisons and removed null; maximum stem replay error 5.42162e-9 FS |
| Original tone probes | 192 cases, all preregistered numerical gates pass | 192 cases, same decisions; all six recovery first movements at window three and resumption at four; maximum tone stem replay error 5.71925e-9 FS |
| Evidence tests | Five original tests passed; separate Engine lifecycle probe 118 scenarios / 2,571,572 checks | Five original tests passed; independent reviewer verified source/build manifests, raw CSV metrics and reducer, without rerendering the signals |
| Native macOS arm64 processor (not a DAW) | 8/8 cases, 67,325 assertions | 8/8 cases, 67,325 assertions; eight console logs byte-identical to configured-pin run |

Both Linux builds manually compiled the actual standalone Engine and original renderer/probe with documented metadata-only machine-record adaptation. Exact source manifests, commands, CSVs, row comparisons and checksums are in the [configured-pin cloud receipt](https://github.com/Patrick-M-Bourget/noise1/issues/56#issuecomment-8195043777) and [independently reviewed merged-dependency cloud receipt](https://github.com/Patrick-M-Bourget/noise1/issues/56#issuecomment-8199972686). This is within-toolchain evidence, not cross-machine byte equivalence; the configured-pin cloud comparison with an earlier native overlay had different WAV hashes despite unchanged decisions.

The merged-dependency tone results include static attenuation 30.0195–30.0198 dB (wanted change at most 0.003575 dB), adaptive steady attenuation 26.363–27.916 dB (acquisition at most 0.342495 s), gated sustained wanted loss at most 0.086448 dB and maximum expansion curve error 0.00126304 dB. These probes do not establish reliable tracking in arbitrary mixtures. The separate [Plugkit #682](https://github.com/Patrick-M-Bourget/plugkit/issues/682) adaptive false-lock failure has been reproduced at the configured dependency; in the overlapping wanted-harmonic stress fixture, the tracker settled near 119.47 Hz instead of the true 60–62 Hz fundamental, with only 0.01816 dB nearest-rank p50 H1 reduction and near-unity confidence on most readings. The merged shared stage reproduced the wrong lock independently; it limits any broad Adaptive claim.

Preserve the tradeoffs: in the soft 44.1 kHz pink +20 dB chain, median wanted-tail change was 1.622 dB but overlap-noise reduction was only 1.268 dB. Maximum isolated Denoise median absolute tail change was 4.9562 dB (tail metric report-only, not a qualified preservation threshold). Across the matrix, the largest merged-versus-configured-pin Adaptive tail delta was 0.194510 dB and the largest Gated loss delta was 0.040641 dB. Report-only points were not promoted to passes.

The [configured-pin native receipt](https://github.com/Patrick-M-Bourget/noise1/issues/56#issuecomment-8198182568) and [merged-dependency native receipt](https://github.com/Patrick-M-Bourget/noise1/issues/56#issuecomment-8200198417) document five stock processor tests and three disposable test-only cases (not committed to main). At 48 kHz the untouched Monitor case kept Denoise on at 50%, no profile, and passed all 12,288 stereo values as dry input delayed 1,024 samples. The checks also cover pending Quality, reported PDC, bypass, live Hum parameter edits, cancellation, failed capture and profile mismatch/recovery. Live, Monitor and Studio reported 0, 1,024 and 4,096 samples; Live wet plus removed reconstructed aligned input within 1.49012e-8 FS. Three simulated offline blocks per quality matched the wet reference from sample zero with `setNonRealtime(true)`; live audition resumed afterward. Two guard stops interrupted compilation before any test execution in the merged-dependency run; each selector then ran once. Matching console logs do not establish identical audio for every input. The linked receipts contain the exact commands, test-only probe SHA-256 and native manifest (all 37 entries verified).

[#56](https://github.com/Patrick-M-Bourget/noise1/issues/56) is still open. Independent reproduction/review of the scoped synthetic matrix is now recorded, but no external host, wrapper/editor, actual DAW automation or offline bounce, real-recording/listening or reference-machine timing qualification was performed by these checks. No N8 or release sign-off, dependency pin change, or adaptive false-lock resolution is implied.

The following sections retain the original baseline results and their original outstanding-review statements for historical comparison.

## Quality

These results use the proposed [N8 gates](https://github.com/Patrick-M-Bourget/plugkit/blob/noise1-plan/docs/noise1-validation.md#n8--quality-and-cost) on generated signals. Every operating point stays separate. The scripts and measured Engine are at [a53d4e9](https://github.com/Patrick-M-Bourget/noise1/commit/a53d4e980db2d4a88589783e463cac3d83b77c48). Rendering and controls ran from a clean detached worktree. The same compiled processor workload ran from the development tree while these tests were being added. The plan has no agreed release reference machine yet.

| Test | Measured result | Decision |
| --- | --- | --- |
| Static hum | Settled projection fell 30.019–30.020 dB across 50/60 Hz. Maximum 997 Hz level loss 0.004 dB. | Pass on synthetic probes |
| Adaptive hum | Acquisition within 0.343 s. Steady reduction 14.81–27.94 dB. At 48 kHz with 50 Hz mains and a 60 Hz start, 14.806 dB missed the 15 dB minimum. | Fail, 1 of 12 steady cases |
| Adaptive motion | Sweep 15.82–15.89 dB whole, 17.04–18.16 dB tail. Drift 21.55–27.59 whole and 22.85–29.52 dB tail. Zero confidence on silent windows. First movement after three returning windows, within 2 Hz after four. | Pass on these motion and recovery checks |
| Gated hum | Below-threshold attenuation 30.02 dB. Maximum sustained note loss 0.003 dB. The −60 dBFS hold probe retained distinct histories at 44.1/48 kHz. At 88.2/96 kHz both histories approached 30 dB reduction. At 176.4/192 kHz both approached 16–17 dB. | Fail the end-to-end hold screen at four rates. Real instrument validation pending. Omit gated mode from any release candidate until cleared. |
| Gentle Expansion | Maximum steady curve error 0.0013 dB. Normal mixes held it open. On the quieter mixes median absolute tail change was 1.71–1.97 dB. Both attack regions retained energy throughout. | Pass synthetic 0.25 dB curve and 2 dB median tail limits |
| Combined chain | 42 of 48 cells exceeded 2 dB median tail change. Worst 6.99 dB at 192 kHz on soft pink +20 dB. All labelled attack peaks remained nonzero. | Fail. The 120 Hz wanted component overlaps a notch. Do not generalize the isolated expansion result to the chain. |

The hold screen measures output at a fixed input level. The internal detector may cross a threshold as its window changes relative to a cycle. The screen cannot isolate the cause. In particular, it does not prove the comparator itself is wrong.

## Broadband

Across rate, source and SNR cells at 100% Amount, the minimum pause target is 3 dB. The level and attack columns use +10 and +20 dB only. Their limits are 1 dB median absolute wanted change and 2 dB p95 absolute attack change. Each p95 uses two attacks for each of three seeds. Zero dB SNR is stress only for preservation. No Expand contribution enters these results.

| Quality and algorithm | Median pause reduction range | Worst median level change | Worst p95 attack change | Attack failures |
| --- | ---: | ---: | ---: | ---: |
| Monitor Wiener | 4.96–6.29 dB | 0.169 dB | 1.470 dB | 0/24 |
| Monitor subtraction | 3.28–4.55 dB | 0.101 dB | 1.065 dB | 0/24 |
| Studio Wiener | 5.10–6.50 dB | 0.120 dB | 2.858 dB | 5/24 |
| Studio subtraction | 3.38–4.53 dB | 0.081 dB | 2.289 dB | 3/24 |

The eight failures all occur at +10 dB SNR. The worst individual second attack changed by 2.871 dB. To hear or inspect it locally, use the measured revision and run

```sh
python tests/evidence/evidence.py render build/studio-pink --seed 20261218 --source pink --quality 2 --snr 10
python tests/evidence/evidence.py verify build/studio-pink
```

The example manifest SHA-256 was `529884687959b9228b12ae74bd8c4be633fef378124e1805ab470cf3464f662a`. A separate read of the nine WAVs reproduced the row hashes and second attack change. Inspect target.wav against wanted.wav at 1 s. The actual wet output includes residual noise.

- At 50% Amount, pause reduction medians span 2.25–2.75 dB for Wiener and 1.57–2.09 dB for subtraction. This setting has no 3 dB acceptance claim.
- Full-strength same-source median background reduction during overlap spans 2.23–5.85 dB. On quiet below-floor probes all pauses measured 0 dB change. With a 6 dB higher background or a change of source at 48 kHz, median pause reduction fell to 1.09–2.06 and 1.14–1.78 dB respectively.
- All 1,776 dry/bypass pairs matched exactly. Maximum removed null was 0 FS in float arithmetic. The maximum stem replay RMS error was 5.68e−9 FS or less. No attribution cases were excluded. The per-row error column also records actual wet minus clean RMS, including frequencies removed from the target.

## Outstanding review

No development or held-out recordings were supplied for this run. No private audio was read or uploaded. Zero independent listeners and zero votes means pending, with no preference percentage. The proposed minimum is two independent listeners scoring 12 randomized excerpts each across guitar, dialogue and fan or tape noise. Before listening, freeze the thresholds, machine, fixtures and settings. Document rights and separate development and held-out sessions, with two independent held-out sessions per family. Retain raw references locally and level-match listening copies within 0.5 dB on wanted regions. Include dry, solo modules, combined and removed. Log ties, choices, timestamps and artefacts. Ties stay in the denominator. Require at least 75% candidate preference and no confirmed missing attack or severe repeated artefact.

Independent reproduction and review are pending. Repeat failures on an idle reference machine, diagnose the Studio transient, adaptive, gated and chain results and preserve these scores when retesting. Real DAW validation and release sign-off remain separate.

## Runtime and verification

Reference for this stress run only — Apple M6, macOS 27.2.1, AppleClang 21, native arm64 slice of a universal Release build. The single-instance sweep, aggregate workload, offline rendering and other builds overlapped on this computer. Background load varied substantially. Do not infer that opening the editor makes processing faster. Repeat on a dedicated machine before using these numbers to size a session.

At 48 kHz/128 samples the callback deadline is 2.667 ms. The proposed aggregate gate requires p99 under 1.867 ms and zero overruns. The table gives p99 across the three 60-second runs and the sum of callbacks exceeding the deadline out of 67,500. All six configurations failed at least one run. None produced an all-zero channel block. This measures processing time directly. No audio driver was running in the harness.

| Synchronized processors | Editor | p99 range (ms) | Overruns |
| --- | --- | ---: | ---: |
| 8 mono Live | Closed | 2.322–5.973 | 2,581 |
| 8 mono Live | Open | 1.504–1.640 | 263 |
| 4 stereo Monitor | Closed | 1.814–2.721 | 421 |
| 4 stereo Monitor | Open | 0.789–0.984 | 39 |
| 4 stereo Studio | Closed | 2.044–4.345 | 1,919 |
| 4 stereo Studio | Open | 1.237–3.423 | 1,311 |

In the aggregate test 17/18 runs had overruns (6,534 of 405,000 callbacks). The longest synchronized FFT callback was 73.806 ms on four Monitor instances. Every spectral configuration requested 30 further Learn cycles after warm-up.

The single-instance sweep covered 108 configurations × three runs. It measured 153,348 overruns in 17,678,916 callbacks across 210/324 runs, no all-zero output channel blocks and 30–31 replacement requests per spectral configuration. The worst p99 reached 658.37% of budget at 176.4 kHz, Live, 512 frames, editor open, run 2. The largest estimated prepared allocation was 1,847,232 bytes (1.76 MiB) for stereo Studio at 192 kHz, within the proposed 8 MiB target. Maximum observed process heap growth was 2,406,384 bytes during a 176.4 kHz Monitor run with editor open. Growth includes the harness and UI. This run does not establish memory stability in a host.

The pinned build, docs, design and validation stages passed. CTest passed 60/60 locally, comprising 23 Engine tests, 29 processor/editor tests and eight integration checks. ThreadSanitizer and RealtimeSanitizer each ran 24 Engine checks. The four Python tests include deliberate corruptions with replacement hashes, exact bypass, startup and long silence, nonfinite capture, stereo relationships and comparison against the shipping Engine. The generic CPU A/B script cannot run on this baseline because it lacks tests/cpu and a budget target. Use the processor commands in the reproduction protocol.

VST3 and AU pluginval and auval passed. The optional separate VST3 SDK validator was unavailable. AU warned about current program −1. CLAP recorded 32 passes, 11 skips, no failures and a warning for state-invalid-random. AAX and Standalone were build checks only.

## Regression coverage evidence (independent run)

Six cases in four test files, inspected at recorded-run revisions `8e7c1a7d6ddac3c35b072652d067f215fa770c1f` (noise1) and `PLUGKIT_TAG=8cf019e94510172b47a43b4bd5b8693dc54929ed`. The checkout pin has since rolled forward to `4f3176838079239723b27eec9a12866f8219c518` with `PLUGKIT_TAG=1803a2655dd30d3a3375281301a19f44d8ee8652`. Recorded independent run on the recorded revisions: all six cases passed (6/6), including the command `../plugkit/scripts/check.sh focus 'fresh insert arms|Hum automation retunes|live Hum edit cancels|failed first Learn|defers quality changes|offline blocks render'`. The checks are source-level assertions backed by that recorded run.

| Case | Source | Test (exact title) | Assertions | Result | Remaining gap |
| --- | --- | --- | --- | --- | --- |
| Fresh Monitor startup | [tests/plugin/DefaultSignalTest.cpp](../tests/plugin/DefaultSignalTest.cpp) | "A fresh insert arms Denoise in Monitor and stays dry until a profile is available" | Monitor with Denoise enabled at 0.5. `learn()` is refused before prepare. After prepare, latency 1024 and `qualityPending()` false. The amount control moves to 0.75. 12 blocks pass the signed input through dry sample for sample after the delay. `learn()` is then accepted. | Passed | One 48 kHz headless scenario with one synthetic block shape, no real host or device startup path |
| Live Hum retuning | [tests/plugin/PresetTest.cpp](../tests/plugin/PresetTest.cpp) | "Hum automation retunes the playing signal, preserves latency and settles on the last bank" | 12 blocks render above 0.1 RMS. After a depth change, 120 blocks settle below 0.01. Tail length stays at least as long before it shortens. 30 rounds of Hum bank edits leave display hum equal to held settings, settling and pending clear, latency 0. Guitar Hum reload leaves `HumMode::fixed`. | Passed | RMS and whole-block thresholds at one sample rate with one synthetic signal, no real Hum source, real device or varied rates |
| Cancellation during replacement Learn | [tests/plugin/PresetTest.cpp](../tests/plugin/PresetTest.cpp) | "A live Hum edit cancels replacement Learn and preserves the stored profile" | A stored profile is recorded. A second `learn()` reaches capturing. A live `hum_frequency` edit leaves capturing, reports `staleHum`, and the stored profile is unchanged. At 60 Hz, 60 blocks settle to `ready` with the profile still equal and latency 1024. | Passed | One 48 kHz headless scenario with synthetic noise, no live host or editor path |
| Failed capture | [tests/plugin/WorkflowTest.cpp](../tests/plugin/WorkflowTest.cpp) | "Profile workflow distinguishes a failed first Learn from a failed replacement" | A silent first Learn leaves Dismiss enabled with no added undo step. A later non-silent Learn reaches `ready`. A silent replacement leaves Dismiss visible with "Profile kept" status. After dismissing, `capture.error` is none and the undo count is preserved. | Passed | GUI-harness UI state only, with synthetic silence, no sample-exact or real-audio check |
| Pending Quality | [tests/plugin/RoutingTest.cpp](../tests/plugin/RoutingTest.cpp) | "Host routing defers quality changes and reports the prepared latency only" | Monitor prepare reports 1024. Requesting Studio while playing keeps quality pending, `preparedQuality()` Monitor, and latency 1024 with the block passing delayed. After a stop and re-prepare, pending is clear and latency is 4096. | Passed | Simulated transport at one sample rate and one block size, single quality pair, no real host or device |
| Offline Listen Removed | [tests/plugin/RoutingTest.cpp](../tests/plugin/RoutingTest.cpp) | "Listen Removed stays live while offline blocks render the mix from the first sample" | With Hum enabled and 120 blocks settled, Listen Removed lifts block magnitude above 0.3. With `setNonRealtime(true)` the block renders below 0.1 while the flag stays live. Back to realtime it lifts above 0.3. After editor close, the block renders below 0.1. | Passed | Whole-block magnitude threshold for one synthetic 60 Hz Hum at one sample rate, no sample-exact comparison and no real device |

Gaps. These are results for these six cases only, from the recorded Release build on macOS arm64. It does not cover signal measurement, listening, the seeded matrix, dedicated-machine timing, blind listening, or release.
