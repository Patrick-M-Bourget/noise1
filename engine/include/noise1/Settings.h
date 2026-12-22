#pragma once

#include "plugkit/InputStage.h"

// What the Engine plays with: the settings the Plugin Shell reads from its host parameters once per block and hands to
// the audio thread. Plain C++, as the whole Engine is.

namespace noise1
{

// A parameter's range, in its own unit: the one place it is written, which the Plugin Shell's parameters and the
// Engine's tests read.
struct ParameterRange
{
    double low, high;
};

namespace parameterRanges
{
// Output Gain, in dB.
inline constexpr ParameterRange outputGain { -24.0, 24.0 };
} // namespace parameterRanges

enum class Quality { live, monitor, studio };
enum class HumMode { off, fixed, gated, adaptive };
enum class Algorithm { wiener, subtraction };

#if defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wfloat-equal" // exactly equal: settings that changed nothing are skipped
#endif
struct Hum
{
    HumMode mode = HumMode::off;
    double frequencyHz = 60;
    int harmonics = 8;
    double depthDb = 24, q = 12, gateFloorDb = -60, hysteresisDb = 3;
    bool operator== (const Hum&) const = default;
};

struct Denoise
{
    bool enabled = false;
    Algorithm algorithm = Algorithm::wiener;
    double amount = 0.5, sensitivityDb = 0, floorDb = 12;
    bool operator== (const Denoise&) const = default;
};

struct Expand
{
    bool enabled = false;
    double thresholdDb = -55, rangeDb = 12, ratio = 2;
    double attackMs = 2, holdMs = 40, releaseMs = 180, hysteresisDb = 3;
    bool operator== (const Expand&) const = default;
};

struct Settings
{
    // The level the output is moved by, in dB (parameterRanges::outputGain).
    double outputGainDb = 0.0;
    // Global Bypass fades to aligned input. Mix and Amount are fractions.
    bool globalBypass = false;
    double inputGainDb = 0, inputPan = 0;
    double outputPan = 0;
    plugkit::PanMode panMode {};
    bool phaseInvert = false, autoGain = false;
    Quality quality = Quality::live;
    Hum hum {};
    Denoise denoise {};
    Expand expand {};
    double mix = 1;

    bool operator== (const Settings&) const = default;
};

#if defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif

} // namespace noise1
