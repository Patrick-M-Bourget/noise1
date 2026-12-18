#include "Parameters.h"

namespace noise1::parameters
{

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    const auto& range = parameterRanges::outputGain;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { outputGainId, 1 },
        "Output Gain",
        juce::NormalisableRange<float> { static_cast<float> (range.low), static_cast<float> (range.high) },
        0.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float value, int) { return juce::String (value, 2); })
            .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); })));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { globalBypassId, 1 }, "Global Bypass", false));
    return layout;
}

SettingsReader::SettingsReader (juce::AudioProcessorValueTreeState& parameters)
    : outputGain (parameters.getRawParameterValue (outputGainId)), globalBypass (parameters.getRawParameterValue (globalBypassId))
{
}

Settings SettingsReader::read() const
{
    return { .outputGainDb = static_cast<double> (outputGain->load()), .globalBypass = globalBypass->load() >= 0.5f };
}

} // namespace noise1::parameters
