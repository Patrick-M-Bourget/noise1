# noise1

noise1 is a mono/stereo noise suppression plugin in development. The Engine composes hum reduction, noise profile learning, spectral denoising and downward expansion. Monitor starts with Denoise on and Amount at 50%. Until you learn a noise profile, the signal passes unchanged with 1024 samples of latency. The editor compares incoming audio with a learned noise profile and lets you audition what the processing removes.

See the [N8 measurements and release blockers](docs/validation.md), [DSP retest](docs/evidence/retest/README.md), [callback timing comparison](docs/evidence/runtime/README.md) and [reproduction instructions](docs/evidence/README.md).

In Monitor and Studio, noise1 compares short and long power estimates on the aligned post-Hum signal. It eases spectral reduction on sudden attacks. When Denoise and Expand are both reducing a sound, it also restores part of a fading note’s low and mid frequencies. This can leave more background during the note. The detector links channels, uses the existing delay and resets on a seek. Live is unchanged.

## Product and integration

The [noise1 plan](https://github.com/Patrick-M-Bourget/plugkit/issues/523) tracks integration. The [engineering specification](https://github.com/Patrick-M-Bourget/plugkit/blob/noise1-plan/docs/noise1.md) defines the signal flow and the approved editor. The [validation plan](https://github.com/Patrick-M-Bourget/plugkit/blob/noise1-plan/docs/noise1-validation.md) separates Engine checks from host integration and acoustic evaluation.

### Using the editor

1. Open **Quality** next to **Algorithm** in the footer or use the Up and Down keys while it has focus. Select Live for Hum and Expand with zero delay. Choose Monitor or Studio to enable Learn and Denoise. The delay beside Quality reports the active latency. While a switch is pending, it also names the mode still processing audio. A pending selection takes effect when the host next prepares the processor.
2. For electrical hum, change Frequency, Depth or Hum mode to turn on processing. The Frequency ring sets Q and the Depth ring sets Harmonics. Changing either ring also activates Hum. Undo restores the value and power together. Click the power symbol on Depth to compare without losing the settings. Detection opens Gate floor and Hum hysteresis in Gated mode, or just Hum hysteresis in Adaptive. With Frequency focused, press 5 for 50 Hz or 6 for 60 Hz. Static uses fixed notches, Gated switches individual notches and Adaptive tracks a drifting fundamental. The harmonic markers follow the running bank. Only Adaptive supplies confidence. All Hum controls respond during playback. Let the change settle before pressing Learn.
3. Press Learn as three seconds of noise alone start playing. The Capture trace previews the post-hum signal. The Capture trace becomes Profile when the measurement is ready. Stored means the saved measurement is pending or no longer matches the current setup. Cancel or a failed recording retains the previous measurement. A successful capture replaces it. Dismiss closes any failed capture while keeping the saved measurement. Clear Profile removes that measurement and Undo restores it. Changes to channel count, sample rate or window can make a profile incompatible. Changing Hum during Learn cancels the capture and keeps the previous profile. If “Hum changed. Restore or relearn” appears, restore the original Hum settings or learn again once the change settles.
4. Drag Amount to blend the filtered sound. Adjust Sensitivity and Floor or choose Wiener or Subtraction from Algorithm in the footer. You can set these before learning. Click the power symbol above the percentage to compare with Denoise off.
5. Click the power symbol on Threshold to enable Expand to reduce low-level passages. The Threshold ring sets Hysteresis and the Ratio ring sets Range. Open Timing for Attack and Release, then turn the Release ring for Hold. Escape closes a drawer without moving the main controls.
6. Compare IN on the left of the spectrum with OUT on the right. Click the headphones or focus them and press Return to hear the removed signal. OUT changes to REMOVED. Repeat to return to the mix.
7. Use Mix for the whole chain. Listen Removed ignores Mix and Auto Gain and includes phase changes. Output adjusts the final level. Bypass, editor close and session load clear audition.

Use Tab and Return to operate buttons, and arrow keys to adjust values. With Depth, Amount or Threshold focused, press Space or Return to toggle its stage. Press F2 to type a value. Depth accepts edits even while Hum is off. Amount and Threshold require their stages to be on. The standard help strip follows focus. The editor supports 75%, 100%, 125%, 150% and 200% UI scale.

### Engine contract

- Set Settings before prepare for immediate values. Prepare mono or stereo at 44.1–192 kHz with playback stopped. Call `reset()` on discontinuity to clear history, restart the timeline at zero and preserve the saved profile. Live excludes P5 and Learn. Monitor and Studio always delay by 1024 and 4096 samples respectively. Use `latencySamples()` for the prepared delay. Only Quality changes wait for prepare and set `reconfigurationPending()`.
- Hum selects Off, Static (`HumMode::fixed`), Gated or Adaptive. A mode change briefly crossfades the two paths. Only the selected bank runs in steady state. Frequency, Depth, Harmonics, Q, Gate floor and Hum hysteresis accept host automation. The prepared banks retune during playback. Wait for `humTransitioning()` to clear before starting Learn. Denoise controls, Expand, Mix, trim and bypass can move during playback. Mix and Amount are fractions. The Gate uses internal detection, a reciprocal ratio and no lookahead.
- Commands use the render timeline starting at sample zero for each prepare. Split calls at settings changes. Use `beginLearn(absoluteSample, generation)` to schedule three seconds of noise only. The tap follows Hum and precedes P5, Expand, Mix and trim. A bypass or hum configuration change cancels the request. Use `learnReadout()` on the render thread and explicitly call `acceptLearn(generation)` for a pending measurement. Use one increasing, nonzero generation sequence across Learn, Restore and Clear.
- On a control thread call `submitLearned()` after acceptance. It copies the measurement into saved state and queues prepared power for the next free P5 hop. For offline use, do this synchronously between renders. Only the control side calls `saveProfile()`, `restoreProfile(generation, bytes)`, `clearProfile(generation)` and `profileStatus()`. Use [Plugkit V1 bytes](https://github.com/Patrick-M-Bourget/plugkit/blob/b746c41b5065c6f0cd2f3c5419e60f127cfe04da/docs/noise-reduction.md#saved-profile-v1). A valid incompatible profile stays saved and the denoiser fades to aligned dry. A different hum fingerprint flags a stale profile. A corrupt session clears previous data. Failed Learn preserves it.

### Routing and transport

- Call `PluginProcessor::requestQuality()` to queue a non-automatable change. Check `qualityPending()` until the next `prepareToPlay()`, even when stopped. Only prepare publishes the new latency to the host. Playback, offline rendering, bypass and profile updates share one delay.
- Let d be delayed original input and w the processed audio before trim. Mix m gives `trim × ((1 − m) × d + m × w)`. Listen Removed gives `trim × (d − w)`, including any hum-filter phase changes. Bypass fades to exact d. Either bypass, session load or editor close clears audition.
- Host sample-position jumps, including loops, reset processing history. A stationary stopped position permits live monitoring. Without sample positions the host can signal a discontinuity through processor reset.
- At end of input, call `Engine::flush()` in blocks totalling `flushSamples()` and retain the output. Padding cannot complete a short Learn. A completed candidate remains available. The count includes latency once, one extra window for spectral spread and a conservative 24 notch time constants for active hum filtering. The host tail excludes latency. Live with Hum off has zero tail.

The render thread consumes generation-tagged requests at block boundaries. It sends readings through LatestValue and samples and peaks through TapRing. A processor timer submits completed measurements on the message thread even if the editor closes. Saving also drains a completed measurement. The editor reads copied bins and runs its analyzer on EditorTick. The provisional trace uses a display FFT of the post-hum mono mix. The saved trace uses the learner's full three-second linked channel powers.

[Session version 4](docs/presets.md) keeps each A/B side’s requested quality and learned profile independent. User presets save the measurement. Default, Guitar Hum, Dialogue Hiss and Gentle Expansion keep your own measurement and stop Learn and Listen Removed. See the [30 host parameters](docs/parameters.csv) for automation ranges and mappings. Processor tests compare reported latency to measured sample positions and verify parallel compensation in a JUCE graph. Real DAW compensation and listening on real recordings still need independent validation.

| Identifier | Value |
| --- | --- |
| Product and project | `noise1` |
| Manufacturer | Patrick Bourget (`Pmbg`) |
| Plugin code | `Ns01` |
| AU identifier | `aufx Ns01 Pmbg` |
| Bundle and CLAP ID | `com.pbourget.noise1` |
| Preset extension | `.noise1preset` |

## Build foundation

An audio effect plugin (VST3, AU, AAX, CLAP and Standalone) built on [plugkit](https://github.com/Patrick-M-Bourget/plugkit), pinned at `PLUGKIT_TAG` in `plugkit.conf`. It started from plugkit's new-plugin template at 04a7e74201313ff33a29045181f61c17fb19cdd3.

## Layout

- `engine/`: the DSP Engine, plain C++ with no JUCE (the `engine_has_no_juce` test checks it). Settings and Engine compose the prepared Plugkit stages on a continuous 16-sample grid.
- `plugin/` contains the Plugin Shell. Parameters maps the host controls, PluginProcessor owns the Session and capture workflow, PluginEditor combines EditorShell and PluginFooter, and Body lays out NoiseView, meters and the three-section ControlSlab.
- `presets/factory/`: the Factory Presets, bundled into the plugin.
- `tests/`: the Engine tests, the Plugin Shell tests on plugkit's editor harness, and the host check that plugkit's `validate` stage runs on the built VST3 and AU.

## What plugkit offers

Before writing a DSP stage, a control, a meter or a test helper, look for it in plugkit. Its `README.md` lists every header under "Every header": the filters, glides, crossfade, delay line, Dry/Wet, oversampling and saturation, the dynamics kit (Transfer Curve, detector, Auto Release, Detection EQ, sidechain delay, Lookahead, the Gate and the limiters), the reverb tank, the LFO and pitch shifter, the taps and meters (loudness included), the session state, the Analyzer, the time-effect views, the footer's pieces, Staple's controls (the control row, the slide-out panel, the handles and the Range bar), the test helpers (signals, measurements, spectra, render checks, allocation counts) and the editor harness. Its `GLOSSARY.md` defines the terms they share. Both are in `.deps/plugkit-src/` once the first build has run, at the `PLUGKIT_TAG` this plugin pins.

## Building and checking

On macOS or Windows (Git Bash), from this folder, with a plugkit checkout at `$PLUGKIT`:

```
"$PLUGKIT/scripts/check.sh" build
"$PLUGKIT/scripts/check.sh" test
"$PLUGKIT/scripts/check.sh" validate
"$PLUGKIT/scripts/check.sh" docs
```

The first build fetches JUCE and plugkit into `.deps/`. From then on the git hooks, which `core.hooksPath` points at `.deps/plugkit-src/.githooks`, build and test before each commit. CI (`.github/workflows/ci.yml`) runs the same stages on every push and pull request.

## Before the first release

N8 remains no-go. The [current signal and processor evidence](docs/validation.md#current-signal-and-processor-evidence-2026-12-29-56) records the configured-pin and merged-dependency override checks separately, including report-only tradeoffs and outstanding gates. The product pin is unchanged; these checks are not real-host, listening or timing qualification.

- Check the plugin and manufacturer codes, the bundle ID and the Preset extension: hosts and saved sessions keep them, so they are permanent once released.
- Run the real-material and host validation plan.
