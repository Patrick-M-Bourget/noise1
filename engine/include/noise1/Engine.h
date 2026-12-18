#pragma once

#include "noise1/Settings.h"
#include <plugkit/NoiseProfileCodec.h>

#include <cstdint>
#include <memory>
#include <mutex>

namespace noise1
{

enum class ProfileStatus { empty, invalid, live, wrongRate, wrongLayout, wrongWindow, staleHum, ready };

class Engine
{
public:
    Engine();
    ~Engine();

    // Stopped only, including a transport discontinuity. Rebuild history, keep the
    // saved profile and apply deferred detector and quality changes.
    void prepare (double sampleRate, int maximumBlockSize, int numChannels);
    static double tailSecondsFor (const Settings&);
    static int latencySamplesFor (const Settings&, double sampleRate);
    int latencySamples() const;
    bool reconfigurationPending() const;

    // Render thread. Commands use stream positions starting at zero after prepare.
    // Split a callback at a settings or cancellation event. Learn can be scheduled
    // inside a later block. All generations share one increasing sequence.
    void setSettings (const Settings&);
    const Settings& settings() const { return current; }
    void process (float* const* channels, int numChannels, int numSamples);
    std::uint64_t position() const;
    bool beginLearn (std::uint64_t at, std::uint64_t generation);
    void cancelLearn();
    plugkit::dynamics::NoiseProfileLearner::Readout learnReadout() const;
    bool acceptLearn (std::uint64_t generation);
    double humConfidence() const;

    // Control threads only, never in the callback. Call submitLearned after
    // acceptance. Offline, call it synchronously between blocks. Keep control work
    // quiescent during prepare. Snapshot bytes belong to the caller.
    using Bytes = plugkit::dynamics::NoiseProfileCodec::Bytes;
    bool submitLearned();
    bool restoreProfile (std::uint64_t generation, plugkit::dynamics::NoiseProfileCodec::View bytes);
    bool clearProfile (std::uint64_t generation);
    Bytes saveProfile() const;
    ProfileStatus profileStatus() const;

private:
    struct Stream;
    std::unique_ptr<Stream> stream;
    Settings current;
    mutable std::mutex sessionLock; // UI and host state methods only
    Bytes session;
    std::uint64_t sessionGeneration = 0;
    bool invalidSession = false;
};

} // namespace noise1
