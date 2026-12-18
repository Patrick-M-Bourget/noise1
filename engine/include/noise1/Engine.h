#pragma once

// noise1's DSP Engine: plain C++, with no JUCE (tests/engine/NoJuce.cmake checks it). It starts as Output Gain alone,
// gliding to each new level (plugkit's Smoother), and Global Bypass. The Plugin Shell (plugin/) owns one, and feeds
// it its Settings and its audio on the audio thread, and tells the host its tail and its latency.
//
// Under Global Bypass a tail rings out (plugkit's docs/adr/0005): an Engine with one, such as a delay's or a reverb's,
// stops feeding the input into it, with the bypass fade, and lets what is already in it ring out over the input.

#include "noise1/Settings.h"

#include "plugkit/Smoother.h"

namespace noise1
{

class Engine
{
public:
    // Before the first block, and whenever the sample rate or the most samples a block holds changes. Allocates
    // nothing that process() needs to allocate later. The gain jumps to the current settings' level.
    void prepare (double sampleRate, int maximumBlockSize, int numChannels);

    // The settings for the next block onward. Audio thread; allocates nothing.
    void setSettings (const Settings& settings);
    const Settings& settings() const { return current; }

    // How long the output rings on after the input stops, in seconds, with these settings: the tail the Plugin Shell
    // gives the host, which keeps calling process() that long after silence. Output Gain alone has none. A delay or a
    // reverb gives the longest its settings can ring. Any thread.
    static double tailSecondsFor (const Settings& settings);

    // How many samples the output lags the input by, with these settings at sampleRate: the latency the Plugin Shell
    // gives the host, which delays the other tracks to match, and reports again when a setting changes it. Output Gain
    // alone has none. Global Bypass doesn't change it: what Global Bypass glides to, the input, is delayed by the same,
    // so switching lines up. Any thread.
    static int latencySamplesFor (const Settings& settings, double sampleRate);

    // Plays numSamples of numChannels channels in place, a NaN or infinite input sample as silence. Audio thread;
    // allocates nothing.
    void process (float* const* channels, int numChannels, int numSamples);

private:
    // The gain the current settings ask for: Output Gain's, or unity under Global Bypass.
    double targetGain() const;

    Settings current;
    plugkit::Smoother gain;
};

} // namespace noise1
