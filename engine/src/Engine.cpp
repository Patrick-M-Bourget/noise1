#include "noise1/Engine.h"

#include <plugkit/AdaptiveDeHumStage.h>
#include <plugkit/Crossfade.h>
#include <plugkit/DeHumStage.h>
#include <plugkit/DelayLine.h>
#include <plugkit/Gate.h>
#include <plugkit/GatedDeHumStage.h>
#include <plugkit/LatestValue.h>
#include <plugkit/NonFinite.h>
#include <plugkit/SpectralDenoiseStage.h>
#include <plugkit/Units.h>

#include <atomic>
#include <bit>
#include <algorithm>
#include <cmath>

namespace noise1
{
using namespace plugkit::dynamics;

namespace
{
using Id = std::uint64_t;
static_assert (std::atomic<Id>::is_always_lock_free);

// Hash fields explicitly. Struct padding, byte order and compiler enum layout
// must not change the identity of a saved post-hum measurement.
Id fingerprint (const Hum& h)
{
    if (h.mode == HumMode::off)
        return 0;
    Id hash = static_cast<Id> (h.mode);
    for (double v : { h.frequencyHz, double (h.harmonics), h.depthDb, h.q, h.gateFloorDb, h.hysteresisDb })
        hash = (hash ^ std::bit_cast<Id> (v)) * 1099511628211ULL;
    return hash;
}

GateSettings gateSettings (const Expand& e)
{
    GateSettings g;
    g.on = e.enabled;
    g.thresholdDb = e.thresholdDb;
    g.rangeDb = e.rangeDb;
    g.inverseRatio = 1.0 / std::clamp (e.ratio, 1.0, 10.0);
    g.attackMs = e.attackMs;
    g.holdMs = e.holdMs;
    g.releaseMs = e.releaseMs;
    g.hysteresisDb = e.hysteresisDb;
    return g;
}

void configure (plugkit::Smoother& smoother, double rate, double value)
{
    smoother.configure (plugkit::glideTimeConstantSeconds * rate, 1.0e-6);
    smoother.reset (value);
}

struct Piece
{
    float data[2][plugkit::runSamples];
    float* channels[2] { data[0], data[1] };

    plugkit::AudioBlock copy (plugkit::AudioBlock source)
    {
        for (int c = 0; c < source.numChannels; ++c)
            std::copy_n (source.channels[c], source.numSamples, channels[c]);
        return { channels, source.numChannels, source.numSamples };
    }
};
} // namespace

struct Engine::Stream
{
    double rate;
    int channels, latency;
    Id clock = 0, latestLearn = 0;
    std::optional<Id> start;
    std::atomic<Id> sessionBarrier { 0 }, humId { 0 };
    Hum preparedHum;
    HumMode mode, target;
    DeHumStage fixed;
    GatedDeHumStage gated;
    AdaptiveDeHumStage adaptive;
    NoiseProfileLearner learner;
    // The control side needs a persistable measurement even if playback stops
    // before P5 acknowledges a hop. Transfer one immutable value at acceptance.
    plugkit::LatestValue<NoiseProfileSnapshot> accepted;
    std::optional<NoiseProfileExchange> exchange;
    SpectralDenoiseStage denoiser;
    GateStage gate;
    plugkit::DelayLine dryDelay;
    plugkit::Smoother mix, gain, bypass, transition;

    Stream (double sampleRate, int count, const Settings& s)
        : rate (sampleRate), channels (count), latency (latencySamplesFor (s, rate)),
          preparedHum (s.hum), mode (s.hum.mode), target (mode)
    {
        const auto& h = preparedHum;
        humId = fingerprint (h);
        fixed.prepare (rate, count);
        gated.prepare (rate, count);
        adaptive.prepare (rate, count);
        fixed.setSettings ({ true, h.frequencyHz, h.harmonics, h.depthDb, h.q }, true);
        gated.setSettings ({ true, h.frequencyHz, h.harmonics, h.depthDb, h.q, h.gateFloorDb, h.hysteresisDb }, true);
        adaptive.setSettings ({ true, h.frequencyHz, 30, 120, h.harmonics, h.depthDb, h.q, h.hysteresisDb }, true);
        if (latency)
        {
            exchange.emplace (rate, count, latency);
            denoiser.prepareUpdates (*exchange);
            learner.prepare (rate, count, latency);
            setDenoise (s.denoise);
        }
        dryDelay.prepare (count, latency);
        gate.prepare (rate, count);
        gate.setSettings (gateSettings (s.expand), DetectionSource::Internal, {}, true);
        configure (gain, rate, plugkit::decibelsToGain (s.outputGainDb));
        configure (mix, rate, std::clamp (s.mix, 0.0, 1.0));
        configure (bypass, rate, s.globalBypass ? 1.0 : 0.0);
        configure (transition, rate, 0);
    }

    void setDenoise (const Denoise& d)
    {
        denoiser.setControls ({ d.enabled ? static_cast<float> (d.amount) : 0.0f,
                                static_cast<float> (d.sensitivityDb), static_cast<float> (d.floorDb),
                                d.algorithm == Algorithm::wiener ? SpectralDenoiseMode::wiener
                                                                 : SpectralDenoiseMode::subtraction });
    }

    void startRun (HumMode requested)
    {
        // Complete the current crossfade before starting another, even under rapid automation.
        if (mode != target && transition.isSettled())
            mode = target;
        if (mode == target && mode != requested)
        {
            target = requested;
            transition.reset (0);
            transition.setTarget (1);
        }
        if (mode == HumMode::fixed || target == HumMode::fixed) fixed.startRun();
        if (mode == HumMode::gated || target == HumMode::gated) gated.startRun();
        if (mode == HumMode::adaptive || target == HumMode::adaptive) adaptive.startRun();
        gate.startRun();
    }

    void hum (HumMode selected, plugkit::AudioBlock piece)
    {
        switch (selected)
        {
            case HumMode::off: break;
            case HumMode::fixed: fixed.process (piece); break;
            case HumMode::gated: gated.process (piece); break;
            case HumMode::adaptive: adaptive.process (piece); break;
        }
    }

    void process (plugkit::AudioBlock piece)
    {
        // Reject malformed capture input before sanitizing it for the filters.
        // A bad sample outside the final partial capture must have no effect.
        const auto capture = learner.readout();
        if (capture.state == NoiseProfileLearner::State::capturing)
        {
            const int n = std::min (piece.numSamples, capture.requiredSamples - capture.receivedSamples);
            for (int c = 0; c < channels; ++c)
            {
                const auto* samples = piece.channels[c];
                if (std::any_of (samples, samples + n, [] (float x) { return ! std::isfinite (x); }))
                {
                    learner.consume ({ piece.channels, channels, n });
                    break;
                }
            }
        }
        plugkit::silenceNonFinite (piece);
        Piece dry, next;
        auto aligned = dry.copy (piece);
        if (latency)
            dryDelay.process (aligned);
        if (mode == target)
            hum (mode, piece);
        else
        {
            auto incoming = next.copy (piece);
            hum (mode, piece);
            hum (target, incoming);
            plugkit::crossfade (transition, piece, { incoming.channels, channels, piece.numSamples });
        }
        if (latency)
        {
            learner.consume ({ piece.channels, channels, piece.numSamples });
            denoiser.process (piece);
        }
        if (! gate.isOff())
            gate.process (piece, nullptr);
        for (int i = 0; i < piece.numSamples; ++i)
        {
            const auto m = mix.next(), trim = gain.next();
            for (int c = 0; c < channels; ++c)
            {
                auto& wet = piece.channels[c][i];
                wet = static_cast<float> (trim * ((1 - m) * aligned.channels[c][i] + m * wet));
            }
        }
        plugkit::crossfade (bypass, piece, { aligned.channels, channels, piece.numSamples });
        clock += static_cast<Id> (piece.numSamples);
    }
};

Engine::Engine() = default;
Engine::~Engine() = default;

void Engine::prepare (double rate, int, int channels)
{
    if (stream)
        submitLearned();
    std::lock_guard lock (sessionLock);
    stream.reset();
    if (! NoiseProfileCodec::validFormat (rate, channels, 1024))
        return;
    stream = std::make_unique<Stream> (rate, channels, current);
    stream->sessionBarrier = sessionGeneration;
    if (stream->exchange && ! session.empty())
        stream->exchange->restore (sessionGeneration, session);
}

void Engine::setSettings (const Settings& s)
{
    if (current == s)
        return;
    if (stream)
    {
        if (s.globalBypass || s.hum != current.hum || s.quality != current.quality)
            cancelLearn();
        if (s.expand != current.expand)
            stream->gate.setSettings (gateSettings (s.expand), DetectionSource::Internal, {}, false);
        if (s.denoise != current.denoise && stream->exchange)
            stream->setDenoise (s.denoise);
        stream->gain.setTarget (plugkit::decibelsToGain (s.outputGainDb));
        stream->bypass.setTarget (s.globalBypass ? 1.0 : 0.0);
        stream->mix.setTarget (std::clamp (s.mix, 0.0, 1.0));
        stream->preparedHum.mode = s.hum.mode;
        stream->humId = fingerprint (stream->preparedHum);
    }
    current = s;
}

bool Engine::reconfigurationPending() const
{
    return stream && (current.hum != stream->preparedHum || latencySamplesFor (current, stream->rate) != stream->latency);
}

double Engine::tailSecondsFor (const Settings&) { return 0.0; }
int Engine::latencySamplesFor (const Settings& s, double)
{
    return s.quality == Quality::live ? 0 : s.quality == Quality::monitor ? 1024 : 4096;
}

int Engine::latencySamples() const { return stream ? stream->latency : 0; }
Id Engine::position() const { return stream ? stream->clock : 0; }

double Engine::humConfidence() const
{
    return stream && stream->mode == HumMode::adaptive && stream->target == stream->mode
        ? stream->adaptive.bankReadout().confidence : -1.0;
}

bool Engine::beginLearn (Id at, Id generation)
{
    if (! stream || ! stream->exchange || current.globalBypass || reconfigurationPending()
        || stream->mode != current.hum.mode || stream->target != stream->mode
        || at < position() || generation <= stream->latestLearn || generation <= stream->sessionBarrier.load())
        return false;
    cancelLearn();
    stream->start = at;
    stream->latestLearn = generation;
    return true;
}

void Engine::cancelLearn()
{
    if (stream)
    {
        stream->start.reset();
        stream->learner.cancel();
    }
}

NoiseProfileLearner::Readout Engine::learnReadout() const
{
    return stream ? stream->learner.readout() : NoiseProfileLearner::Readout {};
}

bool Engine::acceptLearn (Id generation)
{
    if (! stream || generation <= stream->sessionBarrier.load() || ! stream->learner.accept (generation))
        return false;
    stream->accepted.publish ({ generation, *stream->learner.active(), true });
    return true;
}

bool Engine::submitLearned()
{
    std::lock_guard lock (sessionLock);
    if (! stream || ! stream->exchange)
        return false;
    const auto* capture = stream->accepted.takeLatest();
    if (! capture || capture->generation <= sessionGeneration
        || ! stream->exchange->replace (capture->generation, *capture->saved))
        return false;
    session = NoiseProfileCodec::encode (*capture->saved);
    sessionGeneration = capture->generation;
    invalidSession = false;
    return true;
}

bool Engine::restoreProfile (Id generation, NoiseProfileCodec::View bytes)
{
    std::lock_guard lock (sessionLock);
    if (generation <= sessionGeneration)
        return false;
    sessionGeneration = generation;
    if (stream)
        stream->sessionBarrier = generation;
    invalidSession = ! NoiseProfileCodec::decode (bytes);
    session = invalidSession ? Bytes {} : Bytes (bytes.begin(), bytes.end());
    if (stream && stream->exchange)
        stream->exchange->restore (generation, bytes);
    return ! invalidSession;
}

bool Engine::clearProfile (Id generation)
{
    std::lock_guard lock (sessionLock);
    if (generation <= sessionGeneration)
        return false;
    if (stream && stream->exchange && ! stream->exchange->clear (generation))
        return false;
    sessionGeneration = generation;
    if (stream)
        stream->sessionBarrier = generation;
    invalidSession = false;
    session.clear();
    return true;
}

Engine::Bytes Engine::saveProfile() const
{
    std::lock_guard lock (sessionLock);
    return session;
}

ProfileStatus Engine::profileStatus() const
{
    std::lock_guard lock (sessionLock);
    if (invalidSession)
        return ProfileStatus::invalid;
    auto p = NoiseProfileCodec::decode (session);
    if (! p) return ProfileStatus::empty;
    if (! stream || ! stream->latency) return ProfileStatus::live;
    if (stream->rate != p->sampleRate) return ProfileStatus::wrongRate;
    if (stream->channels != p->numChannels) return ProfileStatus::wrongLayout;
    if (stream->latency != p->windowSize) return ProfileStatus::wrongWindow;
    return p->humFingerprint == stream->humId.load() ? ProfileStatus::ready : ProfileStatus::staleHum;
}

void Engine::process (float* const* channels, int count, int samples)
{
    if (samples <= 0)
        return;
    if (! stream || count != stream->channels)
    {
        plugkit::silenceNonFinite ({ channels, count, samples });
        return;
    }
    auto& s = *stream;
    if (s.latestLearn && s.latestLearn <= s.sessionBarrier.load())
    {
        s.learner.clear();
        s.start.reset();
        s.latestLearn = 0;
    }
    for (int offset = 0; offset < samples;)
    {
        if (s.start && *s.start == s.clock)
        {
            s.learner.begin (s.latestLearn, s.humId.load());
            s.start.reset();
        }
        const int phase = static_cast<int> (s.clock % plugkit::runSamples);
        if (phase == 0)
            s.startRun (current.hum.mode);
        int n = std::min (samples - offset, plugkit::runSamples - phase);
        if (s.start && *s.start - s.clock < static_cast<Id> (n))
            n = static_cast<int> (*s.start - s.clock);
        float* piece[] { channels[0] + offset, count == 2 ? channels[1] + offset : nullptr };
        s.process ({ piece, count, n });
        offset += n;
    }
}

} // namespace noise1
