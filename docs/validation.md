# noise1 N8 decision

**No-go for release.** Full-strength Studio changed some attacks by more than the proposed limit. The combined chain shortened wanted decays. Hum tracking and gated behavior also have failing cases. The loaded-machine timing runs exceeded callback deadlines. Independent recording, listening and quiet-machine evidence is still pending. No defaults or DSP have been tuned against these results.

[Reproduction protocol](evidence/README.md) · [Build record](evidence/machine.json) · [1,776 mixtures and hashes](evidence/matrix.csv) · [592 three-seed summaries](evidence/summary.csv) · [192 tone cases](evidence/hum.csv) · [Callback runs](evidence/cost.csv)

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
