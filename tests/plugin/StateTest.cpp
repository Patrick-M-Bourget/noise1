#include "Parameters.h"
#include "TemporaryProcessor.h"
#include "plugkit/test/EditorHarness.h"
#include "plugkit/ui/PresetSettings.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace
{

float value (juce::AudioProcessor& processor, const juce::String& id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return ranged->convertFrom0to1 (ranged->getValue());
    FAIL ("No host parameter has the ID " << id);
    return 0.0f;
}

void set (juce::AudioProcessor& processor, const juce::String& id, float plain)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (plain));
}

} // namespace

TEST_CASE ("A saved session restores every parameter in a new instance")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    host::TemporaryProcessor saved;
    set (saved, noise1::parameters::outputGainId, -7.5f);
    set (saved, noise1::parameters::globalBypassId, 1.0f);
    juce::MemoryBlock state;
    saved.getStateInformation (state);

    host::TemporaryProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (value (restored, noise1::parameters::outputGainId) == -7.5f);
    CHECK (value (restored, noise1::parameters::globalBypassId) == 1.0f);
}

TEST_CASE ("A state of another plugin's type changes nothing")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    host::TemporaryProcessor processor;
    set (processor, noise1::parameters::outputGainId, 3.0f);
    juce::MemoryBlock other;
    juce::AudioProcessor::copyXmlToBinary (juce::XmlElement ("not_noise1"), other);
    processor.setStateInformation (other.getData(), static_cast<int> (other.getSize()));
    CHECK (value (processor, noise1::parameters::outputGainId) == 3.0f);
}

TEST_CASE ("Every Factory Preset is bundled, and Default loads with Output Gain at 0 dB")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    host::TemporaryProcessor processor;
    set (processor, noise1::parameters::outputGainId, 6.0f);
    auto& session = processor.session();
    const auto factory = session.presetLibrary().factoryPresets();
    // One bundled for each file in presets/factory.
    CHECK (factory.size()
           == static_cast<size_t> (juce::File (NOISE1_FACTORY_PRESETS).getNumberOfChildFiles (juce::File::findFiles, "*.noise1preset")));
    const auto found = std::find_if (factory.begin(), factory.end(), [] (const auto& preset) { return preset.name == "Default"; });
    REQUIRE (found != factory.end());
    REQUIRE (session.loadPreset (found->preset, found->name));
    CHECK (value (processor, noise1::parameters::outputGainId) == 0.0f);
    CHECK (session.loadedPresetName() == "Default");
}

TEST_CASE ("Global Bypass is plugkit's, so Presets and A/B sides leave it out")
{
    CHECK (juce::String (noise1::parameters::globalBypassId) == plugkit::ui::globalBypassId);
}
