#include "noise1/Engine.h"

#include <plugkit/AdaptiveDeHumStage.h>
#include <plugkit/Crossfade.h>
#include <plugkit/DeHumStage.h>
#include <plugkit/DelayLine.h>
#include <plugkit/Gate.h>
#include <plugkit/GatedDeHumStage.h>
#include <plugkit/LatestValue.h>
#include <plugkit/NonFinite.h>
#include <plugkit/MeasuredAutoGain.h>
#include <plugkit/SpectralDenoiseStage.h>
#include <plugkit/Units.h>

#include <atomic>
#include <bit>
#include <numbers>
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

// Detect attacks in the linked post-Hum signal. A short protection envelope
// keeps a long spectral frame from smearing an onset. When expansion follows
// denoising, extend protection into the decay so the two reductions do not
// compound on the end of a note. The detector always runs on aligned samples.
struct Preservation
{
    double fastPole, bodyPole, slowPole, attackRelease, fade, recovery, sustainPole;
    double band[2] {};
    double fast {}, body {}, slow {}, attack {}, decay {}, contribution {}, peak {};
    int hold {}, warm {}, holdSamples {}, warmSamples {};

    explicit Preservation (double rate)
        : fastPole (plugkit::onePoleCoefficient (.001 * rate)),
          bodyPole (plugkit::onePoleCoefficient (.005 * rate)),
          slowPole (plugkit::onePoleCoefficient (.080 * rate)),
          attackRelease (std::exp (-1 / (.025 * rate))),
          fade (plugkit::onePoleCoefficient (.008 * rate)),
          recovery (plugkit::onePoleCoefficient (.2 * rate)),
          sustainPole (plugkit::onePoleCoefficient (rate / (2 * std::numbers::pi * 3500))),
          holdSamples (int (.4 * rate)), warmSamples (int (.04 * rate)) {}

    // Return only the low/mid part of the lost sustain. Restoring the
    // entire residual would bring broadband hiss back with the note.
    float restore (int c, double weight, double reference, float wet)
    {
        band[c] += sustainPole * (reference - wet - band[c]);
        return weight > 0 ? static_cast<float> (wet + weight * band[c]) : wet;
    }

    struct Weights { double onset, release; };

    Weights next (double power, double combinedAmount)
    {
        fast += fastPole * (power - fast);
        body += bodyPole * (power - body);
        // Bootstrap the comparison level from actual audio, excluding
        // the FFT startup zeros. A stationary input should not key itself.
        if (warm < warmSamples)
        {
            slow += (power - slow) / ++warm;
            return {};
        }
        slow += slowPole * (power - slow);
        const double baseline = std::max (slow, 1e-16);
        attack = std::max (attack * attackRelease, .65 * std::clamp ((fast / baseline - 3) / 4, 0., 1.));
        if (body > 3.5 * baseline)
        {
            if (! hold) peak = 0;
            hold = holdSamples;
        }
        if (hold > 0)
        {
            peak = std::max (peak, body);
            --hold;
        }
        // Scale protection in as the 5 ms energy falls from 75% to 25%
        // of its peak. A sustained level leaves full suppression available.
        const double target = hold > 0 ? .9 * std::clamp (1.5 - 2 * body / std::max (peak, 1e-16), 0., 1.) : 0.;
        decay += (target > decay ? fade : recovery) * (target - decay);
        contribution += fade * (combinedAmount - contribution);
        return { attack, contribution * decay };
    }
};

struct Piece
{
    float data[2][plugkit::runSamples];
    float* channels[2] { data[0], data[1] };

    // Feed delayed references straight into scratch. At zero latency the
    // source must still survive the in-place processing that follows.
    plugkit::AudioBlock copy (plugkit::AudioBlock source, plugkit::DelayLine* delay = nullptr)
    {
        plugkit::AudioBlock result { channels, source.numChannels, source.numSamples };
        if (delay && delay->getLength() > 0)
        {
            delay->process ({ source.channels, source.numChannels, source.numSamples }, result, delay->getLength());
            return result;
        }
        for (int c = 0; c < source.numChannels; ++c)
            std::copy_n (source.channels[c], source.numSamples, channels[c]);
        return result;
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
    // Only the silent slot is retuned. The audible slot keeps its filter
    // history until the fade finishes. Neither slot moves or resizes.
    struct Bank
    {
        Hum settings;
        // Mirror the stages' nominal depth glide for tail and capture timing.
        // Actual per-harmonic engagement remains internal to the detector.
        plugkit::Smoother q, depth;
        DeHumStage fixed;
        GatedDeHumStage gated;
        AdaptiveDeHumStage adaptive;

        void prepare (double sampleRate, int count)
        {
            q.configure (plugkit::glideTimeConstantSeconds * sampleRate, 1.0e-4);
            depth.configure (plugkit::glideTimeConstantSeconds * sampleRate, 1.0e-4);
            fixed.prepare (sampleRate, count);
            gated.prepare (sampleRate, count);
            adaptive.prepare (sampleRate, count);
        }

        void retune (const Hum& h)
        {
            settings = h;
            q.reset (h.q);
            depth.reset (h.depthDb);
            switch (h.mode)
            {
                case HumMode::off: break;
                case HumMode::fixed:
                    fixed.retune ({ true, h.frequencyHz, h.harmonics, h.depthDb, h.q });
                    break;
                case HumMode::gated:
                    gated.retune ({ true, h.frequencyHz, h.harmonics, h.depthDb, h.q, h.gateFloorDb, h.hysteresisDb });
                    break;
                case HumMode::adaptive:
                    adaptive.retune ({ true, h.frequencyHz, 30, 120, h.harmonics, h.depthDb, h.q, h.hysteresisDb });
                    break;
            }
        }

        bool canAdjust (const Hum& h) const
        {
            return h.mode == settings.mode && h.harmonics == settings.harmonics
                && std::bit_cast<Id> (h.frequencyHz) == std::bit_cast<Id> (settings.frequencyHz);
        }

        void adjust (const Hum& h)
        {
            // Keep filter histories, adaptive scan windows and detector envelopes
            // intact when a knob moves without changing the bank's topology.
            if (settings == h && q.isSettled()) return;
            q.setTarget (h.q);
            q.skip (plugkit::runSamples);
            depth.setTarget (h.depthDb);
            settings = h;
            switch (h.mode)
            {
                case HumMode::off: break;
                case HumMode::fixed:
                    fixed.setSettings ({ true, h.frequencyHz, h.harmonics, h.depthDb, q.value() });
                    break;
                case HumMode::gated:
                    gated.updateControls ({ true, h.frequencyHz, h.harmonics, h.depthDb, q.value(), h.gateFloorDb, h.hysteresisDb });
                    break;
                case HumMode::adaptive:
                    adaptive.updateControls ({ true, h.frequencyHz, 30, 120, h.harmonics, h.depthDb, q.value(), h.hysteresisDb });
                    break;
            }
        }

        Hum audible() const
        {
            auto h = settings;
            h.q = q.value();
            h.depthDb = depth.value();
            return h;
        }

        void startRun()
        {
            depth.skip (plugkit::runSamples);
            switch (settings.mode)
            {
                case HumMode::off: break;
                case HumMode::fixed: fixed.startRun(); break;
                case HumMode::gated: gated.startRun(); break;
                case HumMode::adaptive: adaptive.startRun(); break;
            }
        }

        void process (plugkit::AudioBlock piece)
        {
            switch (settings.mode)
            {
                case HumMode::off: break;
                case HumMode::fixed: fixed.process (piece); break;
                case HumMode::gated: gated.process (piece); break;
                case HumMode::adaptive: adaptive.process (piece); break;
            }
        }
    };
    Bank slots[2];
    Bank *active = &slots[0], *incoming = &slots[1];
    bool fading = false;
    bool removed = false;
    NoiseProfileLearner learner;
    // The control side needs a persistable measurement even if playback stops
    // before P5 acknowledges a hop. Transfer one immutable value at acceptance.
    plugkit::LatestValue<NoiseProfileSnapshot> accepted;
    std::optional<NoiseProfileExchange> exchange;
    SpectralDenoiseStage denoiser;
    GateStage gate;
    plugkit::DelayLine dryDelay, referenceDelay, bypassDelay;
    plugkit::InputStage input;
    plugkit::OutputStage output;
    plugkit::MeasuredAutoGain compensation;
    double correction = 0;

    double correctionFor (const Settings& s) const
    {
        return s.autoGain && ! removed && s.mix > 0
                   ? std::clamp (compensation.correctionDb(), -6.0, 6.0) : 0;
    }

    void setOutput (const Settings& s, double gain, bool snap)
    {
        correction = gain;
        output.setSettings ({ s.outputGainDb, s.outputPan, s.panMode, s.phaseInvert }, correction, snap);
    }

    void applyTrims (const Settings& s, bool snap)
    {
        input.setSettings ({ s.inputGainDb, s.inputPan }, snap);
        setOutput (s, correctionFor (s), snap);
    }

    Preservation preservation;
    double spectralAmount {};
    plugkit::Smoother mix, bypass, transition;

    Stream (double sampleRate, int count, const Settings& s)
        : rate (sampleRate), channels (count), latency (latencySamplesFor (s, rate)),
          preservation (rate)
    {
        humId = fingerprint (s.hum);
        for (auto& slot : slots) slot.prepare (rate, count);
        active->retune (s.hum);
        if (latency)
        {
            referenceDelay.prepare (count, latency);
            exchange.emplace (rate, count, latency);
            denoiser.prepareUpdates (*exchange);
            learner.prepare (rate, count, latency);
            setDenoise (s.denoise);
        }
        dryDelay.prepare (count, latency);
        gate.prepare (rate, count);
        gate.setSettings (gateSettings (s.expand), DetectionSource::Internal, {}, true);
        bypassDelay.prepare (count, latency);
        input.prepare (rate, count);
        output.prepare (rate, count);
        compensation.prepare (rate, count, count);
        applyTrims (s, true);
        configure (mix, rate, std::clamp (s.mix, 0.0, 1.0));
        configure (bypass, rate, s.globalBypass ? 1.0 : 0.0);
        // Settle in about 50 ms. Bound the time a rapid edit waits for an idle slot.
        transition.configure (0.003 * rate, 1.0e-6);
    }

    void setDenoise (const Denoise& d)
    {
        spectralAmount = d.enabled ? std::clamp (d.amount, 0.0, 1.0) : 0;
        denoiser.setControls ({ static_cast<float> (spectralAmount),
                                static_cast<float> (d.sensitivityDb), static_cast<float> (d.floorDb),
                                d.algorithm == Algorithm::wiener ? SpectralDenoiseMode::wiener
                                                                 : SpectralDenoiseMode::subtraction });
    }

    void reset (const Settings& s)
    {
        dryDelay.clear();
        if (latency) referenceDelay.clear();
        preservation = Preservation (rate);
        active->retune (s.hum);
        fading = false;
        transition.reset (0);
        bypassDelay.clear();
        compensation.reset (0);
        applyTrims (s, true);
        bypass.reset (s.globalBypass ? 1.0 : 0.0);
        mix.reset (std::clamp (s.mix, 0.0, 1.0));

        // The pinned Gate has no reset entry point. A zero-length level hold
        // expires prior peaks on the first silent sample. A missing external key
        // opens the gate and clears its hold. The short pole reaches settledDb
        // within one run even at 192 kHz. Restore the real settings immediately.
        Piece zeros {};
        plugkit::AudioBlock run { zeros.channels, channels, plugkit::runSamples };
        GateSettings clear;
        clear.levelHoldMs = clear.rangeDb = 0;
        clear.attackMs = clear.releaseMs = 0.001;
        gate.setSettings (clear, DetectionSource::Internal, {}, true);
        gate.startRun();
        gate.process (run, nullptr);
        gate.setSettings (clear, DetectionSource::External, {}, true);
        gate.startRun();
        gate.process (run, nullptr);
        gate.setSettings (gateSettings (s.expand), DetectionSource::Internal, {}, true);

        // Drain P5 through the last frame that touched pre-seek samples and
        // its overlap. End on a hop boundary. No FFT rebuild or profile reload.
        if (latency && clock)
        {
            const int phase = static_cast<int> (clock % static_cast<Id> (latency / 2));
            int remaining = 2 * latency - phase;
            while (remaining > 0)
            {
                const int n = std::min (remaining, latency);
                for (int c = 0; c < channels; ++c)
                    std::fill_n (drain[c], n, 0.0f);
                denoiser.process ({ drain, channels, n });
                remaining -= n;
            }
        }
        clock = 0;
    }

    float scratch[2][NoiseProfile::maxWindow] {};
    float* drain[2] { scratch[0], scratch[1] };

    void startRun (const Hum& requested)
    {
        if (fading && transition.isSettled())
        {
            std::swap (active, incoming);
            fading = false;
        }
        // Coalesce automation while both slots are in use. Never fade to
        // an intermediate setting that has already been superseded.
        if (! fading)
        {
            if (requested.mode == HumMode::off && active->settings.mode == HumMode::off)
            {
                if (active->settings != requested) active->retune (requested);
            }
            else if (active->canAdjust (requested))
                active->adjust (requested);
            else
            {
                incoming->retune (requested);
                fading = true;
                transition.reset (0);
                transition.setTarget (1);
            }
        }
        active->startRun();
        if (fading) incoming->startRun();
        gate.startRun();
    }

    void process (plugkit::AudioBlock piece, plugkit::MeanTap& tap, InputMonitor* meter, bool measure)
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
        Piece dry, next, original;
        // Keep the latency line warm while bypass is inaudible. A new
        // bypass request needs the preceding input on its very first sample.
        const bool needDirect = ! bypass.isSettled() || bypass.value() != 0;
        if (needDirect)
            original.copy (piece, &bypassDelay);
        else if (latency)
            bypassDelay.write ({ piece.channels, channels, piece.numSamples });
        input.process (piece);
        if (meter)
        {
            meter->spectrum.push ({ piece.channels, channels, piece.numSamples });
            for (int c = 0; c < channels; ++c)
            {
                auto peak = meter->peaks[c];
                for (int i = 0; i < piece.numSamples; ++i)
                    peak = std::max (peak, std::abs (piece.channels[c][i]));
                meter->peaks[c] = peak;
            }
        }
        // At full wet in Live mode the input is needed only here, before
        // processing. Auto Gain must keep measuring even while switched off.
        const bool moving = ! mix.isSettled();
        const bool blend = removed || moving || mix.value() != 1;
        const auto aligned = latency || blend ? dry.copy (piece, &dryDelay) : piece;
        if (measure)
            compensation.measureInput ({ aligned.channels, channels, piece.numSamples });
        if (! fading)
            active->process (piece);
        else
        {
            auto other = next.copy (piece);
            active->process (piece);
            incoming->process (other);
            plugkit::crossfade (transition, piece, { other.channels, channels, piece.numSamples });
        }
        int leading = 0;
        if (latency)
        {
            if (capture.state == NoiseProfileLearner::State::capturing)
                tap.push ({ piece.channels, channels, std::min (piece.numSamples, capture.requiredSamples - capture.receivedSamples) });
            learner.consume ({ piece.channels, channels, piece.numSamples });
            next.copy (piece, &referenceDelay);
            denoiser.process (piece);
            // After a seek, P5's internal timeline is already running. Discard
            // any pre-echo of the first new frame before it can key the Gate.
            if (clock < static_cast<Id> (latency))
            {
                leading = std::min (piece.numSamples, latency - static_cast<int> (clock));
                for (int c = 0; c < channels; ++c)
                    std::fill_n (piece.channels[c], leading, 0.0f);
            }
        }
        const bool expanding = ! gate.isOff();
        const double inverseChannels = 1.0 / channels;
        double release[plugkit::runSamples] {};
        if (latency)
            for (int i = leading; i < piece.numSamples; ++i)
            {
                double power = 0;
                bool changed = false;
                for (int c = 0; c < channels; ++c)
                {
                    const double x = next.data[c][i];
                    power += x * x;
                    if (expanding)
                        changed |= std::abs (piece.channels[c][i] - x) > 1e-10;
                }
                // Use the actual P5 correction. Denoise can be enabled
                // without a compatible profile, in which case Expand must
                // behave exactly as it would on the aligned post-Hum signal.
                const auto protection = preservation.next (power * inverseChannels, changed ? spectralAmount : 0.);
                release[i] = protection.release;
                if (protection.onset <= 0)
                    continue;
                for (int c = 0; c < channels; ++c)
                {
                    auto& sample = piece.channels[c][i];
                    const double difference = double (next.data[c][i]) - sample;
                    if (std::abs (difference) > 0)
                        sample = static_cast<float> (sample + protection.onset * difference);
                }
            }
        if (expanding)
            gate.process (piece, nullptr);
        if (latency)
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < piece.numSamples; ++i)
                {
                    auto& wet = piece.channels[c][i];
                    wet = preservation.restore (c, release[i], next.data[c][i], wet);
                }
        if (blend)
            for (int i = 0; i < piece.numSamples; ++i)
            {
                const auto m = moving ? mix.next() : mix.value();
                for (int c = 0; c < channels; ++c)
                {
                    auto& wet = piece.channels[c][i];
                    const double drySample = aligned.channels[c][i];
                    const double monitor = removed ? drySample - wet : (1 - m) * drySample + m * wet;
                    wet = static_cast<float> (monitor);
                }
            }
        if (measure)
            compensation.measureOutput ({ piece.channels, channels, piece.numSamples });
        output.process (piece);
        if (needDirect)
            plugkit::crossfade (bypass, piece, { original.channels, channels, piece.numSamples });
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
    autoGainNow.store (0, std::memory_order_relaxed);
    if (! NoiseProfileCodec::validFormat (rate, channels, 1024))
        return;
    captureTap.prepare (rate);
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
        if (s.globalBypass)
            stream->removed = false;
        if (s.globalBypass || s.hum != current.hum || s.quality != current.quality)
            cancelLearn();
        if (s.expand != current.expand)
            stream->gate.setSettings (gateSettings (s.expand), DetectionSource::Internal, {}, false);
        if (s.denoise != current.denoise && stream->exchange)
            stream->setDenoise (s.denoise);
        stream->applyTrims (s, false);
        stream->bypass.setTarget (s.globalBypass ? 1.0 : 0.0);
        stream->mix.setTarget (std::clamp (s.mix, 0.0, 1.0));
        stream->humId = fingerprint (s.hum);
    }
    current = s;
}

bool Engine::reconfigurationPending() const
{
    return stream && latencySamplesFor (current, stream->rate) != stream->latency;
}

bool Engine::humTransitioning() const
{
    if (! stream) return false;
    const auto& active = stream->active->settings;
    return stream->fading || ! stream->active->q.isSettled() || ! stream->active->depth.isSettled()
        || (active != current.hum && (active.mode != HumMode::off || current.hum.mode != HumMode::off));
}

void Engine::setListenRemoved (bool listen)
{
    if (stream && stream->removed != (listen && ! current.globalBypass))
    {
        stream->removed = listen && ! current.globalBypass;
        stream->applyTrims (current, false);
    }
}

bool Engine::listeningRemoved() const { return stream && stream->removed; }

void Engine::reset()
{
    cancelLearn();
    if (stream)
        stream->reset (current);
}

double Engine::tailSecondsFor (const Settings& s, double rate)
{
    // A modified frame can spread a last sample across one more window.
    // Matched notch poles decay with time constant Q / (pi * f). Budget
    // 24 time constants at the lowest possible fundamental of this bank.
    const double overlap = latencySamplesFor (s, rate) / (rate > 0 ? rate : 44100.0);
    if (s.hum.mode == HumMode::off || s.hum.depthDb <= 0)
        return overlap;
    const double hz = s.hum.mode == HumMode::adaptive ? 30.0 : std::max (40.0, s.hum.frequencyHz);
    return overlap + 24.0 * s.hum.q / (std::numbers::pi * hz);
}

int Engine::flushSamples() const
{
    if (! stream)
        return 0;
    auto active = current;
    active.quality = stream->latency == 0 ? Quality::live : stream->latency == 1024 ? Quality::monitor : Quality::studio;
    // A bank fading out can still emit samples even after Hum is set to Off.
    double tail = tailSecondsFor (active, stream->rate);
    for (auto* bank : { stream->active, stream->fading ? stream->incoming : nullptr })
    {
        if (! bank) continue;
        active.hum = bank->audible();
        tail = std::max (tail, tailSecondsFor (active, stream->rate));
    }
    return stream->latency + static_cast<int> (std::ceil (tail * stream->rate));
}

void Engine::flush (float* const* channels, int count, int samples)
{
    if (samples <= 0)
        return;
    if (stream)
    {
        stream->start.reset();
        stream->learner.finish();
    }
    for (int c = 0; c < count; ++c)
        std::fill_n (channels[c], samples, 0.0f);
    process (channels, count, samples);
}

int Engine::latencySamplesFor (const Settings& s, double)
{
    return s.quality == Quality::live ? 0 : s.quality == Quality::monitor ? 1024 : 4096;
}

int Engine::latencySamples() const { return stream ? stream->latency : 0; }
Id Engine::position() const { return stream ? stream->clock : 0; }

Hum Engine::soundingHum() const
{
    if (! stream) return {};
    const auto& bank = stream->fading ? *stream->incoming : *stream->active;
    auto h = bank.audible();
    if (h.mode == HumMode::adaptive)
        h.frequencyHz = bank.adaptive.bankReadout().trackedFundamentalHz;
    return h;
}

double Engine::humConfidence() const
{
    if (! stream) return -1.0;
    const auto& bank = stream->fading ? *stream->incoming : *stream->active;
    return bank.settings.mode == HumMode::adaptive ? bank.adaptive.bankReadout().confidence : -1.0;
}

bool Engine::beginLearn (Id at, Id generation)
{
    if (! stream || ! stream->exchange || current.globalBypass || reconfigurationPending()
        || humTransitioning()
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
    decoded = capture->saved;
    session = NoiseProfileCodec::encode (*decoded);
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
    decoded = NoiseProfileCodec::decode (bytes);
    invalidSession = ! decoded;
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
    decoded.reset();
    return true;
}

Engine::Bytes Engine::saveProfile() const
{
    std::lock_guard lock (sessionLock);
    return session;
}

std::optional<Engine::Bytes> Engine::changedProfile (std::uint64_t& lastGeneration) const
{
    std::lock_guard lock (sessionLock);
    if (lastGeneration == sessionGeneration)
        return {};
    lastGeneration = sessionGeneration;
    return session;
}

ProfileStatus Engine::profileStatus (std::optional<Profile>* saved, bool* activated) const
{
    std::lock_guard lock (sessionLock);
    if (saved)
        *saved = decoded;
    if (activated)
        *activated = stream && stream->exchange && stream->exchange->snapshot().generation == sessionGeneration && decoded.has_value();
    if (invalidSession)
        return ProfileStatus::invalid;
    const auto& p = decoded;
    if (! p) return ProfileStatus::empty;
    if (! stream || ! stream->latency) return ProfileStatus::live;
    if (stream->rate != p->sampleRate) return ProfileStatus::wrongRate;
    if (stream->channels != p->numChannels) return ProfileStatus::wrongLayout;
    if (stream->latency != p->windowSize) return ProfileStatus::wrongWindow;
    return p->humFingerprint == stream->humId.load() ? ProfileStatus::ready : ProfileStatus::staleHum;
}

void Engine::process (float* const* channels, int count, int samples, InputMonitor* meter)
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
        {
            s.startRun (current.hum);
            // Edits set both trims immediately. Between edits only a new Auto Gain
            // measurement can change a target. The stages still glide every sample.
            const double correction = s.correctionFor (current);
            if (correction != s.correction)
                s.setOutput (current, correction, false);
        }
        int n = std::min (samples - offset, plugkit::runSamples - phase);
        if (s.start && *s.start - s.clock < static_cast<Id> (n))
            n = static_cast<int> (*s.start - s.clock);
        float* piece[] { channels[0] + offset, count == 2 ? channels[1] + offset : nullptr };
        s.process ({ piece, count, n }, captureTap, meter, ! current.globalBypass && ! s.removed);
        offset += n;
    }
    autoGainNow.store (s.correction, std::memory_order_relaxed);
}

} // namespace noise1
