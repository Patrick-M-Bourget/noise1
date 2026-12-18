#include "PluginProcessor.h"

#include "FactoryPresets.h"
#include "PluginEditor.h"

#include "plugkit/NoSubnormals.h"
#include "plugkit/ui/HostTransport.h"

#include <limits>

#include <utility>

namespace noise1
{

namespace
{

const juce::Identifier versionProperty { "version" };

// Brings a saved state, or a Preset, from an older version up to stateVersion, one version at a time.
void migrate (juce::ValueTree& state)
{
    const int version = state.getProperty (versionProperty, 0);
    if (version < 1)
        state.setProperty (versionProperty, 1, nullptr);
    // 1 to 2: A/B Compare. The settings are side A's, B is a copy of them, and neither has a Loaded Preset.
    if (version < 2)
    {
        state.appendChild (plugkit::ui::ABCompare::initialState(), nullptr);
        state.setProperty (versionProperty, 2, nullptr);
    }
}

// The Factory Presets the plugin bundles (presets/factory), each named by its file's name without the extension.
std::vector<plugkit::ui::PresetLibrary::FactoryPresetData> factoryPresets (const juce::String& fileExtension)
{
    std::vector<plugkit::ui::PresetLibrary::FactoryPresetData> presets;
    for (int i = 0; i < FactoryPresets::namedResourceListSize; ++i)
    {
        int size = 0;
        const auto* data = FactoryPresets::getNamedResource (FactoryPresets::namedResourceList[i], size);
        presets.push_back ({ juce::String::fromUTF8 (FactoryPresets::originalFilenames[i]).upToLastOccurrenceOf (fileExtension, false, false),
                             data,
                             size });
    }
    return presets;
}

plugkit::ui::Session::Config sessionConfig (juce::File userSettingsFile, juce::File presetFolder)
{
    plugkit::ui::Session::Config config;
    config.productName = "noise1";
    // The root type is the saved state's, noise1. The extension and the type are permanent once released: a Preset
    // file keeps both.
    config.presetFileExtension = ".noise1preset";
    config.factoryPresets = factoryPresets (config.presetFileExtension);
    config.stateVersion = PluginProcessor::stateVersion;
    config.migrate = migrate;
    config.window = PluginProcessor::window;
    config.userSettingsFile = std::move (userSettingsFile);
    config.presetFolder = std::move (presetFolder);
    return config;
}

} // namespace

PluginProcessor::PluginProcessor() : PluginProcessor (plugkit::ui::UserSettings::defaultFile ("noise1"), {}) {}

PluginProcessor::PluginProcessor (juce::File userSettingsFile, juce::File presetFolder)
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "noise1", parameters::createLayout()),
      sessionState (*this, parameters, sessionConfig (std::move (userSettingsFile), std::move (presetFolder)))
{
}

void PluginProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    publishedSettings = reader.read();
    publishedSettings.quality = requestedQuality();
    engine.setSettings (publishedSettings);
    engine.prepare (sampleRate, maximumExpectedSamplesPerBlock, getMainBusNumOutputChannels());
    prepared = engine.latencySamples() ? publishedSettings.quality : Quality::live;
    tail = Engine::tailSecondsFor (heldSettings(), sampleRate);
    lastStart.reset();
    resetRequested = false;
    latency.reportNow (engine.latencySamples());
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Mono and stereo tracks, the same in and out.
    const auto& main = layouts.getMainOutputChannelSet();
    return layouts.getMainInputChannelSet() == main && (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo());
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    play (buffer, false);
}

void PluginProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    play (buffer, true);
}

bool PluginProcessor::discontinuity (int samples)
{
    const auto transport = plugkit::ui::hostTransport (getPlayHead());
    bool jump = resetRequested.exchange (false);
    if (lastStart && transport.timeInSamples)
    {
        // Stopped hosts may repeatedly supply the same position while processing
        // live input. A stationary stopped clock is not a seek.
        const bool stationary = ! wasPlaying && ! transport.isPlaying() && *lastStart == *transport.timeInSamples;
        if (! stationary && (*lastStart > std::numeric_limits<std::int64_t>::max() - lastLength
                             || *lastStart + lastLength != *transport.timeInSamples))
            jump = true;
    }
    lastStart = transport.timeInSamples;
    lastLength = samples;
    wasPlaying = transport.isPlaying();
    return jump;
}

void PluginProcessor::play (juce::AudioBuffer<float>& buffer, bool hostBypassed)
{
    const plugkit::NoSubnormals noSubnormals;
    if (buffer.getNumSamples() == 0)
        return;
    auto settings = heldSettings();
    settings.globalBypass = settings.globalBypass || hostBypassed;
    if (settings.globalBypass)
        audition = false;
    if (settings != publishedSettings)
    {
        publishedSettings = settings;
        engine.setSettings (settings);
    }
    if (discontinuity (buffer.getNumSamples()))
        engine.reset();
    engine.setListenRemoved (listeningRemoved());

    auto main = getBusBuffer (buffer, false, 0);
    engine.process (main.getArrayOfWritePointers(), main.getNumChannels(), main.getNumSamples());
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (const auto xml = sessionState.saved().createXml())
        copyXmlToBinary (*xml, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    setListenRemoved (false);
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;
    sessionState.restore (juce::ValueTree::fromXml (*xml));
    reset();
}

} // namespace noise1

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new noise1::PluginProcessor();
}
