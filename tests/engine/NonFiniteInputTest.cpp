// What the Engine does with a NaN or infinite input sample, which a host can send: it plays as silence, and the
// samples after it play as they would have, so one bad sample is never heard as more than a moment of silence.

#include "noise1/Engine.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <vector>

TEST_CASE ("A NaN or infinite input sample plays as silence, and the samples after it play as before")
{
    constexpr int blockSize = 64;
    noise1::Engine engine;
    engine.setSettings ({ .outputGainDb = 0.0 });
    engine.prepare (48000.0, blockSize, 2);

    std::vector<float> left (blockSize, 0.5f), right (blockSize, -0.5f);
    left[3] = std::numeric_limits<float>::quiet_NaN();
    right[5] = std::numeric_limits<float>::infinity();
    right[6] = -std::numeric_limits<float>::infinity();
    float* channels[] = { left.data(), right.data() };
    engine.process (channels, 2, blockSize);

    CHECK (left[3] == 0.0f);
    CHECK (right[5] == 0.0f);
    CHECK (right[6] == 0.0f);
    // At 0 dB the gain is unity, so every other sample comes out as it went in.
    for (int i = 0; i < blockSize; ++i)
    {
        INFO ("sample " << i);
        CHECK (std::isfinite (left[static_cast<std::size_t> (i)]));
        CHECK (std::isfinite (right[static_cast<std::size_t> (i)]));
        if (i != 3)
            CHECK (left[static_cast<std::size_t> (i)] == 0.5f);
        if (i != 5 && i != 6)
            CHECK (right[static_cast<std::size_t> (i)] == -0.5f);
    }
}
