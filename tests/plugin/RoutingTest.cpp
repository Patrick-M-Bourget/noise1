#include "TemporaryProcessor.h"
#include <plugkit/test/AllocationGuard.h>
#include <catch2/catch_test_macros.hpp>

namespace
{
using namespace noise1;
struct Timeline : juce::AudioPlayHead
{
    PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
};

TEST_CASE ("Host routing defers quality changes and reports the prepared latency only")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Timeline head;
    host::TemporaryProcessor p;
    p.setPlayHead (&head);
    p.setRateAndBufferSizeDetails (48000, 64);
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 64);
    CHECK (p.getLatencySamples() == 1024);
    head.info.setIsPlaying (true);
    p.requestQuality (Quality::studio);
    juce::AudioBuffer<float> audio (2, 2048);
    audio.clear();
    audio.setSample (0, 0, 0.5f);
    juce::MidiBuffer midi;
    p.processBlock (audio, midi);
    p.reportLatency();
    CHECK (p.qualityPending());
    CHECK (p.preparedQuality() == Quality::monitor);
    CHECK (p.getLatencySamples() == 1024);
    CHECK (audio.getSample (0, 1024) == 0.5f);
    head.info.setIsPlaying (false);
    p.releaseResources();
    p.prepareToPlay (48000, 64);
    CHECK_FALSE (p.qualityPending());
    CHECK (p.getLatencySamples() == 4096);
}

struct PdcListener : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override
    {
        ++changes;
    }
    int changes = 0;
};

TEST_CASE ("Host routing matches reported PDC through bypass and irregular offline callbacks")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Timeline head;
    host::TemporaryProcessor p;
    juce::MidiBuffer midi;
    p.setPlayHead (&head);
    head.info.setIsPlaying (true);
    PdcListener listener;
    p.addListener (&listener);
    for (int channels : { 1, 2 })
    for (double rate : { 44100., 48000., 88200., 96000., 176400., 192000. })
    for (auto quality : { Quality::live, Quality::monitor, Quality::studio })
    for (bool offline : { false, true })
    {
        const auto layout = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        auto buses = p.getBusesLayout();
        buses.inputBuses.set (0, layout);
        buses.outputBuses.set (0, layout);
        REQUIRE (p.setBusesLayout (buses));
        p.setNonRealtime (offline);
        p.setRateAndBufferSizeDetails (rate, 511);
        p.requestQuality (quality);
        p.prepareToPlay (rate, 511);
        const int w = quality == Quality::live ? 0 : quality == Quality::monitor ? 1024 : 4096;
        CAPTURE (channels, rate, w, offline);
        REQUIRE (p.getLatencySamples() == w);
        CHECK (std::abs (p.getTailLengthSeconds() - w / rate) < 1e-12);
        const int calls = listener.changes;
        int offset = 0;
        const int sizes[] { 0, 1, 15, 16, 17, 63, 64, 127, 256, 511, 1024, 8193 };
        const int n = 12617;
        auto sample = [=] (int ch, int t) {
            if (t < 0 || t >= n) return 0.0f;
            return (ch ? -1.f : 1.f) * (t == 0 || t == n - 1 || t == w / 2 || t == w / 2 - 1 || t == w - 1
                                         ? 0.875f : float (t % 17) / 32);
        };
        bool exact = true;
        std::size_t allocations = 0;
        for (int b = 0; offset < n + w; ++b)
        {
            const int size = std::min (sizes[b % 12], n + w - offset);
            juce::AudioBuffer<float> audio (channels, size);
            for (int ch = 0; ch < channels; ++ch)
                for (int i = 0; i < size; ++i)
                    audio.setSample (ch, i, sample (ch, offset + i));
            head.info.setTimeInSamples (offset);
            plugkit::test::AllocationGuard guard;
            if (b % 2 == 0)
                p.processBlock (audio, midi);
            else
                p.processBlockBypassed (audio, midi);
            allocations += guard.allocations();
            for (int ch = 0; ch < channels; ++ch)
                for (int i = 0; i < size; ++i)
                    exact &= audio.getSample (ch, i) == sample (ch, offset + i - w);
            offset += size;
        }
        CHECK (exact);
        CHECK (allocations == 0);
        CHECK (listener.changes == calls);
        p.releaseResources();
    }
    CHECK (listener.changes > 0);
    p.removeListener (&listener);
}

TEST_CASE ("Host routing clears delayed audio after a loop or reset and tolerates a stationary stopped playhead")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Timeline head;
    host::TemporaryProcessor p;
    p.setPlayHead (&head);
    p.setRateAndBufferSizeDetails (48000, 512);
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 512);
    juce::MidiBuffer midi;
    auto step = [&] (int position, bool playing, float x) {
        head.info.setIsPlaying (playing);
        head.info.setTimeInSamples (position);
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        buffer.setSample (0, 0, x);
        p.processBlock (buffer, midi);
        return buffer.getSample (0, 0);
    };
    CHECK (step (5000, true, 0.5f) == 0);
    CHECK (step (5512, true, 0.75f) == 0);
    CHECK (step (0, true, 0.25f) == 0);
    CHECK (step (512, true, 0.5f) == 0);
    CHECK (step (1024, true, 0.0f) == 0.25f);
    p.reset();
    CHECK (step (1536, true, 0.5f) == 0);
    CHECK (step (500, false, 0.25f) == 0);
    CHECK (step (500, false, 0.5f) == 0);
    CHECK (step (500, false, 0.75f) == 0.25f);
}

TEST_CASE ("Host routing clears Listen Removed on either bypass, session load and editor close")
{
    juce::ScopedJuceInitialiser_GUI gui;
    host::TemporaryProcessor p;
    p.setRateAndBufferSizeDetails (48000, 16);
    p.prepareToPlay (48000, 16);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio (2, 16);
    audio.clear();
    audio.setSample (0, 0, 0.75f);
    p.setListenRemoved (true);
    p.processBlock (audio, midi);
    CHECK (audio.getSample (0, 0) == 0);
    p.processBlockBypassed (audio, midi);
    CHECK_FALSE (p.listeningRemoved());
    p.setListenRemoved (true);
    auto* bypass = p.parameterState().getParameter (parameters::globalBypassId);
    REQUIRE (bypass);
    bypass->setValueNotifyingHost (1);
    p.processBlock (audio, midi);
    CHECK_FALSE (p.listeningRemoved());
    bypass->setValueNotifyingHost (0);
    juce::MemoryBlock state;
    p.setListenRemoved (true);
    p.getStateInformation (state);
    p.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK_FALSE (p.listeningRemoved());
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        p.setListenRemoved (true);
        CHECK (p.listeningRemoved());
    }
    CHECK_FALSE (p.listeningRemoved());
}

TEST_CASE ("Listen Removed stays live while offline blocks render the mix from the first sample")
{
    juce::ScopedJuceInitialiser_GUI gui;
    host::TemporaryProcessor p;
    p.setRateAndBufferSizeDetails (48000, 800);
    auto* hum = p.parameterState().getParameter ("hum_enabled");
    REQUIRE (hum);
    hum->setValueNotifyingHost (1);
    p.prepareToPlay (48000, 800);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block (2, 800);
    const auto render = [&] (int blocks = 1) {
        // One period of 60 Hz per block.
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 800; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    block.setSample (ch, i, 0.4f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * i / 800.0)));
            p.processBlock (block, midi);
        }
        return block.getMagnitude (0, 0, 800);
    };
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    REQUIRE (render (120) < 0.1f); // let the notch settle
    p.setListenRemoved (true);
    REQUIRE (render() > 0.3f);
    p.setNonRealtime (true);
    CHECK (render() < 0.1f);
    CHECK (p.listeningRemoved());
    p.setNonRealtime (false);
    CHECK (render() > 0.3f);
    editor.reset();
    CHECK (render() < 0.1f);
}

TEST_CASE ("Host routing JUCE graph compensates a parallel dry path in offline export")
{
    juce::ScopedJuceInitialiser_GUI gui;
    using Graph = juce::AudioProcessorGraph;
    using Port = Graph::AudioGraphIOProcessor;
    for (auto quality : { Quality::live, Quality::monitor, Quality::studio })
    {
        Graph graph;
        graph.setPlayConfigDetails (2, 2, 48000, 127);
        auto processor = std::make_unique<host::TemporaryProcessor>();
        processor->requestQuality (quality);
        auto input = graph.addNode (std::make_unique<Port> (Port::audioInputNode));
        auto insert = graph.addNode (std::move (processor));
        auto output = graph.addNode (std::make_unique<Port> (Port::audioOutputNode));
        for (int c = 0; c < 2; ++c)
        {
            REQUIRE (graph.addConnection ({ { input->nodeID, c }, { insert->nodeID, c } }));
            REQUIRE (graph.addConnection ({ { insert->nodeID, c }, { output->nodeID, c } }));
            REQUIRE (graph.addConnection ({ { input->nodeID, c }, { output->nodeID, c } }));
        }
        graph.setNonRealtime (true);
        graph.prepareToPlay (48000, 127);
        const int delay = quality == Quality::live ? 0 : quality == Quality::monitor ? 1024 : 4096;
        REQUIRE (graph.getLatencySamples() == delay);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer (2, 127);
        auto signal = [] (int t) { return t >= 0 && t < 5000 ? float (t % 31 - 15) / 64 : 0.0f; };
        double peak = 0;
        for (int offset = 0; offset < 5000 + delay; offset += 127)
        {
            for (int i = 0; i < 127; ++i)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, signal (offset + i - c));
            graph.processBlock (buffer, midi);
            for (int i = 0; i < 127; ++i)
                for (int c = 0; c < 2; ++c)
                    peak = std::max (peak, std::abs (buffer.getSample (c, i) - 2.0 * signal (offset + i - c - delay)));
        }
        CAPTURE (delay);
        CHECK (peak == 0);
        graph.releaseResources();
    }
}
}
