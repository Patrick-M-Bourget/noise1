#pragma once

// noise1's host parameters: their IDs, which are permanent once released (hosts save sessions and automation by
// them), their layout, and the Engine's Settings read from them on the audio thread.

#include "noise1/Settings.h"
#include "plugkit/ui/OutputParameters.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace noise1::parameters
{

inline constexpr const char* outputGainId = "output_gain";
// plugkit's: in no Preset or A/B side, and toggled by Cmd-B (plugkit/ui/PresetSettings.h).
inline constexpr const char* globalBypassId = "global_bypass";

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// Reads the Engine's Settings from the host parameters: lock-free, so the audio thread reads it once per block.
class SettingsReader
{
public:
    explicit SettingsReader (juce::AudioProcessorValueTreeState& parameters);
    Settings read() const;

private:
    plugkit::ui::OutputParameterReader output;
    std::atomic<float> *inputGain, *inputPan;
    std::atomic<float>* globalBypass;
    std::atomic<float>* hum_enabled;
    std::atomic<float>* hum_mode;
    std::atomic<float>* hum_frequency;
    std::atomic<float>* hum_depth;
    std::atomic<float>* hum_harmonics;
    std::atomic<float>* hum_q;
    std::atomic<float>* hum_gate_floor;
    std::atomic<float>* hum_hysteresis;
    std::atomic<float>* denoise_enabled;
    std::atomic<float>* denoise_algorithm;
    std::atomic<float>* denoise_sensitivity;
    std::atomic<float>* denoise_amount;
    std::atomic<float>* denoise_floor;
    std::atomic<float>* expand_enabled;
    std::atomic<float>* expand_ratio;
    std::atomic<float>* expand_threshold;
    std::atomic<float>* expand_range;
    std::atomic<float>* expand_attack;
    std::atomic<float>* expand_hold;
    std::atomic<float>* expand_release;
    std::atomic<float>* expand_hysteresis;
    std::atomic<float>* mix;
};

} // namespace noise1::parameters
