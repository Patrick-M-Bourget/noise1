#pragma once

#include <atomic>

#include "noise1/Settings.h"
#include <plugkit/NoiseProfileCodec.h>

#include <plugkit/TapRing.h>
#include <cstdint>
#include <memory>
#include <optional>
#include <mutex>

namespace noise1
{

enum class ProfileStatus { empty, invalid, live, wrongRate, wrongLayout, wrongWindow, staleHum, ready };

class Engine
{
public:
    double autoGainDb() const { return autoGainNow.load (std::memory_order_relaxed); }
    Engine();
    ~Engine();

    // Stopped only. Rebuild history, keep the
    // saved profile and apply deferred quality changes.
    void prepare (double sampleRate, int maximumBlockSize, int numChannels);
    // Tail after the aligned last sample. flushSamples includes latency as well.
    static double tailSecondsFor (const Settings&, double sampleRate = 44100.0);
    int flushSamples() const;
    static int latencySamplesFor (const Settings&, double sampleRate);
    int latencySamples() const;
    bool reconfigurationPending() const;
    // Render thread. Learn must wait until only one bank feeds the post-Hum tap.
    bool humTransitioning() const;

    // Render thread. Commands use stream positions starting at zero after prepare or reset.
    // Split a callback at a settings or cancellation event. Learn can be scheduled
    // inside a later block. All generations share one increasing sequence.
    void setSettings (const Settings&);
    void reset();
    void setListenRemoved (bool listen);
    bool listeningRemoved() const;
    // Overwrite a block with the response to silence. Feed flushSamples() in total.
    void flush (float* const* channels, int numChannels, int numSamples);
    const Settings& settings() const { return current; }
    struct InputMonitor
    {
        plugkit::MeanTap& spectrum;
        float peaks[2] {};
    };
    void process (float* const* channels, int numChannels, int numSamples, InputMonitor* monitor = nullptr);
    std::uint64_t position() const;
    bool beginLearn (std::uint64_t at, std::uint64_t generation);
    void cancelLearn();
    plugkit::dynamics::NoiseProfileLearner::Readout learnReadout() const;
    bool acceptLearn (std::uint64_t generation);
    double humConfidence() const;
    Hum soundingHum() const;
    // Single display reader. Only actual post-hum capture samples enter this tap.
    plugkit::MeanTap captureTap;

    // Control threads only, never in the callback. Call submitLearned after
    // acceptance. Offline, call it synchronously between blocks. Keep control work
    // quiescent during prepare. Snapshot bytes belong to the caller.
    using Bytes = plugkit::dynamics::NoiseProfileCodec::Bytes;
    bool submitLearned();
    bool restoreProfile (std::uint64_t generation, plugkit::dynamics::NoiseProfileCodec::View bytes);
    bool clearProfile (std::uint64_t generation);
    Bytes saveProfile() const;
    // Copy only when a control-side reader has missed a new generation.
    std::optional<Bytes> changedProfile (std::uint64_t& lastGeneration) const;
    // A coherent display snapshot. Session data and activation belong to the
    // same generation even when host restore runs on a worker.
    using Profile = plugkit::dynamics::NoiseProfile;
    ProfileStatus profileStatus (std::optional<Profile>* saved = nullptr, bool* activated = nullptr) const;

private:
    struct Stream;
    std::unique_ptr<Stream> stream;
    Settings current;
    std::atomic<double> autoGainNow { 0 };
    mutable std::mutex sessionLock; // UI and host state methods only
    Bytes session;
    std::optional<Profile> decoded;
    std::uint64_t sessionGeneration = 0;
    bool invalidSession = false;
};

} // namespace noise1
