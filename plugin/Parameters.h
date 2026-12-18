#pragma once

// noise1's host parameters: their IDs, which are permanent once released (hosts save sessions and automation by
// them), their layout, and the Engine's Settings read from them on the audio thread.

#include "noise1/Settings.h"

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
    std::atomic<float>* outputGain;
    std::atomic<float>* globalBypass;
};

} // namespace noise1::parameters
