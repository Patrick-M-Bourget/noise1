# Parameters and presets

[parameters.csv](parameters.csv) gives host order, IDs, units, ranges, default values, steps and automation flags. Version hints are 1 through Mix and 2 for the appended input and output controls. Preserve existing rows when adding parameters.

For normalized input x in [0, 1], linear controls use min + x × (max − min). Log controls use min × (max / min) ^ x. Round stepped values to the nearest step from min. A step of zero means continuous. Booleans use 0 and 1. Hum mode indexes Static, Gated and Adaptive in that order. Hum power selects Off independently. Denoise algorithm indexes Wiener and Subtraction.

All eight Hum parameters support automation during playback. The original parameter IDs, indices and ranges are unchanged. The processor reads values at block boundaries. Split blocks at automation events for reproducible timing. Mix and output trim use Plugkit smoothing. Quality changes take effect on the next prepare. Learn, Cancel, Clear and Listen Removed are commands outside the parameter list.

## Version 4

Host sessions store the current parameters under noise1. ABCompare has the current PresetData child, an optional inactive Side and each side’s LoadedPreset baseline. Each snapshot carries the requested quality (0 Live, 1 Monitor, 2 Studio) and optionally noiseProfile, a JUCE MemoryBlock string containing the V1 bins. The decoder checks the length prefix before allocation, caps decoded size at 64 KiB and checks the codec. Invalid data clears a prior measurement. A valid incompatible measurement stays saved until a compatible prepare or replacement.

The first switch to B copies A. Subsequent switches keep independent snapshots. Copy replaces the other side. Comparison, preset recall, Clear and Quality changes participate in undo and redo. Transient recording progress and audition never enter the snapshots.

User .noise1preset files store parameters and a PresetData child for the active side. An empty measurement in that child clears the previous one. A settings-only preset retains quality and measurement. Global bypass stays under host control during preset recall. Preset recall changes Mix and Auto Gain while preserving input and output gain, pan, pan mode and polarity. A full session replaces the instance state.

Version 1 opens on A. Version 2 adds comparison sides. Both start with Live and no measurement. Version 3 shares one measurement and requested quality, so migration copies them to both existing sides. Missing or malformed numeric settings fall back to defaults, finite out-of-range values clamp and the first valid occurrence of a repeated ID wins. See the [migration fixtures](../tests/fixtures).

## Factory starting points

A fresh insert starts in Monitor with Denoise on at 50%. Until a compatible profile is available, Denoise passes the signal through with Monitor’s 1,024 samples of latency. Hum and Expand work independently. Recall the Default preset to switch all three sections off without discarding a measurement.

| Program | Use |
| --- | --- |
| Default | All three sections off, current output trim preserved. Prepared latency still applies. |
| Guitar Hum | Static 60 Hz, four harmonics, 18 dB depth, Q 18. Select 50 Hz during playback if needed. |
| Dialogue Hiss | Wiener, 35% amount, 9 dB floor. Choose Monitor or Studio and Learn three seconds of noise alone if no compatible measurement exists. |
| Gentle Expansion | 1.5 to 1 below −55 dB, 6 dB range, 60 ms hold and 220 ms release. |

These are starting points for listening tests. No recording or learned bins ship in the programs.

## Reproduce

Run the pinned build and test stages from the repository root. Run `ctest --test-dir build -R noise1_session_reload -V` to isolate the two-process check. One process writes two seeded profiles (20261217), the session, a user preset and reference audio. A second verifies the exact encoded bytes and compares 48 kHz stereo Monitor renders in playback and offline mode. The peak difference limit is 2e−5 FS. The automation test repeats the same events every 4,103 samples with different partitions, including irregular sizes from seed 20261218. These checks use synthetic audio. Listening and host qualification remain separate.
