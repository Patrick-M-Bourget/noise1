# noise1

noise1 is a mono/stereo noise suppression plugin in development. The Engine composes hum reduction, noise profile learning, spectral denoising and downward expansion. The default Live path preserves the input with zero latency. The Plugin Shell still exposes Output Gain and Global Bypass. The new processing controls are available through the C++ Engine.

## Product and integration

The [noise1 plan](https://github.com/Patrick-M-Bourget/plugkit/issues/523) tracks integration. The [engineering specification](https://github.com/Patrick-M-Bourget/plugkit/blob/noise1-plan/docs/noise1.md) defines the signal flow and the approved editor. The [validation plan](https://github.com/Patrick-M-Bourget/plugkit/blob/noise1-plan/docs/noise1-validation.md) separates Engine checks from host integration and acoustic evaluation.

### Engine contract

- Set Settings before prepare for immediate values. Prepare mono or stereo at 44.1–192 kHz with playback stopped. Call `reset()` on discontinuity to clear history, restart the timeline at zero and preserve the saved profile. Live excludes P5 and Learn. Monitor and Studio always delay by 1024 and 4096 samples respectively. Use `latencySamples()` for the prepared delay. Quality and hum bank configuration changes wait for prepare and set `reconfigurationPending()`.
- Hum selects Off, Static (`HumMode::fixed`), Gated or Adaptive. A mode change briefly crossfades the two paths. Only the selected bank runs in steady state. Bank parameters including depth are preparation settings because the gated setters restart detection and adaptive setup sizes history. Denoise controls, Expand, Mix, trim and bypass can move during playback. Mix and Amount are fractions. The Gate uses internal detection, a reciprocal ratio and no lookahead.
- Commands use the render timeline starting at sample zero for each prepare. Split calls at settings changes. Use `beginLearn(absoluteSample, generation)` to schedule three seconds of noise only. The tap follows Hum and precedes P5, Expand, Mix and trim. A bypass or hum configuration change cancels the request. Use `learnReadout()` on the render thread and explicitly call `acceptLearn(generation)` for a pending measurement. Use one increasing, nonzero generation sequence across Learn, Restore and Clear.
- On a control thread call `submitLearned()` after acceptance. It copies the measurement into saved state and queues prepared power for the next free P5 hop. For offline use, do this synchronously between renders. Only the control side calls `saveProfile()`, `restoreProfile(generation, bytes)`, `clearProfile(generation)` and `profileStatus()`. Use [Plugkit V1 bytes](https://github.com/Patrick-M-Bourget/plugkit/blob/b746c41b5065c6f0cd2f3c5419e60f127cfe04da/docs/noise-reduction.md#saved-profile-v1). A valid incompatible profile stays saved and the denoiser fades to aligned dry. A different hum fingerprint flags a stale profile. A corrupt session clears previous data. Failed Learn preserves it.

### Routing and transport

- Call `PluginProcessor::requestQuality()` to queue a non-automatable change. Check `qualityPending()` until the next `prepareToPlay()`, even when stopped. Only prepare publishes the new latency to the host. Playback, offline rendering, bypass and profile updates share one delay.
- Let d be delayed original input and w the processed audio before trim. Mix m gives `trim × ((1 − m) × d + m × w)`. Listen Removed gives `trim × (d − w)`, including any hum-filter phase changes. Bypass fades to exact d. Either bypass, session load or editor close clears audition.
- Host sample-position jumps, including loops, reset processing history. A stationary stopped position permits live monitoring. Without sample positions the host can signal a discontinuity through processor reset.
- At end of input, call `Engine::flush()` in blocks totalling `flushSamples()` and retain the output. Padding cannot complete a short Learn. A completed candidate remains available. The count includes latency once, one extra window for spectral spread and a conservative 24 notch time constants for active hum filtering. The host tail excludes latency. Live with Hum off has zero tail.

The quality and audition APIs are available in C++. Host parameters, editor controls and session slot wiring remain separate. Processor tests compare reported latency to measured sample positions and verify parallel compensation in a JUCE graph. Real DAW compensation and listening on real recordings still need independent validation.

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
- `plugin/`: the Plugin Shell. The host parameters (`Parameters.*`), the processor with its Session (Presets, A/B Compare, undo and redo), and the editor on plugkit's Editor Shell, with Global Bypass at the far right of the header, an empty body and a footer with the Output readout and UI Scale menu. A setting the plugin shows in its footer goes after Global Bypass as a `FooterSelector`; once the body has an advanced row, `FooterAdvanced` opens it, as the first item on the footer's right, before the readouts.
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

- Check the plugin and manufacturer codes, the bundle ID and the Preset extension: hosts and saved sessions keep them, so they are permanent once released.
- Add the plugin's own parameters to `plugin/Parameters.*` and its controls to the editor's body.
