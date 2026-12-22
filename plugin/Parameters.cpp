#include "Parameters.h"
#include "plugkit/ui/ParameterTable.h"

namespace noise1::parameters
{
using namespace plugkit::ui::parameterTable;

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    // Keep the original two host indices. Hum bank dimensions and detector
    // settings wait for prepare. Only mode and power crossfade in playback.
    addTo (layout, {
        Float { outputGainId, "Output Gain", linear (parameterRanges::outputGain), 0, fixedText (2, "dB") },
        Bool { globalBypassId, "Global Bypass" },
        Bool { "hum_enabled", "Hum" },
        Choice { "hum_mode", "Hum mode", { "Static", "Gated", "Adaptive" } },
        Float { "hum_frequency", "Frequency", stepped (40, 100, 1), 60, fixedText (0, "Hz").withAutomatable (false) },
        Float { "hum_depth", "Depth", stepped (0, 48, 1), 24, fixedText (0, "dB").withAutomatable (false) },
        Float { "hum_harmonics", "Harmonics", stepped (1, 32, 1), 8, fixedText (0, "").withAutomatable (false) },
        Float { "hum_q", "Q", stepped (2, 60, 0.1), 12, fixedText (1, "").withAutomatable (false) },
        Float { "hum_gate_floor", "Gate floor", stepped (-100, -20, 1), -60, fixedText (0, "dB").withAutomatable (false) },
        Float { "hum_hysteresis", "Hum hysteresis", stepped (0, 12, 0.1), 3, fixedText (1, "dB").withAutomatable (false) },
        Bool { "denoise_enabled", "Denoise" },
        Choice { "denoise_algorithm", "Algorithm", { "Wiener", "Subtraction" } },
        Float { "denoise_sensitivity", "Sensitivity", stepped (-12, 12, 0.1), 0, fixedText (1, "dB") },
        Float { "denoise_amount", "Amount", stepped (0, 100, 1), 50, fixedText (0, "%") },
        Float { "denoise_floor", "Floor", stepped (0, 30, 1), 12, fixedText (0, "dB") },
        Bool { "expand_enabled", "Expand" },
        Float { "expand_ratio", "Ratio", stepped (1, 10, 0.1), 2, fixedText (1, ":1") },
        Float { "expand_threshold", "Threshold", stepped (-90, -10, 1), -55, fixedText (0, "dB") },
        Float { "expand_range", "Range", stepped (0, 60, 1), 12, fixedText (0, "dB") },
        Float { "expand_attack", "Attack", logarithmic (0.1, 50), 2, fixedText (1, "ms") },
        Float { "expand_hold", "Hold", stepped (0, 250, 1), 40, fixedText (0, "ms") },
        Float { "expand_release", "Release", logarithmic (10, 1000), 180, fixedText (0, "ms") },
        Float { "expand_hysteresis", "Hysteresis", stepped (0, 12, 0.1), 3, fixedText (1, "dB") },
        Float { "mix", "Mix", stepped (0, 100, 1), 100, fixedText (0, "%") }
    });
    plugkit::ui::addInputParameters (layout);
    // Keep the original gain range and index, append the remaining Output parameters.
    plugkit::ui::OutputParameterIds extra;
    extra.outputGain = {};
    plugkit::ui::addOutputParameters (layout, extra, 2);
    return layout;
}

SettingsReader::SettingsReader (juce::AudioProcessorValueTreeState& parameters)
    : output (parameters)
{
    inputGain = parameters.getRawParameterValue ("input_gain");
    inputPan = parameters.getRawParameterValue ("input_pan");
    globalBypass = parameters.getRawParameterValue (globalBypassId);
    hum_enabled = parameters.getRawParameterValue ("hum_enabled");
    hum_mode = parameters.getRawParameterValue ("hum_mode");
    hum_frequency = parameters.getRawParameterValue ("hum_frequency");
    hum_depth = parameters.getRawParameterValue ("hum_depth");
    hum_harmonics = parameters.getRawParameterValue ("hum_harmonics");
    hum_q = parameters.getRawParameterValue ("hum_q");
    hum_gate_floor = parameters.getRawParameterValue ("hum_gate_floor");
    hum_hysteresis = parameters.getRawParameterValue ("hum_hysteresis");
    denoise_enabled = parameters.getRawParameterValue ("denoise_enabled");
    denoise_algorithm = parameters.getRawParameterValue ("denoise_algorithm");
    denoise_sensitivity = parameters.getRawParameterValue ("denoise_sensitivity");
    denoise_amount = parameters.getRawParameterValue ("denoise_amount");
    denoise_floor = parameters.getRawParameterValue ("denoise_floor");
    expand_enabled = parameters.getRawParameterValue ("expand_enabled");
    expand_ratio = parameters.getRawParameterValue ("expand_ratio");
    expand_threshold = parameters.getRawParameterValue ("expand_threshold");
    expand_range = parameters.getRawParameterValue ("expand_range");
    expand_attack = parameters.getRawParameterValue ("expand_attack");
    expand_hold = parameters.getRawParameterValue ("expand_hold");
    expand_release = parameters.getRawParameterValue ("expand_release");
    expand_hysteresis = parameters.getRawParameterValue ("expand_hysteresis");
    mix = parameters.getRawParameterValue ("mix");
}

Settings SettingsReader::read() const
{
    Settings s;
    const auto out = output.read();
    s.inputGainDb = plainOf (inputGain);
    s.inputPan = plainOf (inputPan) / 100.0;
    s.outputGainDb = out.gainDb;
    s.outputPan = out.pan;
    s.panMode = out.panMode;
    s.phaseInvert = out.phaseInvert;
    s.autoGain = output.autoGain();
    s.globalBypass = isOn (globalBypass);
    s.hum = { isOn (hum_enabled) ? HumMode (1 + indexOf (hum_mode)) : HumMode::off,
              plainOf (hum_frequency), indexOf (hum_harmonics), plainOf (hum_depth), plainOf (hum_q),
              plainOf (hum_gate_floor), plainOf (hum_hysteresis) };
    s.denoise = { isOn (denoise_enabled), Algorithm (indexOf (denoise_algorithm)), shareOfPercent (denoise_amount),
                  plainOf (denoise_sensitivity), plainOf (denoise_floor) };
    s.expand = { isOn (expand_enabled), plainOf (expand_threshold), plainOf (expand_range), plainOf (expand_ratio),
                 plainOf (expand_attack), plainOf (expand_hold), plainOf (expand_release), plainOf (expand_hysteresis) };
    s.mix = shareOfPercent (mix);
    return s;
}
} // namespace noise1::parameters
