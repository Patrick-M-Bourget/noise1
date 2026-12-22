#include "noise1/Engine.h"

#include <plugkit/AdaptiveDeHumStage.h>
#include <plugkit/DeHumStage.h>
#include <plugkit/Gate.h>
#include <plugkit/GatedDeHumStage.h>
#include <plugkit/SpectralDenoiseStage.h>
#include <plugkit/test/AllocationGuard.h>
#include <plugkit/test/Signals.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <limits>
#include <thread>
#include <type_traits>
#include <cmath>
#include <numbers>
#include <vector>

namespace
{
using namespace noise1;
using namespace plugkit::dynamics;
using Samples = std::vector<float>;

Samples tone (int count, double hz, double rate = 48000)
{
    Samples data (count);
    for (int i = 0; i < count; ++i)
        data[i] = static_cast<float> (0.2 * std::cos (2 * std::numbers::pi * hz * i / rate));
    return data;
}

void play (Engine& engine, Samples& data, int block = 127)
{
    const auto n = static_cast<int> (data.size());
    for (int i = 0; i < n; i += block)
    {
        float* channel = data.data() + i;
        engine.process (&channel, 1, std::min (block, n - i));
    }
}

template <class Stage>
void reference (Stage& stage, Samples& data)
{
    for (int i = 0; i < static_cast<int> (data.size()); i += plugkit::runSamples)
    {
        float* channel = data.data() + i;
        plugkit::AudioBlock piece { &channel, 1, std::min (plugkit::runSamples, static_cast<int> (data.size()) - i) };
        stage.startRun();
        if constexpr (std::is_same_v<Stage, GateStage>)
            stage.process (piece, nullptr);
        else
            stage.process (piece);
    }
}

TEST_CASE ("Noise engine runs only the selected zero-delay hum stage in Live")
{
    for (double hz : { 50.0, 60.0 })
    for (auto mode : { HumMode::off, HumMode::fixed, HumMode::gated, HumMode::adaptive })
    {
        CAPTURE (hz, static_cast<int> (mode));
        Settings s;
        s.hum.mode = mode;
        s.hum.frequencyHz = hz;
        s.denoise.enabled = true;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 16, 1);
        CHECK_FALSE (engine.beginLearn (0, 1));
        auto input = tone (48000, hz);
        auto expected = input;
        if (mode == HumMode::fixed)
        {
            DeHumStage stage;
            stage.prepare (48000, 1);
            stage.setSettings ({ true, hz, 8, 24, 12 }, true);
            reference (stage, expected);
        }
        if (mode == HumMode::gated)
        {
            GatedDeHumStage stage;
            stage.prepare (48000, 1);
            stage.setSettings ({ true, hz, 8, 24, 12, -60, 3 }, true);
            reference (stage, expected);
        }
        if (mode == HumMode::adaptive)
        {
            AdaptiveDeHumStage stage;
            stage.prepare (48000, 1);
            stage.setSettings ({ true, hz, 30, 120, 8, 24, 12, 3 }, true);
            reference (stage, expected);
        }
        if (mode != HumMode::off)
            REQUIRE (input != expected);
        play (engine, input);
        CHECK (input == expected);
        CHECK (engine.latencySamples() == 0);
    }
}

TEST_CASE ("Noise engine expansion matches the internal Gate with no automatic mode or lookahead")
{
    Settings s;
    s.expand.enabled = true;
    s.expand.thresholdDb = -30;
    s.expand.ratio = 4;
    auto data = tone (24000, 600);
    std::fill_n (data.begin(), 12000, 0.0005f);
    auto expected = data;
    GateStage gate;
    gate.prepare (48000, 1);
    GateSettings g;
    g.on = true;
    g.thresholdDb = -30;
    g.inverseRatio = 0.25;
    g.rangeDb = 12;
    g.attackMs = 2;
    g.releaseMs = 180;
    g.holdMs = 40;
    g.hysteresisDb = 3;
    gate.setSettings (g, DetectionSource::Internal, {}, true);
    reference (gate, expected);
    REQUIRE (data != expected);
    Engine engine;
    engine.setSettings (s);
    engine.prepare (48000, 16, 1);
    play (engine, data, 17);
    CHECK (data == expected);
}

Engine::Bytes learn (int w, int rate = 48000, int channels = 1)
{
    NoiseProfileLearner learner;
    learner.prepare (rate, channels, w);
    learner.begin (1);
    auto data = tone (3 * rate, rate / 8.0, rate);
    const float* pair[] { data.data(), data.data() };
    learner.consume ({ pair, channels, 3 * rate });
    REQUIRE (learner.pending());
    return NoiseProfileCodec::encode (*learner.pending());
}

TEST_CASE ("Noise engine learns exactly the post-hum signal despite active denoising, expansion, Mix and trim")
{
    Settings s;
    s.quality = Quality::monitor;
    s.hum.mode = HumMode::fixed;
    s.denoise.enabled = true;
    s.denoise.amount = 1;
    s.expand.enabled = true;
    s.expand.thresholdDb = -10;
    s.mix = 0.3;
    s.outputGainDb = -10;
    Engine engine;
    engine.setSettings (s);
    engine.prepare (48000, 17, 1);
    REQUIRE (engine.restoreProfile (1, learn (1024)));
    REQUIRE (engine.beginLearn (37, 2));
    auto data = tone (144200, 6000);
    auto hum = tone (144200, 60);
    for (std::size_t i = 0; i < data.size(); ++i)
        data[i] += hum[i];
    auto expected = data;
    DeHumStage stage;
    stage.prepare (48000, 1);
    stage.setSettings ({ true, 60, 8, 24, 12 }, true);
    reference (stage, expected);
    NoiseProfileLearner learner;
    learner.prepare (48000, 1, 1024);
    learner.begin (2);
    const float* channel = expected.data() + 37;
    learner.consume ({ &channel, 1, 144000 });
    REQUIRE (learner.pending());
    plugkit::test::AllocationGuard guard;
    play (engine, data, 8193);
    const auto status = engine.learnReadout();
    const bool stale = engine.acceptLearn (1);
    const bool accepted = engine.acceptLearn (2);
    const auto allocations = guard.allocations();
    CHECK (allocations == 0);
    CHECK (status.receivedSamples == 144000);
    CHECK (status.completedFrames == 280);
    CHECK_FALSE (stale);
    REQUIRE (accepted);
    REQUIRE (engine.submitLearned());
    auto silence = Samples (2048);
    play (engine, silence);
    auto p = NoiseProfileCodec::decode (engine.saveProfile());
    REQUIRE (p);
    CHECK (engine.profileStatus() == ProfileStatus::ready);
    CHECK (p->humFingerprint != 0);
    CHECK (p->profileDb == learner.pending()->profileDb);
    CHECK (data != expected);
    const auto saved = engine.saveProfile();
    const int initialTail = engine.flushSamples();
    s.hum.q = 2;
    engine.setSettings (s);
    CHECK (engine.profileStatus() == ProfileStatus::staleHum);
    CHECK (engine.flushSamples() == initialTail);
    silence.resize (9600);
    play (engine, silence);
    CHECK (engine.flushSamples() < initialTail);
    CHECK (engine.saveProfile() == saved);
    s.hum.q = 12;
    engine.setSettings (s);
    play (engine, silence);
    CHECK (engine.profileStatus() == ProfileStatus::ready);
    CHECK (engine.saveProfile() == saved);
}

TEST_CASE ("Noise engine restores P5 exactly, keeps incompatible data inactive and clears corrupt sessions")
{
    for (auto quality : { Quality::monitor, Quality::studio })
    {
        const int w = quality == Quality::monitor ? 1024 : 4096;
        Settings s;
        s.quality = quality;
        s.denoise = { true, Algorithm::subtraction, 0.75, 2, 15 };
        auto saved = learn (w);
        Engine engine;
        engine.setSettings (s);
        REQUIRE (engine.restoreProfile (1, saved));
        engine.prepare (48000, 256, 1);
        REQUIRE (engine.profileStatus() == ProfileStatus::ready);
        auto data = tone (w * 8, 6000);
        auto expected = data;
        NoiseProfileExchange exchange (48000, 1, w);
        SpectralDenoiseStage p5;
        p5.prepareUpdates (exchange);
        p5.setControls ({ 0.75f, 2, 15, SpectralDenoiseMode::subtraction });
        REQUIRE (exchange.restore (1, saved));
        float* channel = expected.data();
        p5.process ({ &channel, 1, w * 8 });
        REQUIRE (std::abs (expected[6 * w]) < 0.15f);
        play (engine, data, 63);
        CHECK (data == expected);
        CHECK (engine.saveProfile() == saved);
        engine.prepare (96000, 64, 1);
        CHECK (engine.profileStatus() == ProfileStatus::wrongRate);
        auto input = tone (w * 4, 6000, 96000);
        auto dry = input;
        play (engine, input);
        CHECK (std::equal (input.begin() + w, input.end(), dry.begin()));
        engine.prepare (48000, 64, 2);
        CHECK (engine.profileStatus() == ProfileStatus::wrongLayout);
        auto other = s;
        other.quality = w == 1024 ? Quality::studio : Quality::monitor;
        engine.setSettings (other);
        CHECK (engine.reconfigurationPending());
        CHECK (engine.latencySamples() == w);
        engine.prepare (48000, 64, 1);
        CHECK (engine.profileStatus() == ProfileStatus::wrongWindow);
        other.quality = Quality::live;
        engine.setSettings (other);
        engine.prepare (48000, 64, 1);
        CHECK (engine.profileStatus() == ProfileStatus::live);
        CHECK (engine.saveProfile() == saved);
        engine.setSettings (s);
        engine.prepare (48000, 64, 1);
        data = tone (w * 8, 6000);
        play (engine, data, 1);
        CHECK (data == expected);
        saved.back() ^= 1;
        CHECK_FALSE (engine.restoreProfile (2, saved));
        CHECK (engine.profileStatus() == ProfileStatus::invalid);
        CHECK (engine.saveProfile().empty());
        input = dry;
        play (engine, input);
        CHECK (std::equal (input.begin() + 3 * w, input.end(), dry.begin() + 2 * w));
        CHECK (engine.clearProfile (3));
        CHECK (engine.profileStatus() == ProfileStatus::empty);
    }
}

TEST_CASE ("Noise engine cancels Learn on configuration change and retunes the detector without preparation")
{
    Engine engine;
    Settings s;
    s.quality = Quality::monitor;
    s.hum.mode = HumMode::adaptive;
    engine.setSettings (s);
    engine.prepare (48000, 64, 1);
    auto data = tone (48000, 50);
    REQUIRE (engine.beginLearn (0, 1));
    play (engine, data);
    CHECK (engine.humConfidence() > 0.5);
    CHECK (engine.learnReadout().receivedSamples == 48000);
    s.outputGainDb = -3;
    s.denoise.amount = 0.25;
    s.expand.enabled = true;
    engine.setSettings (s);
    CHECK (engine.humConfidence() > 0.5);
    CHECK (engine.learnReadout().receivedSamples == 48000);
    s.hum.frequencyHz = 50;
    plugkit::test::AllocationGuard guard;
    engine.setSettings (s);
    const auto count = guard.allocations();
    CHECK (count == 0);
    CHECK_FALSE (engine.reconfigurationPending());
    CHECK (engine.humTransitioning());
    CHECK (engine.humConfidence() > 0.5);
    CHECK (engine.learnReadout().state == NoiseProfileLearner::State::empty);
    CHECK_FALSE (engine.beginLearn (48000, 2));
    data = tone (48000, 50);
    play (engine, data);
    CHECK_FALSE (engine.humTransitioning());
    CHECK (engine.position() == 96000);
    CHECK (engine.humConfidence() > 0.5);
    REQUIRE (engine.beginLearn (engine.position(), 3));
    s.globalBypass = true;
    engine.setSettings (s);
    play (engine, data);
    CHECK (engine.learnReadout().state == NoiseProfileLearner::State::empty);
    CHECK_FALSE (engine.beginLearn (engine.position(), 4));
}

TEST_CASE ("Noise engine preserves the run grid with active stages and sample-timed settings")
{
    for (int rate : { 44100, 48000, 88200, 96000, 176400, 192000 })
    for (int channels : { 1, 2 })
    {
        auto saved = learn (1024, rate, channels);
        auto render = [&] (int block) {
            Engine engine;
            Settings s;
            s.quality = Quality::monitor;
            s.hum.mode = HumMode::adaptive;
            s.denoise.enabled = true;
            s.expand.enabled = true;
            s.expand.thresholdDb = -12;
            engine.setSettings (s);
            engine.prepare (rate, 127, channels);
            REQUIRE (engine.restoreProfile (1, saved));
            REQUIRE (engine.beginLearn (31, 2));
            auto data = plugkit::test::noise (channels, 18001, 20261217);
            plugkit::test::Noise random (20261218);
            int offset = 0;
            plugkit::test::AllocationGuard guard;
            for (int end : { 9011, 9753, 18001 })
            {
                while (offset < end)
                {
                    float* pair[] { data[0].data() + offset, channels == 2 ? data[1].data() + offset : nullptr };
                    const int size = block ? block : 1 + static_cast<int> ((random() + 1.0f) * 4096);
                    const int n = std::min (size, end - offset);
                    engine.process (pair, channels, 0);
                    engine.process (pair, channels, n);
                    offset += n;
                }
                s.denoise.amount = 0.8;
                s.expand.thresholdDb = -20;
                s.mix = 0.65;
                s.hum.frequencyHz = end == 9011 ? 50 : 55;
                if (end == 9753)
                {
                    s.hum.harmonics = 32;
                    s.hum.mode = HumMode::gated;
                }
                engine.setSettings (s);
            }
            const auto allocations = guard.allocations();
            CHECK (allocations == 0);
            CHECK (engine.position() == 18001);
            return data;
        };
        const auto expected = render (16);
        for (int block : { 1, 15, 17, 63, 64, 127, 256, 511, 1024, 8193, 0 })
        {
            auto output = render (block);
            float peak = 0;
            bool finite = true;
            for (int c = 0; c < channels; ++c)
                for (std::size_t i = 0; i < output[c].size(); ++i)
                {
                    finite &= std::isfinite (output[c][i]);
                    peak = std::max (peak, std::abs (expected[c][i] - output[c][i]));
                }
            CAPTURE (rate, channels, block, peak);
            CHECK (finite);
            CHECK (peak <= 2e-5f);
        }
    }
}

TEST_CASE ("Noise engine persists an accepted capture before the next render and rejects late session data")
{
    Engine engine;
    Settings s;
    s.quality = Quality::monitor;
    engine.setSettings (s);
    engine.prepare (48000, 127, 1);
    auto data = tone (144000, 6000);
    REQUIRE (engine.beginLearn (0, 7));
    play (engine, data);
    REQUIRE (engine.acceptLearn (7));
    REQUIRE (engine.submitLearned());
    const auto encoded = learn (1024);
    CHECK (engine.saveProfile() == encoded);
    CHECK_FALSE (engine.restoreProfile (6, learn (4096)));
    engine.prepare (48000, 127, 1);
    CHECK (engine.profileStatus() == ProfileStatus::ready);
    REQUIRE (engine.beginLearn (0, 8));
    data = tone (144000, 6000);
    data[121] = std::numeric_limits<float>::infinity();
    play (engine, data);
    CHECK (engine.learnReadout().error == NoiseProfileLearner::Error::nonFinite);
    CHECK (std::all_of (data.begin(), data.end(), [] (float x) { return std::isfinite (x); }));
    CHECK (engine.saveProfile() == encoded);
    s.hum.mode = HumMode::gated;
    engine.setSettings (s);
    CHECK (engine.profileStatus() == ProfileStatus::staleHum);
    REQUIRE (engine.clearProfile (9));
    CHECK_FALSE (engine.submitLearned());
    CHECK (engine.saveProfile().empty());
}

TEST_CASE ("Noise engine exact dry alignment includes the first and final impulse at all prepared qualities")
{
    for (int rate : { 44100, 48000, 88200, 96000, 176400, 192000 })
    for (int count : { 1, 2 })
    for (auto quality : { Quality::live, Quality::monitor, Quality::studio })
    {
        Settings s;
        s.quality = quality;
        s.denoise.enabled = true;
        s.denoise.amount = 0;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (rate, 64, count);
        const int w = quality == Quality::live ? 0 : quality == Quality::monitor ? 1024 : 4096;
        CHECK (engine.latencySamples() == w);
        if (w)
            REQUIRE (engine.restoreProfile (1, learn (w, rate, count)));
        const int n = 8211;
        Samples input (n + w);
        input.front() = 0.25f;
        input[n - 1] = -0.5f;
        if (w)
            for (int i : { w / 2 - 1, w / 2, w - 1 })
                input[i] = 0.125f;
        auto left = input, right = input;
        float* pair[] { left.data(), right.data() };
        engine.process (pair, count, n + w);
        CHECK (std::all_of (left.begin(), left.begin() + w, [] (float x) { return x == 0; }));
        CHECK (std::equal (left.begin() + w, left.end(), input.begin()));
        if (count == 2)
            CHECK (left == right);
    }
}

TEST_CASE ("Noise engine keeps the aligned dry path during Mix and Global Bypass")
{
    const auto profile = learn (1024);
    auto render = [&] (double mix, bool bypass) {
        Settings s;
        s.quality = Quality::monitor;
        s.hum.mode = HumMode::fixed;
        s.denoise.enabled = true;
        s.expand.enabled = true;
        s.mix = mix;
        s.globalBypass = bypass;
        s.outputGainDb = bypass ? 12.0 : 0;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 17, 1);
        REQUIRE (engine.restoreProfile (1, profile));
        auto input = tone (9999, 6000);
        play (engine, input, 17);
        return input;
    };
    auto dry = render (0, false);
    auto wet = render (1, false);
    auto half = render (0.5, false);
    auto input = tone (9999, 6000);
    REQUIRE (dry != wet);
    CHECK (std::equal (dry.begin() + 1024, dry.end(), input.begin()));
    CHECK (render (1, true) == dry);
    float peak = 0;
    for (std::size_t i = 0; i < dry.size(); ++i)
        peak = std::max (peak, std::abs (0.5f * (dry[i] + wet[i]) - half[i]));
    CHECK (peak <= 1e-6f);
}

TEST_CASE ("Noise engine concurrent restore and save preserve complete session bytes while rendering")
{
    Settings s;
    s.quality = Quality::monitor;
    s.denoise.enabled = true;
    Engine engine;
    engine.setSettings (s);
    engine.prepare (48000, 127, 1);
    const auto a = learn (1024), b = learn (4096);
    REQUIRE (engine.restoreProfile (1, a));
    std::atomic<bool> bad { false }, start { false };
    std::thread writer ([&] {
        while (! start.load())
            std::this_thread::yield();
        for (int i = 2; i <= 101; ++i)
            if (! engine.restoreProfile (i, (i % 2) ? a : b))
                bad = true;
    });
    std::thread reader ([&] {
        start = true;
        for (int i = 0; i < 1000; ++i)
        {
            const auto bytes = engine.saveProfile();
            if (bytes != a && bytes != b)
                bad = true;
        }
    });
    auto data = tone (96000, 6000);
    play (engine, data);
    writer.join();
    reader.join();
    CHECK_FALSE (bad.load());
    CHECK (engine.saveProfile() == a);
    CHECK (std::all_of (data.begin(), data.end(), [] (float x) { return std::isfinite (x); }));
}
}

TEST_CASE ("Noise engine leaves expansion alone when spectral correction is absent")
{
    auto input = tone (48000, 6000);
    for (size_t i = 0; i < input.size(); ++i)
        if (i < 6000 || i >= 9000)
            input[i] *= .002f;

    for (auto quality : { Quality::monitor, Quality::studio })
    {
        const int window = quality == Quality::monitor ? 1024 : 4096;
        const auto profile = learn (window);
        auto render = [&] (bool enabled, double amount, bool load) {
            Settings s;
            s.quality = quality;
            s.expand.enabled = true;
            s.expand.thresholdDb = -30;
            s.denoise.enabled = enabled;
            s.denoise.amount = amount;
            Engine engine;
            engine.setSettings (s);
            if (load) REQUIRE (engine.restoreProfile (1, profile));
            engine.prepare (48000, 128, 1);
            auto audio = input;
            play (engine, audio, 17);
            return audio;
        };
        const auto reference = render (false, 1, false);
        CHECK (bool (reference == render (true, 1, false)));
        CHECK (bool (reference == render (true, 0, true)));
        CHECK (bool (reference != render (true, 1, true)));
    }
}

TEST_CASE ("Live Hum retunes every mode without allocating and coalesces rapid structural edits")
{
    for (auto mode : { HumMode::fixed, HumMode::gated, HumMode::adaptive })
    {
        Settings s;
        s.hum.mode = mode;
        s.hum.frequencyHz = 60;
        s.hum.harmonics = 1;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 64, 1);
        auto data = tone (96000, 50);
        plugkit::test::AllocationGuard guard;
        for (int i = 0; i < 20; ++i)
        {
            s.hum.frequencyHz = 69 - i;
            s.hum.harmonics = 32 - i;
            s.hum.depthDb = 40;
            s.hum.q = 8;
            s.hum.gateFloorDb = -20;
            s.hum.hysteresisDb = 6;
            engine.setSettings (s);
            auto* p = data.data() + i * 127;
            engine.process (&p, 1, 127);
        }
        auto* p = data.data() + 2540;
        engine.process (&p, 1, 96000 - 2540);
        const auto allocations = guard.allocations();
        CAPTURE (static_cast<int> (mode));
        CHECK (allocations == 0);
        CHECK_FALSE (engine.humTransitioning());
        auto h = engine.soundingHum();
        CHECK (std::abs (h.frequencyHz - 50) < 1.0);
        h.frequencyHz = s.hum.frequencyHz;
        CHECK (h == s.hum);
        CHECK (std::all_of (data.begin(), data.end(), [] (float v) { return std::isfinite (v); }));
        CHECK (engine.latencySamples() == 0);
        if (mode == HumMode::fixed)
            CHECK (std::all_of (data.end() - 4800, data.end(), [] (float v) { return std::abs (v) < 0.005f; }));
    }
}

TEST_CASE ("Live Hum level edits keep adaptive tracking locked, even during a continuous sweep")
{
    Settings s;
    s.hum.mode = HumMode::adaptive;
    Engine engine;
    engine.setSettings (s);
    engine.prepare (48000, 64, 1);
    auto data = tone (96000, 50);
    auto* first = data.data();
    engine.process (&first, 1, 48000);
    REQUIRE (engine.humConfidence() > 0.5);
    double lowest = 1;
    plugkit::test::AllocationGuard guard;
    for (int i = 0; i < 750; ++i)
    {
        s.hum.depthDb = 24 + 0.02 * i;
        s.hum.q = 12 + 0.01 * i;
        s.hum.hysteresisDb = 3 + 0.005 * i;
        engine.setSettings (s);
        auto* p = data.data() + 48000 + i * 64;
        engine.process (&p, 1, 64);
        lowest = std::min (lowest, engine.humConfidence());
    }
    const auto allocations = guard.allocations();
    CHECK (allocations == 0);
    CHECK (lowest > 0.5);
    // A retained confidence value alone isn't enough. The tracked 50 Hz
    // tone (0.2 peak) must remain suppressed as the notch changes.
    float peak = 0;
    for (int i = 48000; i < 96000; ++i) peak = std::max (peak, std::abs (data[i]));
    CHECK (peak < 0.08f);
    CHECK (std::abs (engine.soundingHum().frequencyHz - 50) < 1.0);
}
