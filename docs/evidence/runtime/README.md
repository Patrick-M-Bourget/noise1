# Callback cost after the hum and spectral changes

**Release decision remains no-go.** This is a synthetic engineering comparison on a shared Apple M6 Mac. It includes a synchronized processor workload and an unpaced sweep. Host dropouts and permissioned listening remain unmeasured.

## Revisions

- The [merged detector and FFT pin](pin-signals.json) is Plugkit `3b040b067f9c631020a5532464e84628303805bd` in noise1 `0c5d99ef087d8b660aa9a2d7a7165f213fdc77ae`. This is the measured baseline. During the runs noise1 PR #10 advanced main to Plugkit `ab47ac8ce6168d48f9f5ef8040bbd613f111c0ac`, a descendant of #548. We retained that newer pin. The intervening DSP change is confined to FeedbackLoop.h. The measurements below predate the display changes.
- Both timed builds use noise1 `fcfa7a77fd69ccca926ebccc33217c9ed3b18d30`, which adds diagnostics to the test executable. [Pinned timing build](pin-timing.json) uses the merged dependency. [Candidate](candidate.json) uses [Plugkit #552](https://github.com/Patrick-M-Bourget/plugkit/pull/552) at `03d16744c689d22a3076431391f308ea2518b428` via a source override. Its measurement checkout has only a provisional plugkit.conf edit so the manifest checks the actual revision. Integration requires a reviewed main pin after merge.
- Both builds are Universal macOS Release, AppleClang, LTO and strip off. The benchmark calls the JUCE processors directly. A single editor is visible on the first processor in open runs. Other applications remained active. Load and processor scheduling vary over time. Runs were sequential, candidate aggregate first, pinned aggregate second, candidate single-instance sweep third, pinned sweep last. There is no real-time priority request.

## Signal checks

The [previous joint signal results](../retest/README.md) reproduced exactly with the merged pin and the candidate. Each run covered 1,776 mixtures, 592 summaries (288 pass and 304 report-only) and 192 tone cases. The files, including all waveform and profile hashes, compare byte for byte on this machine. The original signal tradeoffs still apply. Reuse the previous files and replace the adaptive and gated rows as described there to reconstruct the complete matrix and summary.

| File | SHA-256 for both builds |
| --- | --- |
| matrix.csv | `f4827c74475abaf5a46e51ee022839ba05c77f4ccd99d00ebb26d99965041de3` |
| summary.csv | `abef000f404ccf7248221f9f68b74985f8e31346173e206709cfb49ae350837c` |
| hum.csv | `67eb448d2ac564d4451aec7ec061671117320cad93026ba4bd21379a250aae8d` |

## Timing method

Follow the [N8 protocol](../README.md). The decision uses callback **elapsed time**. At 48 kHz and 128 frames, each of three 60-second intervals after ten seconds of warm-up must have p99 below 70% of 2,666.67 µs, no deadline misses and no silent output channel blocks. Learn requests, the 32-harmonic adaptive bank, expansion and synchronized spectral hops remain active as applicable.

On macOS, two additional thread CPU clock reads enclose the original elapsed measurement for aggregate runs only. In the raw logs, COST and SWAPS retain their original fields. THREAD records quality (0 Live, 1 Monitor, 2 Studio), editor open, run, thread p99 and maximum in µs, thread CPU readings over budget, elapsed misses with CPU within budget, and elapsed misses landing on an FFT hop. The axes overlap. A clock reading includes a little harness overhead. A difference between clocks cannot distinguish scheduling from blocking, identify a single source of interference or establish what would happen in a DAW. No misses are exempted.

## Synchronized results

The [pinned run](pinned.txt) missed 2,986 of 405,000 deadlines. The [candidate run](candidate.txt) missed 391 of 405,000. Both had zero all-silent channel blocks. All 18 intervals in each run missed at least one deadline. Four pinned intervals and two candidate intervals reached or exceeded the p99 limit. All spectral configurations received 30 post-warm-up replacement requests over three intervals.

Each row shows the median of six interval p99 values in µs (three editor closed and three open), the worst interval elapsed p99 as a percentage of budget, and total deadline misses. Read each pair as pinned → candidate. Use the raw logs to inspect individual intervals.

| Workload | Elapsed p99, µs | Thread CPU p99, µs | Worst elapsed p99 | Misses | Of which on FFT hops |
| --- | ---: | ---: | ---: | ---: | ---: |
| 8 mono Live | 1,603 → 1,236 | 989 → 1,128 | 131.5% → 51.1% | 743 → 35 | n/a |
| 4 stereo Monitor | 1,095 → 1,039 | 1,011 → 952 | 42.3% → 43.6% | 27 → 35 | 11 → 13 |
| 4 stereo Studio | 1,624 → 1,435 | 1,577 → 1,148 | 145.1% → 108.8% | 2,216 → 321 | 2,204 → 92 |

The largest observed improvement was on synchronized Studio hops. Live median thread CPU p99 rose and Monitor missed eight more deadlines. Load varied during this comparison. Do not infer a controlled speedup or dismiss the regressions.

Of the 391 candidate misses, 385 had thread CPU inside budget. The other six occurred in Studio. Closed Studio run 3 had five of them and an elapsed p99 of 1,938 µs. Open Studio run 3 accounted for 266 misses with CPU below budget and an elapsed p99 of 2,900 µs. The worst candidate thread p99 was 1,793 µs. On the pin 795 of the 2,986 elapsed misses were within the CPU budget. The thread clock spans slightly more code, so three additional pinned CPU readings exceeded the deadline without an elapsed miss.

The release gate still fails. Repeat on an isolated reference machine, check CPU scheduling and profile the remaining synchronized Studio work with Learn active. Keep the original wall-clock rule. Authorized held-out material and two independent listeners are pending.

## Single-instance comparison and memory

The [pinned](pinned.csv) and [candidate](candidate.csv) tables each include 18 aggregate intervals and 324 single-instance intervals across all six rates, three block sizes, three qualities and both editor states. Single-instance runs are unpaced, report-only, with 17,678,916 callbacks in each build. The pin missed 13 deadlines across six intervals. The candidate missed two, both Studio (96 kHz/128 open run 3 and 176.4 kHz/64 closed run 2). Neither had a silent channel block. Worst p99 across all single-instance runs fell from 31.76% to 21.88% of the block budget. Each spectral configuration received 30–31 replacement requests.

| Quality | Median of interval p99 as % of budget, pinned → candidate | Misses, pinned → candidate |
| --- | ---: | ---: |
| Live | 3.57 → 2.85 | 0 → 0 |
| Monitor | 4.97 → 3.85 | 6 → 0 |
| Studio | 9.41 → 6.43 | 7 → 2 |

Peak prepared heap per processor increased from 1,740,800 to 1,789,952 bytes (48 KiB more), within the proposed 8 MiB limit. The largest process-wide heap increase after warm-up was 1,530,192 bytes pinned and 391,936 bytes candidate, including harness and UI. This does not establish memory stability in hosts. Reported latency remains 0/1,024/4,096 samples for Live/Monitor/Studio.

## Reproduction

Follow [the original instructions](../README.md) for Python dependencies and [the joint build instructions](../retest/README.md) for the candidate, substituting the revisions above. Use a separate fresh checkout per build. For the merged pin run the pinned scripts/check.sh build and test stages from noise1. For both builds select the corresponding build directory with EVIDENCE_BUILD. Run the signal commands once per measured signal revision.

```sh
mkdir -p results
python tests/evidence/evidence.py machine results/machine.json
python -m unittest discover tests/evidence
python tests/evidence/tones.py results/hum.csv
python tests/evidence/evidence.py survey results/matrix.csv --jobs 3
python tests/evidence/report.py results
"$EVIDENCE_BUILD/tests/noise1_plugin_tests" '[.aggregate]' >results/aggregate.log
```

For the timing-only pin checkout record machine.json and run the aggregate command with the diagnostic build. After both aggregate passes, run the following first in the candidate checkout, then in the pinned timing checkout using a copy of the pinned matrix.csv in results.

```sh
"$EVIDENCE_BUILD/tests/noise1_plugin_tests" '[.sweep-cost]' >results/sweep.log
python tests/evidence/report.py results results/sweep.log results/aggregate.log
```

The pinned consumer passed 61 CTests (24 Engine, 29 processor/editor and 8 integration), five Python evidence tests, docs and design, 25 ThreadSanitizer and 25 RealtimeSanitizer Engine cases. AU and VST3 passed pluginval, AU passed auval with the existing program-index warning. CLAP had 32 passes, one invalid-state warning and 11 skips. The optional SDK VST3 validator was unavailable. AAX and standalone were build-only. The candidate passed 1,460 Plugkit tests, 29 consumer processor/editor cases and five evidence tests. The template CPU comparison target is absent from noise1.
