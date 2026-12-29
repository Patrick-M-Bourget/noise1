#include "noise1/Engine.h"

#include <plugkit/test/AllocationGuard.h>
#include <plugkit/test/Signals.h>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
using namespace noise1;

Engine::Bytes profile (int w, int channels = 1)
{
    plugkit::dynamics::NoiseProfileLearner learner;
    learner.prepare (48000, channels, w);
    learner.begin (1);
    auto input = plugkit::test::noise (channels, 144000, 20261217);
    const float* pair[] { input.front().data(), input.back().data() };
    learner.consume ({ pair, channels, 144000 });
    REQUIRE (learner.pending());
    return plugkit::dynamics::NoiseProfileCodec::encode (*learner.pending());
}

void render (Engine& engine, std::vector<float>& audio, int block = 127)
{
    const int length = static_cast<int> (audio.size());
    for (int i = 0; i < length; i += block)
    {
        auto* ch = audio.data() + i;
        engine.process (&ch, 1, std::min (block, length - i));
    }
}

TEST_CASE ("Routing restores dry from wet plus removed at every quality and Mix")
{
    for (auto q : { Quality::live, Quality::monitor, Quality::studio })
    {
        Settings s;
        s.quality = q;
        s.hum.mode = HumMode::fixed;
        s.denoise.enabled = true;
        s.expand.enabled = true;
        s.expand.thresholdDb = -12;
        const int w = Engine::latencySamplesFor (s, 48000);
        const auto bytes = w ? profile (w) : Engine::Bytes {};
        auto input = plugkit::test::noise (1, 22017, 20261218).front();
        input.resize (input.size() + w);
        auto run = [&] (double mix, bool removed, double trim = 0.0) {
            Engine engine;
            s.mix = mix;
            s.outputGainDb = trim;
            engine.setSettings (s);
            engine.prepare (48000, 64, 1);
            if (w)
                REQUIRE (engine.restoreProfile (1, bytes));
            engine.setListenRemoved (removed);
            auto audio = input;
            render (engine, audio);
            return audio;
        };
        auto wet = run (1, false);
        auto removed = run (1, true);
        auto trimmed = run (0, true, -6);
        REQUIRE (std::any_of (removed.begin(), removed.end(), [] (float x) { return std::abs (x) > 0.001f; }));
        for (double m : { 0.0, 0.5, 1.0 })
        {
            auto normal = run (m, false);
            CHECK (run (m, true) == removed);
            double error = 0;
            for (int i = 0; i < static_cast<int> (input.size()); ++i)
            {
                const double d = i < w ? 0 : input[i - w];
                error = std::max ({ error, std::abs (d - wet[i] - removed[i]),
                                    std::abs ((1 - m) * d + m * wet[i] - normal[i]),
                                    std::abs (std::pow (10.0, -0.3) * removed[i] - trimmed[i]) });
            }
            CAPTURE (w, m, error);
            CHECK (error <= 1.0e-6);
        }
    }
}

TEST_CASE ("Routing seeks remove old audio and preserve accepted profiles without callback allocation")
{
    for (auto q : { Quality::live, Quality::monitor, Quality::studio })
    {
        Settings s;
        s.quality = q;
        s.hum.mode = HumMode::adaptive;
        s.denoise.enabled = true;
        s.expand.enabled = true;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 64, 1);
        const int w = engine.latencySamples();
        auto bytes = w ? profile (w) : Engine::Bytes {};
        if (w)
            REQUIRE (engine.restoreProfile (1, bytes));
        auto before = plugkit::test::noise (1, 23593, 20261219).front();
        auto after = std::vector<float> (w + 1024);
        for (int n = 0; n < 3; ++n)
        {
            if (w)
                REQUIRE (engine.beginLearn (0, n + 2));
            render (engine, before);
            plugkit::test::AllocationGuard guard;
            engine.reset();
            const auto pos = engine.position();
            render (engine, after, 17);
            const auto count = guard.allocations();
            CHECK (count == 0);
            CHECK (pos == 0);
            CHECK (engine.learnReadout().receivedSamples == 0);
            CHECK (engine.saveProfile() == bytes);
            CHECK (std::all_of (after.begin(), after.end(), [] (float x) { return x == 0; }));
            engine.reset();
        }
    }
}

TEST_CASE ("Routing flush covers the final active window and conservative notch decay")
{
    for (int rate : { 44100, 192000 })
    for (auto mode : { HumMode::fixed, HumMode::gated, HumMode::adaptive })
    {
        Settings s;
        s.hum.mode = mode;
        s.hum.q = 60;
        s.hum.frequencyHz = 40;
        s.hum.depthDb = 48;
        s.hum.harmonics = 1;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (rate, 256, 1);
        std::vector<float> data (rate / 2);
        for (int i = 0; i < rate / 2; ++i)
            data[i] = static_cast<float> (0.7 * std::cos (2 * std::numbers::pi * 40 * i / rate));
        render (engine, data);
        const int tail = engine.flushSamples();
        REQUIRE (tail > 0);
        std::vector<float> output (tail + 4096, 1.0f);
        auto* channel = output.data();
        plugkit::test::AllocationGuard guard;
        engine.flush (&channel, 1, tail);
        channel += tail;
        engine.flush (&channel, 1, 4096);
        const auto allocations = guard.allocations();
        CHECK (allocations == 0);
        double peak = 0;
        for (int i = tail; i < tail + 4096; ++i)
            peak = std::max (peak, std::abs (static_cast<double> (output[i])));
        CAPTURE (rate, static_cast<int> (mode), peak, tail);
        CHECK (peak < 1.0e-6);
        if (mode == HumMode::fixed)
            CHECK (std::abs (output.front()) > 0.01f);
    }

    for (auto q : { Quality::monitor, Quality::studio })
    {
        Settings s;
        s.quality = q;
        s.denoise.enabled = true;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 127, 1);
        const int w = engine.latencySamples();
        REQUIRE (engine.restoreProfile (1, profile (w)));
        const int n = 3 * w + 713;
        std::vector<float> input (n);
        input.front() = 0.5f;
        input.back() = -0.75f;
        render (engine, input);
        CHECK (std::all_of (input.begin(), input.begin() + w, [] (float x) { return x == 0; }));
        CHECK (std::abs (input[w]) > 0.1f);
        REQUIRE (engine.flushSamples() >= 2 * w);
        std::vector<float> tail (engine.flushSamples() + w);
        auto* samples = tail.data();
        engine.flush (&samples, 1, static_cast<int> (tail.size()));
        CHECK (std::abs (tail[w - 1]) > 0.1f);
        CHECK (std::all_of (tail.end() - w, tail.end(), [] (float x) { return x == 0; }));
    }
}

TEST_CASE ("Routing maintains alignment across Learn, adoption, Clear, switches and bypass")
{
    for (auto quality : { Quality::monitor, Quality::studio })
    {
        Settings s;
        s.quality = quality;
        s.mix = 0;
        s.denoise.enabled = true;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 64, 1);
        const int w = engine.latencySamples();
        auto data = plugkit::test::noise (1, 204800, 20261217).front();
        const auto input = data;
        REQUIRE (engine.beginLearn (13, 1));
        for (int i = 0; i < 200; ++i)
        {
            if (i == 142)
            {
                REQUIRE (engine.acceptLearn (1));
                REQUIRE (engine.submitLearned());
            }
            if (i == 155)
            {
                s.expand.enabled = true;
                s.denoise.enabled = false;
                s.hum.mode = HumMode::adaptive;
                engine.setSettings (s);
            }
            if (i == 170)
                REQUIRE (engine.clearProfile (2));
            if (i == 180)
            {
                s.globalBypass = true;
                engine.setSettings (s);
            }
            auto* samples = data.data() + i * 1024;
            engine.process (&samples, 1, 1024);
            REQUIRE (engine.latencySamples() == w);
        }
        CHECK (std::equal (data.begin() + w, data.end(), input.begin()));
        engine.setListenRemoved (true);
        CHECK_FALSE (engine.listeningRemoved());
        s.outputGainDb = 12;
        s.mix = 1;
        engine.setSettings (s);
        auto more = input;
        render (engine, more);
        CHECK (std::equal (more.begin() + w, more.end(), input.begin()));
    }
}

TEST_CASE ("Routing excludes flush padding from Learn and retains completed candidates")
{
    using Learner = plugkit::dynamics::NoiseProfileLearner;
    for (int n : { 143999, 144000 })
    {
        Settings s;
        s.quality = Quality::monitor;
        Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 127, 1);
        REQUIRE (engine.beginLearn (0, 1));
        auto audio = plugkit::test::noise (1, n, 20261217).front();
        render (engine, audio);
        auto* channel = audio.data();
        engine.flush (&channel, 1, engine.flushSamples());
        if (n == 144000)
            CHECK (engine.acceptLearn (1));
        else
            CHECK (engine.learnReadout().error == Learner::Error::incomplete);
    }
}
}

TEST_CASE ("Input and output act on the aligned dry blend while bypass remains untouched")
{
    for (auto q : { noise1::Quality::live, noise1::Quality::monitor, noise1::Quality::studio })
        for (bool bypass : { false, true })
        {
            noise1::Settings s;
            s.quality = q;
            s.globalBypass = bypass;
            s.mix = 0;
            s.inputGainDb = -6;
            s.phaseInvert = true;
            noise1::Engine e;
            e.setSettings (s);
            e.prepare (48000, 127, 1);
            std::vector<float> audio (static_cast<std::size_t> (e.latencySamples()) + 1);
            audio[0] = 1;
            render (e, audio);
            CHECK (std::abs (audio.back() - (bypass ? 1. : -std::pow (10., -0.3))) < 1.e-6);
        }
}

TEST_CASE ("Switching bypass on at full wet recalls the untrimmed pre-switch input")
{
    for (auto quality : { noise1::Quality::monitor, noise1::Quality::studio })
    {
        noise1::Settings s;
        s.quality = quality;
        s.inputGainDb = -6;
        noise1::Engine engine;
        engine.setSettings (s);
        engine.prepare (48000, 127, 1);
        const int latency = engine.latencySamples();
        // An odd split puts the bypass request inside a run. Its entire
        // first latency window must come from before the request.
        std::vector<float> before (static_cast<std::size_t> (2 * latency + 7), 1.0f);
        render (engine, before);
        s.globalBypass = true;
        engine.setSettings (s);
        std::vector<float> after (static_cast<std::size_t> (latency));
        render (engine, after);
        CHECK (after.front() > before.back());
        CHECK (after.back() > after.front());
        CHECK (std::is_sorted (after.begin(), after.end()));
    }
}

TEST_CASE ("Auto Gain follows changing measurements without edits and returns after Listen Removed")
{
    noise1::Engine engine;
    noise1::Settings s;
    s.quality = noise1::Quality::monitor;
    s.hum.mode = noise1::HumMode::fixed;
    s.autoGain = true;
    engine.setSettings (s);
    engine.prepare (48000, 127, 1);

    // A stationary 60 Hz tone at the first notch builds a correction over several
    // measurement steps. No parameter edits should be needed to apply it.
    std::vector<float> tone (24000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float> (std::sin (2.0 * std::numbers::pi * 60.0 * static_cast<double> (i) / 48000.0));
    render (engine, tone);
    const auto correction = engine.autoGainDb();
    CHECK (correction > 0.0);

    std::vector<float> silence (19);
    engine.setListenRemoved (true);
    render (engine, silence);
    CHECK (engine.autoGainDb() == 0.0);
    engine.setListenRemoved (false);
    render (engine, silence);
    CHECK (engine.autoGainDb() > 0.0);
}
