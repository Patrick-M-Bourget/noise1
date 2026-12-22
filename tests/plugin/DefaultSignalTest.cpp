#include "TemporaryProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

TEST_CASE ("A fresh insert arms Denoise in Monitor and stays dry until a profile is available")
{
    const juce::ScopedJuceInitialiser_GUI initialise;
    host::TemporaryProcessor processor;
    REQUIRE (processor.requestedQuality() == noise1::Quality::monitor);
    REQUIRE (processor.heldSettings().denoise.enabled);
    REQUIRE (processor.heldSettings().denoise.amount == 0.5);
    REQUIRE_FALSE (processor.learn());
    processor.prepareToPlay (48000, 256);
    REQUIRE (processor.getLatencySamples() == 1024);
    REQUIRE_FALSE (processor.qualityPending());
    auto* amount = processor.parameterState().getParameter ("denoise_amount");
    REQUIRE (amount);
    amount->setValueNotifyingHost (0.75f);
    CHECK (processor.heldSettings().denoise.amount == 0.75);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio (2, 256);
    for (int block = 0; block < 12; ++block)
    {
        auto signal = [] (int t) { return t < 0 ? 0.f : float (t % 61 - 30) / 32.f; };
        for (int i = 0; i < 256; ++i)
        {
            const float x = signal (block * 256 + i);
            audio.setSample (0, i, x);
            audio.setSample (1, i, -x);
        }
        processor.processBlock (audio, midi);
        for (int i = 0; i < 256; ++i)
        {
            const float x = signal (block * 256 + i - 1024);
            REQUIRE (audio.getSample (0, i) == x);
            REQUIRE (audio.getSample (1, i) == -x);
        }
    }
    CHECK (processor.learn());
}

TEST_CASE ("Explicit Live preserves mono and stereo samples with zero latency")
{
    const juce::ScopedJuceInitialiser_GUI initialise;
    for (const int channels : { 1, 2 })
    {
        host::TemporaryProcessor processor;
        processor.requestQuality (noise1::Quality::live);
        const auto layout = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        auto buses = processor.getBusesLayout();
        buses.inputBuses.set (0, layout);
        buses.outputBuses.set (0, layout);
        REQUIRE (processor.setBusesLayout (buses));

        for (const double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        {
            CAPTURE (channels, rate);
            processor.setRateAndBufferSizeDetails (rate, 511);
            processor.prepareToPlay (rate, 511);
            CHECK (processor.getLatencySamples() == 0);
            for (const int size : { 1, 15, 16, 17, 127, 511 })
            {
                CAPTURE (size);
                juce::AudioBuffer<float> audio (channels, size);
                for (int ch = 0; ch < channels; ++ch)
                    for (int i = 0; i < size; ++i)
                        audio.setSample (ch, i, static_cast<float> ((i * 13 + ch * 17) % 61 - 30) / 32.0f);

                const juce::AudioBuffer<float> original (audio);
                juce::MidiBuffer midi;
                processor.processBlock (audio, midi);
                for (int ch = 0; ch < channels; ++ch)
                    CHECK (std::equal (original.getReadPointer (ch), original.getReadPointer (ch) + size,
                                       audio.getReadPointer (ch)));
            }
            processor.reportLatency();
            CHECK (processor.getLatencySamples() == 0);
            processor.releaseResources();
        }
    }
}

TEST_CASE ("noise1 rejects mismatched mono and stereo layouts")
{
    const juce::ScopedJuceInitialiser_GUI initialise;
    host::TemporaryProcessor processor;
    auto buses = processor.getBusesLayout();
    buses.inputBuses.set (0, juce::AudioChannelSet::mono());
    buses.outputBuses.set (0, juce::AudioChannelSet::stereo());
    CHECK_FALSE (processor.setBusesLayout (buses));
    buses.inputBuses.set (0, juce::AudioChannelSet::stereo());
    buses.outputBuses.set (0, juce::AudioChannelSet::mono());
    CHECK_FALSE (processor.setBusesLayout (buses));
}
