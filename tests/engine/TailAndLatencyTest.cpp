// The tail and the latency the Engine reports, held against what it plays: Global Bypass passes the input delayed by
// exactly the latency, and the output falls silent within the tail once the input stops, with Global Bypass on or off
// (a tail rings out under Global Bypass: plugkit's docs/adr/0005). Those two are written from tailSecondsFor and
// latencySamplesFor, so they still hold once the Engine has a tail or a latency of its own; the last pins Output Gain
// alone at none of either.

#include "noise1/Engine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace
{

constexpr int blockSize = 512;

// Plays input through engine in blocks of blockSize, both channels the same, and returns the left channel.
std::vector<float> play (noise1::Engine& engine, const std::vector<float>& input)
{
    std::vector<float> output (input.size());
    std::vector<float> left (blockSize), right (blockSize);
    for (std::size_t start = 0; start < input.size(); start += blockSize)
    {
        const auto length = std::min<std::size_t> (blockSize, input.size() - start);
        for (std::size_t i = 0; i < length; ++i)
            left[i] = right[i] = input[start + i];
        float* channels[] = { left.data(), right.data() };
        engine.process (channels, 2, static_cast<int> (length));
        for (std::size_t i = 0; i < length; ++i)
            output[start + i] = left[i];
    }
    return output;
}

// A deterministic noise-like signal in [-0.5, 0.5].
std::vector<float> signal (std::size_t length)
{
    std::vector<float> samples (length);
    unsigned state = 12345u;
    for (auto& sample : samples)
    {
        state = state * 1664525u + 1013904223u;
        sample = static_cast<float> (state >> 8) / static_cast<float> (1u << 24) - 0.5f;
    }
    return samples;
}

} // namespace

TEST_CASE ("Global Bypass passes the input delayed by exactly the Engine's latency")
{
    const double sampleRate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const noise1::Settings settings { .outputGainDb = -12.0, .globalBypass = true };
    noise1::Engine engine;
    engine.setSettings (settings);
    engine.prepare (sampleRate, blockSize, 2);

    const auto latency = static_cast<std::size_t> (noise1::Engine::latencySamplesFor (settings, sampleRate));
    const auto input = signal (static_cast<std::size_t> (sampleRate / 2.0) + latency);
    const auto output = play (engine, input);
    for (std::size_t i = latency; i < input.size(); ++i)
        REQUIRE (output[i] == input[i - latency]);
}

TEST_CASE ("The output falls silent within the Engine's tail once the input stops, with Global Bypass on or off")
{
    const double sampleRate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const bool bypassed = GENERATE (false, true);
    const noise1::Settings settings { .outputGainDb = 6.0, .globalBypass = bypassed };
    noise1::Engine engine;
    engine.setSettings (settings);
    engine.prepare (sampleRate, blockSize, 2);

    const auto stopsAt = static_cast<std::size_t> (sampleRate / 2.0);
    const auto silentFrom = stopsAt + static_cast<std::size_t> (noise1::Engine::latencySamplesFor (settings, sampleRate))
                            + static_cast<std::size_t> (std::ceil (noise1::Engine::tailSecondsFor (settings) * sampleRate));
    auto input = signal (stopsAt);
    input.resize (silentFrom + static_cast<std::size_t> (sampleRate));
    const auto output = play (engine, input);
    for (std::size_t i = silentFrom; i < output.size(); ++i)
        REQUIRE (output[i] == 0.0f);
}

TEST_CASE ("Output Gain alone has no tail and no latency")
{
    const double sampleRate = GENERATE (44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0);
    for (const bool bypassed : { false, true })
        for (const double gainDb : { -24.0, 0.0, 12.0 })
        {
            const noise1::Settings settings { .outputGainDb = gainDb, .globalBypass = bypassed };
            CHECK (noise1::Engine::tailSecondsFor (settings) == 0.0);
            CHECK (noise1::Engine::latencySamplesFor (settings, sampleRate) == 0);
        }
}
