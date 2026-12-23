#pragma once

#include "Parameters.h"
#include "noise1/Engine.h"
#include "plugkit/ui/LatencyReporter.h"
#include "plugkit/ui/Session.h"
#include "plugkit/ui/staple/Tokens.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <plugkit/LatestValue.h>
#include <atomic>
#include <mutex>
#include <optional>

namespace noise1
{

// The Plugin Shell: the JUCE processor around the Engine. It turns the host parameters into Settings once a block, and
// saves, restores and edits them through its Session: Presets, A/B Compare and undo and redo. It tells the host the
// Engine's prepared latency at prepareToPlay. A test's
// processor derives from it only to keep its per-user settings and User Presets in a folder of its own.
class PluginProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    // As it ships: the per-user settings in UserSettings::defaultFile ("noise1"), and User Presets in
    // Documents/noise1/Presets.
    PluginProcessor();
    // With the per-user settings file and the User Preset folder given, so a test keeps both in a folder of its own.
    PluginProcessor (juce::File userSettingsFile, juce::File presetFolder);

    ~PluginProcessor() override { stopTimer(); }

    using Learner = plugkit::dynamics::NoiseProfileLearner;
    struct Reading
    {
        Learner::Readout capture;
        Hum hum;
        double confidence = -1;
        bool bypassed = false, rejected = false, settling = false;
        std::uint64_t command = 0;
    };
    struct Display : Reading
    {
        ProfileStatus status = ProfileStatus::empty;
        std::optional<plugkit::dynamics::NoiseProfile> profile;
        bool activated = false, pending = false;
        int channels = 0;
        double rate = 0;
    };
    // Message thread. Does not give the editor a pointer into the render state.
    Display display();
    bool learn();
    // Includes the gap between the button press and the first recorded block.
    bool learnInProgress() const
    {
        const auto request = command.load();
        return (request & 1) != 0 && request != finished.load();
    }
    void cancel();
    void clear();
    plugkit::MeanTap inputTap;
    plugkit::MeanTap& captureTap() { return engine.captureTap; }
    struct Peaks
    {
        double inLeft, inRight, outLeft, outRight;
        bool removed = false;
    };
    double preparedRate() const { return rate.load(); }
    plugkit::TapRing<Peaks, 16> peaks;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override { setListenRemoved (false); }
    void reset() override { resetRequested = true; }

    // Quality is a non-automatable request. The next prepare is the only point
    // at which the delay and the host's compensation may change.
    void requestQuality (Quality q) { requested = q; }
    Quality requestedQuality() const { return requested.load(); }
    Quality preparedQuality() const { return prepared.load(); }
    bool qualityPending() const { return requestedQuality() != preparedQuality(); }
    void setListenRemoved (bool listen) { audition = listen && ! reader.read().globalBypass; }
    bool listeningRemoved() const { return audition.load(); }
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
    // Conservative ring-out after the aligned last sample.
    double getTailLengthSeconds() const override { return tail.load(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    // The version of the saved state's format, and of a Preset's. Restoring a session or loading a Preset brings an
    // older one up to it one version at a time. Bump it, and add a step to the migration, whenever the format changes.
    // Version 1 is the parameters' state with its version; version 2 adds A/B Compare.
    // Version 3 adds the module controls and optional calibrated session profile.
    // Version 4 keeps a PresetData child on the active comparison, each
    // inactive side and the settings in user presets.
    static constexpr int stateVersion = 4;
    // The window's logical size (as at 100% UI Scale), and its limits: at the minimum the header's groups fit.
    static constexpr plugkit::ui::Session::Window window { { staple::tokens::layout::editorLargeWidth, staple::tokens::layout::editorLargeHeight },
                                                       { 960, 600 }, { 2560, 1600 } };

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // The session state the editor edits through: the undo history, A/B Compare and the Preset Library.
    plugkit::ui::Session& session() { return sessionState; }
    // The host parameters, which the editor's controls attach to.
    juce::AudioProcessorValueTreeState& parameterState() { return parameters; }
    double autoGainDb() const { return engine.autoGainDb(); }
    // The Settings the host parameters hold, as the Plugin Shell hands them to the Engine. Any thread.
    Settings heldSettings() const
    {
        auto settings = reader.read();
        settings.quality = preparedQuality();
        return settings;
    }
    // Tests can tick the reporter to check that no callback queued a change.
    void reportLatency() { latency.report(); }

private:
    juce::ValueTree capturePresetData();
    void applyPresetData (const juce::ValueTree&);
    void timerCallback() override;
    // The low bit selects Learn. Even commands cancel or invalidate work.
    std::atomic<std::uint64_t> sequence { 0 }, command { 0 }, finished { 0 };
    std::uint64_t handled = 0, learning = 0;
    std::atomic<int> channels { 0 };
    std::atomic<double> rate { 0 };
    plugkit::LatestValue<Reading> readings;
    Reading latest;
    void play (juce::AudioBuffer<float>& buffer, bool hostBypassed);
    bool discontinuity (int samples);

    static_assert (std::atomic<Quality>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    std::atomic<Quality> requested { Quality::monitor }, prepared { Quality::monitor };
    std::atomic<bool> audition { false }, resetRequested { false };
    std::atomic<double> tail { 0 };
    std::optional<std::int64_t> lastStart;
    int lastLength = 0;
    bool wasPlaying = false;

    juce::AudioProcessorValueTreeState parameters;
    parameters::SettingsReader reader { parameters };
    Engine engine;
    // Message and host-state threads only. Cache the encoded profile for the
    // header's Modified check, which can run on every editor tick.
    std::mutex dataLock;
    std::uint64_t encodedGeneration = 0;
    juce::String encodedProfile;
    plugkit::ui::Session sessionState;
    // The Settings last handed to the Engine, on the audio thread only.
    Settings publishedSettings;
    double requestedTail = 0;
    // Only prepareToPlay publishes the actual latency.
    plugkit::ui::LatencyReporter latency { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};

} // namespace noise1
