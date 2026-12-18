# noise1

noise1 is a noise suppression plugin in development. This bootstrap provides Output Gain, Global Bypass, session recall and the standard Plugkit editor. The default signal path preserves mono and stereo audio with zero latency. Hum suppression, noise profile learning, spectral denoising and expansion are planned.

## Product and integration

The [noise1 plan](https://github.com/Patrick-M-Bourget/plugkit/issues/523) adds a dedicated consumer to [Plugkit’s noise-reduction roadmap](https://github.com/Patrick-M-Bourget/plugkit/blob/04a7e74201313ff33a29045181f61c17fb19cdd3/docs/noise-reduction.md#p8--the-plugin-composition). Shared DSP and displays stay in Plugkit. The consumer owns routing, host state, parameters and editor composition. The [bootstrap milestone](https://github.com/Patrick-M-Bourget/plugkit/issues/526) is independent of the learner. Integrate the learner only after [profile handoff](https://github.com/Patrick-M-Bourget/plugkit/issues/525) lands and the pin is updated.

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

- `engine/`: the DSP Engine, plain C++ with no JUCE (the `engine_has_no_juce` test checks it). It starts as Output Gain and Global Bypass, with no tail and no latency; the Plugin Shell tells the host the Engine's tail and latency for its settings.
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
- Add the plugin's own parameters to `plugin/Parameters.*` and its `Settings`, its DSP to the Engine, and its controls to the editor's body.
