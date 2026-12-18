#include "noise1/Engine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{

// Plays blocks of a constant 1.0 through engine and returns the last sample of the last block.
float playOnes (noise1::Engine& engine, int blocks, int blockSize = 512)
{
    std::vector<float> left, right;
    for (int block = 0; block < blocks; ++block)
    {
        left.assign (static_cast<size_t> (blockSize), 1.0f);
        right.assign (static_cast<size_t> (blockSize), 1.0f);
        float* channels[] = { left.data(), right.data() };
        engine.process (channels, 2, blockSize);
    }
    return left.back();
}

} // namespace

TEST_CASE ("Output Gain starts at its level and settles at each new level")
{
    noise1::Engine engine;
    engine.setSettings ({ .outputGainDb = -6.0 });
    engine.prepare (48000.0, 512, 2);
    CHECK_THAT (playOnes (engine, 1), WithinRel (std::pow (10.0f, -6.0f / 20.0f), 1.0e-5f));

    engine.setSettings ({ .outputGainDb = 12.0 });
    // plugkit's glide time constant is 7 ms: 100 blocks of 512 at 48 kHz is over a second.
    CHECK_THAT (playOnes (engine, 100), WithinRel (std::pow (10.0f, 12.0f / 20.0f), 1.0e-5f));
}

TEST_CASE ("Output Gain glides to a new level, with no jump")
{
    noise1::Engine engine;
    engine.prepare (48000.0, 512, 1);
    engine.setSettings ({ .outputGainDb = 24.0 });
    std::vector<float> samples (512, 1.0f);
    float* channels[] = { samples.data() };
    engine.process (channels, 1, 512);
    CHECK (samples.front() < 1.1f);
    for (size_t i = 1; i < samples.size(); ++i)
        CHECK (samples[i] >= samples[i - 1]);
}

TEST_CASE ("Global Bypass plays the input at unity, whatever Output Gain is")
{
    noise1::Engine engine;
    engine.setSettings ({ .outputGainDb = -24.0, .globalBypass = true });
    engine.prepare (48000.0, 512, 2);
    CHECK_THAT (playOnes (engine, 1), WithinAbs (1.0f, 1.0e-6f));
}
