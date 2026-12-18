#pragma once

#include "Parameters.h"
#include "noise1/Engine.h"
#include "plugkit/ui/LatencyReporter.h"
#include "plugkit/ui/Session.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace noise1
{

// The Plugin Shell: the JUCE processor around the Engine. It turns the host parameters into Settings once a block, and
// saves, restores and edits them through its Session: Presets, A/B Compare and undo and redo. It tells the host the
// Engine's tail and latency for the settings it plays, and tells it again when a setting changes the latency. Not final: a test's
// processor derives from it only to keep its per-user settings and User Presets in a folder of its own.
class PluginProcessor : public juce::AudioProcessor
{
public:
    // As it ships: the per-user settings in UserSettings::defaultFile ("noise1"), and User Presets in
    // Documents/noise1/Presets.
    PluginProcessor();
    // With the per-user settings file and the User Preset folder given, so a test keeps both in a folder of its own.
    PluginProcessor (juce::File userSettingsFile, juce::File presetFolder);

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using AudioProcessor::processBlock;
    // The host's own bypass: played as processBlock() plays, with Global Bypass forced on, so it glides in and out
    // click-free. The Global Bypass host parameter isn't written.
    void processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // The Engine's tail for the settings the host parameters hold. Hosts read it when they choose, often as playback
    // starts.
    double getTailLengthSeconds() const override { return Engine::tailSecondsFor (heldSettings()); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    // The version of the saved state's format, and of a Preset's. Restoring a session or loading a Preset brings an
    // older one up to it one version at a time. Bump it, and add a step to the migration, whenever the format changes.
    // Version 1 is the parameters' state with its version; version 2 adds A/B Compare.
    static constexpr int stateVersion = 2;
    // The window's logical size (as at 100% UI Scale), and its limits: at the minimum the header's groups fit.
    static constexpr plugkit::ui::Session::Window window { { 1200, 760 }, { 960, 600 }, { 2560, 1600 } };

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // The session state the editor edits through: the undo history, A/B Compare and the Preset Library.
    plugkit::ui::Session& session() { return sessionState; }
    // The host parameters, which the editor's controls attach to.
    juce::AudioProcessorValueTreeState& parameterState() { return parameters; }
    // The Settings the host parameters hold, as the Plugin Shell hands them to the Engine. Any thread.
    Settings heldSettings() const { return reader.read(); }
    // Brings the latency the host has up to the Engine's for the settings last played. Message thread: a timer does it
    // every plugkit::ui::LatencyReporter::intervalMs, and a test calls it as the timer would.
    void reportLatency() { latency.report(); }

private:
    void play (juce::AudioBuffer<float>& buffer, bool hostBypassed);

    juce::AudioProcessorValueTreeState parameters;
    parameters::SettingsReader reader { parameters };
    plugkit::ui::Session sessionState;
    Engine engine;
    // The Settings last handed to the Engine, on the audio thread only.
    Settings publishedSettings;
    bool publishedSincePrepare = false;
    // The Engine's latency, posted from the audio thread and given to the host on the message thread.
    plugkit::ui::LatencyReporter latency { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};

} // namespace noise1
