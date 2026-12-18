// What the host hears of the Engine's tail and latency: the tail for the settings the host parameters hold, the latency
// at prepareToPlay(), and the latency again after a block plays with a setting changed, once the message thread reports
// it (as LatencyReporter's timer does).

#include "Parameters.h"
#include "TemporaryProcessor.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

void set (juce::AudioProcessor& processor, const juce::String& id, float plain)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (plain));
}

void playBlock (juce::AudioProcessor& processor, int blockSize)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
}

} // namespace

TEST_CASE ("The host is told the Engine's tail for the settings the host parameters hold")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    host::TemporaryProcessor processor;
    CHECK (processor.getTailLengthSeconds() == noise1::Engine::tailSecondsFor (processor.heldSettings()));

    set (processor, noise1::parameters::outputGainId, -9.0f);
    CHECK (processor.getTailLengthSeconds() == noise1::Engine::tailSecondsFor (processor.heldSettings()));
    set (processor, noise1::parameters::globalBypassId, 1.0f);
    CHECK (processor.getTailLengthSeconds() == noise1::Engine::tailSecondsFor (processor.heldSettings()));
}

TEST_CASE ("The host is told the Engine's latency at prepareToPlay, and again after a setting changes it")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const double sampleRate : { 44100.0, 48000.0, 96000.0 })
    {
        host::TemporaryProcessor processor;
        processor.setRateAndBufferSizeDetails (sampleRate, 512);
        processor.prepareToPlay (sampleRate, 512);
        CHECK (processor.getLatencySamples() == noise1::Engine::latencySamplesFor (processor.heldSettings(), sampleRate));

        set (processor, noise1::parameters::outputGainId, 6.0f);
        playBlock (processor, 512);
        processor.reportLatency();
        CHECK (processor.getLatencySamples() == noise1::Engine::latencySamplesFor (processor.heldSettings(), sampleRate));

        set (processor, noise1::parameters::globalBypassId, 1.0f);
        playBlock (processor, 512);
        processor.reportLatency();
        CHECK (processor.getLatencySamples() == noise1::Engine::latencySamplesFor (processor.heldSettings(), sampleRate));
        processor.releaseResources();
    }
}
