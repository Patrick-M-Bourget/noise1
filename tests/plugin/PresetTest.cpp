#include "TemporaryProcessor.h"
#include "plugkit/test/EditorHarness.h"
#include "plugkit/test/AllocationGuard.h"
#include "plugkit/ui/ParameterTable.h"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <random>

namespace
{
using namespace noise1;
using plugkit::ui::CompareSide;
using Processor = host::TemporaryProcessor;

void edit (Processor& p, const char* id, float value)
{
    auto& param = *p.parameterState().getParameter (id);
    param.beginChangeGesture();
    param.setValueNotifyingHost (param.convertTo0to1 (value));
    param.endChangeGesture();
}

Engine::Bytes profile (Processor& p)
{
    const auto frame = p.display();
    return frame.profile ? plugkit::dynamics::NoiseProfileCodec::encode (*frame.profile) : Engine::Bytes {};
}

Engine::Bytes record (Processor& p, float amplitude)
{
    REQUIRE (p.learn());
    juce::AudioBuffer<float> audio (2, 144000);
    std::mt19937 random (20261217);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
            audio.setSample (c, i, amplitude * (float (random()) / 2147483648.f - 1));
    juce::MidiBuffer midi;
    p.processBlock (audio, midi);
    auto bytes = profile (p);
    REQUIRE_FALSE (bytes.empty());
    return bytes;
}

TEST_CASE ("Preset data survives side changes, copy, undo, redo, disk and session reload")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    auto& session = p.session();
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 127);
    auto a = record (p, 0.04f);
    auto preset = session.presetState();
    auto file = session.presetLibrary().save ("Measurement A", preset);
    REQUIRE (file);
    session.presetSaved (preset, "Measurement A");
    CHECK_FALSE (session.isLoadedPresetModified());
    session.selectCompareSide (CompareSide::B);
    CHECK (bool (profile (p) == a));
    auto b = record (p, 0.013f);
    REQUIRE (bool (a != b));
    CHECK (session.isLoadedPresetModified());
    p.requestQuality (Quality::studio);
    edit (p, "mix", 33);
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    Processor restored;
    harness::restoreState (restored, saved);
    auto& s = restored.session();
    REQUIRE (s.compareSide() == CompareSide::B);
    CHECK (bool (profile (restored) == b));
    s.selectCompareSide (CompareSide::A);
    CHECK (restored.requestedQuality() == Quality::monitor);
    CHECK (restored.heldSettings().mix == 1);
    CHECK (bool (profile (restored) == a));
    s.copyToOther();
    s.editHistory().undo();
    s.selectCompareSide (CompareSide::B);
    CHECK (bool (profile (restored) == b));
    CHECK (restored.requestedQuality() == Quality::studio);
    s.copyToOther();
    s.selectCompareSide (CompareSide::A);
    CHECK (bool (profile (restored) == b));
    const auto onDisk = s.presetLibrary().read (*file);
    REQUIRE (s.loadPreset (onDisk, "A"));
    CHECK (bool (profile (restored) == a));
    CHECK (restored.requestedQuality() == Quality::monitor);
    s.editHistory().undo();
    CHECK (bool (profile (restored) == b));
    s.editHistory().redo();
    CHECK (bool (profile (restored) == a));
    restored.clear();
    REQUIRE (s.loadPreset (onDisk, "A"));
    CHECK (bool (profile (restored) == a));
}

TEST_CASE ("Preset factory recall preserves the measurement and cancels transient actions")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 64);
    const auto bytes = record (p, 0.02f);
    auto& session = p.session();
    const auto factory = session.presetLibrary().factoryPresets();
    CHECK (factory.size() == 4);
    for (const auto& item : factory)
    {
        CAPTURE (item.name.toStdString());
        REQUIRE (p.learn());
        p.setListenRemoved (true);
        CHECK_FALSE (item.preset.toXmlString().contains ("noiseProfile"));
        CHECK_FALSE (item.preset.getChildWithName ("PresetData").isValid());
        REQUIRE (session.loadPreset (item.preset, item.name));
        CHECK_FALSE (p.listeningRemoved());
        CHECK (p.display().capture.state != PluginProcessor::Learner::State::capturing);
        CHECK (bool (profile (p) == bytes));
        const auto settings = p.heldSettings();
        CHECK (settings.denoise.enabled == (item.name == "Dialogue Hiss"));
        if (item.name == "Default")
            CHECK (settings.hum.mode == HumMode::off);
        else if (item.name == "Guitar Hum")
            CHECK (settings.hum.mode == HumMode::fixed);
        else if (item.name == "Dialogue Hiss")
            CHECK (settings.denoise.amount == 0.35);
        else if (item.name == "Gentle Expansion")
            CHECK (settings.expand.enabled);
        else FAIL ("Unexpected factory preset");
    }
}
}

TEST_CASE ("Preset parameter contract fixes IDs, mappings, defaults, order and automation")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    auto lines = juce::StringArray::fromLines (juce::File (NOISE1_ROOT "/docs/parameters.csv").loadFileAsString());
    lines.removeEmptyStrings();
    REQUIRE (lines.size() == p.getParameters().size() + 1);
    int i = 0;
    for (auto* item : p.getParameters())
    {
        const auto row = juce::StringArray::fromTokens (lines[++i], ",", "");
        REQUIRE (row.size() == 8);
        CAPTURE (row[0].toStdString());
        auto* param = dynamic_cast<juce::RangedAudioParameter*> (item);
        REQUIRE (param);
        CHECK (param->getParameterID() == row[0]);
        CHECK (param->getVersionHint() == (i <= lines.indexOf ("mix,linear,0,100,1,100,1,%") ? 1 : 2));
        CHECK (param->getLabel() == row[7]);
        CHECK (param->isAutomatable() == (row[6] == "1"));
        CHECK (std::abs (param->convertFrom0to1 (param->getDefaultValue()) - row[5].getDoubleValue()) < 0.0001);
        const double low = row[2].getDoubleValue(), high = row[3].getDoubleValue(), step = row[4].getDoubleValue();
        if (row[1] == "linear")
            CHECK (std::abs (param->getNormalisableRange().interval - step) < 1e-6);
        for (float x : { 0.f, 0.131f, 0.371f, 0.691f, 1.f })
        {
            double expected = row[1] == "log" ? low * std::pow (high / low, x) : low + x * (high - low);
            if (step > 0) expected = low + step * std::round ((expected - low) / step);
            CHECK (std::abs (param->convertFrom0to1 (x) - expected) < 0.0002);
        }
    }
    CHECK (p.parameterState().getParameter ("hum_mode")->getAllValueStrings() == juce::StringArray { "Static", "Gated", "Adaptive" });
    CHECK (p.parameterState().getParameter ("denoise_algorithm")->getAllValueStrings() == juce::StringArray { "Wiener", "Subtraction" });
    CHECK (plugkit::ui::parameterTable::textRoundTripFailures (p.getParameters()).isEmpty());
}

TEST_CASE ("Preset legacy state migration clears stale data and bounds invalid values")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    auto load = [&] (const char* file) {
        auto xml = juce::XmlDocument::parse (juce::File (NOISE1_ROOT "/tests/fixtures").getChildFile (file));
        REQUIRE (xml);
        harness::restoreState (p, *xml);
    };
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 64);
    record (p, 0.02f);
    auto legacy = juce::XmlDocument::parse (juce::File (NOISE1_ROOT "/tests/fixtures/v3.xml"));
    REQUIRE (legacy);
    const auto shared = profile (p);
    REQUIRE_FALSE (shared.empty());
    legacy->setAttribute ("noiseProfile", juce::MemoryBlock (shared.data(), shared.size()).toBase64Encoding());
    p.clear();
    harness::restoreState (p, *legacy);
    CHECK (bool (profile (p) == shared));
    p.clear();
    p.session().selectCompareSide (CompareSide::B);
    CHECK (bool (profile (p) == shared));
    load ("v1.xml");
    CHECK (profile (p).empty());
    CHECK (p.heldSettings().globalBypass);
    CHECK (p.heldSettings().outputGainDb == -7.5);
    CHECK (p.requestedQuality() == Quality::live);
    load ("v2.xml");
    CHECK (p.session().compareSide() == CompareSide::B);
    p.session().selectCompareSide (CompareSide::A);
    CHECK (p.heldSettings().outputGainDb == -3);
    load ("v3.xml");
    CHECK (p.requestedQuality() == Quality::monitor);
    CHECK (p.heldSettings().mix == 0.74);
    p.session().selectCompareSide (CompareSide::B);
    CHECK (p.heldSettings().mix == 0.25);
    load ("invalid.xml");
    CHECK (p.requestedQuality() == Quality::live);
    CHECK (p.display().status == ProfileStatus::invalid);
    CHECK (p.heldSettings().mix == 1);
    CHECK (p.heldSettings().denoise.amount == 0.5);
    CHECK (std::abs (p.heldSettings().expand.attackMs - 2) < 0.001);
    CHECK (p.heldSettings().outputGainDb == 24);
    CHECK (p.heldSettings().hum.frequencyHz == 40);
    p.session().selectCompareSide (CompareSide::B);
    CHECK (p.heldSettings().mix == 1);
}

namespace
{
std::vector<float> render (Processor& p, bool offline, int block, bool automate)
{
    p.setNonRealtime (offline);
    p.prepareToPlay (48000, 511);
    const int latency = p.getLatencySamples();
    const int count = 38000;
    std::vector<float> samples (count);
    for (int i = 0; i < count; ++i)
        samples[size_t (i)] = 0.19f + 0.045f * float (std::sin (0.071 * i));
    juce::MidiBuffer midi;
    std::mt19937 rng (20261218);
    std::size_t allocations = 0;
    int change = 0;
    for (int start = 0; start < count;)
    {
        if (automate && start == change)
        {
            const bool up = (change / 4103) % 2 == 0;
            for (auto id : { "output_gain", "mix", "denoise_amount", "denoise_floor", "denoise_sensitivity",
                             "expand_ratio", "expand_threshold", "expand_range", "expand_attack", "expand_hold",
                             "expand_release", "expand_hysteresis" })
                p.parameterState().getParameter (id)->setValueNotifyingHost (up ? 0.72f : 0.38f);
            edit (p, "denoise_algorithm", up ? 1.f : 0.f);
            change += 4103;
        }
        const int n = std::min ({ count - start, block ? block : 1 + int (rng() % 8193), automate ? change - start : count });
        juce::AudioBuffer<float> audio (2, n);
        for (int c = 0; c < 2; ++c)
            audio.copyFrom (c, 0, samples.data() + start, n);
        {
            plugkit::test::AllocationGuard guard;
            p.processBlock (audio, midi);
            allocations += guard.allocations();
        }
        REQUIRE (p.getLatencySamples() == latency);
        std::copy_n (audio.getReadPointer (0), n, samples.data() + start);
        start += n;
    }
    CHECK (allocations == 0);
    REQUIRE (std::all_of (samples.begin(), samples.end(), [] (float x) { return std::isfinite (x); }));
    for (int i = latency; i + 1024 < count; i += 1024)
        REQUIRE (std::any_of (samples.begin() + i, samples.begin() + i + 1024, [] (float x) { return std::abs (x) > 1e-5f; }));
    return samples;
}

void compare (const std::vector<float>& a, const std::vector<float>& b)
{
    REQUIRE (a.size() == b.size());
    float peak = 0;
    for (size_t i = 0; i < a.size(); ++i)
        peak = std::max (peak, std::abs (a[i] - b[i]));
    CAPTURE (peak);
    CHECK (peak <= 2e-5f);
}
}

TEST_CASE ("Preset state and user presets restore in a new process", "[.reload]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::getCurrentWorkingDirectory();
    const auto phase = folder.getChildFile ("reload.phase").loadFileAsString();
    if (phase.isEmpty()) SKIP ("Use the noise1_session_reload CTest");
    REQUIRE ((phase == "write" || phase == "read"));
    auto file = [&] (const char* name) { return folder.getChildFile (name); };
    auto state = file ("session.bin");
    Processor p;
    auto& s = p.session();
    if (phase == "write")
    {
        p.requestQuality (Quality::monitor);
        p.prepareToPlay (48000, 511);
        edit (p, "denoise_enabled", 1);
        for (auto side : { CompareSide::A, CompareSide::B })
        {
            s.selectCompareSide (side);
            const bool first = side == CompareSide::A;
            auto bytes = record (p, first ? 0.033f : 0.012f);
            REQUIRE (file (first ? "a.bin" : "b.bin").replaceWithData (bytes.data(), bytes.size()));
            edit (p, "output_gain", first ? -3.f : -7.f);
            const auto audio = render (p, false, 511, false);
            REQUIRE (file (first ? "a.raw" : "b.raw").replaceWithData (audio.data(), audio.size() * sizeof (float)));
            if (first)
            {
                const auto disk = s.presetLibrary().save ("User", s.presetState());
                REQUIRE (disk);
                REQUIRE (disk->copyFileTo (file ("User.noise1preset")));
            }
        }
        juce::MemoryBlock saved;
        p.getStateInformation (saved);
        REQUIRE (state.replaceWithData (saved.getData(), saved.getSize()));
        return;
    }

    juce::MemoryBlock saved;
    REQUIRE (state.loadFileAsData (saved));
    harness::restoreState (p, saved);
    CHECK (s.compareSide() == CompareSide::B);
    auto check = [&] (bool first) {
        const auto bytes = profile (p);
        juce::MemoryBlock expected;
        REQUIRE (file (first ? "a.bin" : "b.bin").loadFileAsData (expected));
        CHECK (expected.matches (bytes.data(), bytes.size()));
        CHECK (p.requestedQuality() == Quality::monitor);
        std::vector<float> reference (38000);
        juce::FileInputStream stream (file (first ? "a.raw" : "b.raw"));
        const int size = int (reference.size() * sizeof (float));
        REQUIRE (stream.read (reference.data(), size) == size);
        for (bool offline : { false, true })
            compare (reference, render (p, offline, 0, false));
    };
    check (false);
    s.selectCompareSide (CompareSide::A);
    check (true);
    s.selectCompareSide (CompareSide::B);
    REQUIRE (s.loadPreset (s.presetLibrary().read (file ("User.noise1preset")), "User"));
    CHECK (std::abs (p.heldSettings().outputGainDb + 7.0) < 1e-5);
    edit (p, "output_gain", -3);
    check (true);
}

TEST_CASE ("Preset recall during playback and offline export retains the prepared latency")
{
    juce::ScopedJuceInitialiser_GUI gui;
    for (bool offline : { false, true })
    {
        Processor p;
        p.setNonRealtime (offline);
        p.requestQuality (Quality::monitor);
        p.prepareToPlay (48000, 511);
        auto bytes = record (p, 0.015f);
        auto& session = p.session();
        auto user = session.presetState();
        user.getChildWithName ("PresetData").setProperty ("quality", "2", nullptr);
        juce::MidiBuffer midi;
        auto play = [&] {
            juce::AudioBuffer<float> block (2, 8193);
            for (int c = 0; c < 2; ++c)
                std::fill_n (block.getWritePointer (c), 8193, 0.19f);
            {
                plugkit::test::AllocationGuard guard;
                p.processBlock (block, midi);
                CHECK (guard.allocations() == 0);
            }
            REQUIRE (p.getLatencySamples() == 1024);
            for (int c = 0; c < 2; ++c)
            {
                const auto* samples = block.getReadPointer (c);
                REQUIRE (std::all_of (samples, samples + 8193, [] (float x) { return std::isfinite (x); }));
                int quiet = 0;
                for (int i = 0; i < 8193; ++i)
                {
                    quiet = std::abs (samples[i]) < 1e-6f ? quiet + 1 : 0;
                    if (quiet >= 1024) FAIL ("Empty window during preset recall");
                }
            }
        };
        play();
        session.selectCompareSide (CompareSide::B);
        p.clear();
        play();
        session.selectCompareSide (CompareSide::A);
        CHECK (bool (profile (p) == bytes));
        play();
        REQUIRE (session.loadPreset (user, "Studio"));
        REQUIRE (p.qualityPending());
        play();
        for (const auto& item : session.presetLibrary().factoryPresets())
        {
            REQUIRE (session.loadPreset (item.preset, item.name));
            play();
            CHECK (bool (profile (p) == bytes));
        }
    }
}

TEST_CASE ("Preset automation keeps the sample timeline and glides level changes")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 511);
    record (p, 0.015f);
    edit (p, "expand_enabled", 1);
    edit (p, "denoise_enabled", 1);
    juce::MemoryBlock initial;
    p.getStateInformation (initial);
    auto run = [&] (bool offline, int block) {
        harness::restoreState (p, initial);
        return render (p, offline, block, true);
    };
    const auto reference = run (false, 127);
    for (bool offline : { false, true })
        for (int block : { 0, 17, 511, 8193 })
            compare (reference, run (offline, block));

    Processor gain;
    gain.requestQuality (Quality::live);
    gain.prepareToPlay (48000, 256);
    edit (gain, "output_gain", -12);
    juce::AudioBuffer<float> signal (2, 8192);
    for (int c = 0; c < 2; ++c) std::fill_n (signal.getWritePointer (c), 8192, 0.5f);
    juce::MidiBuffer midi;
    gain.processBlock (signal, midi);
    CHECK (signal.getSample (0, 0) > 0.49f);
    CHECK (signal.getSample (0, 480) < 0.45f);
    CHECK (signal.getSample (0, 480) > 0.13f);
    CHECK (std::abs (signal.getSample (0, 8191) - 0.12559432f) < 1e-5f);
}

TEST_CASE ("Hum automation retunes the playing signal, preserves latency and settles on the last bank")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    edit (p, "hum_enabled", 1);
    p.requestQuality (Quality::live);
    edit (p, "hum_depth", 0);
    p.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    int position = 0;
    auto render = [&] (int blocks) {
        for (int i = 0; i < blocks; ++i)
        {
            for (int j = 0; j < 512; ++j)
            {
                const auto sample = float (0.2 * std::sin (juce::MathConstants<double>::twoPi * position++ / 800.0));
                for (int c = 0; c < 2; ++c) audio.setSample (c, j, sample);
            }
            std::size_t allocations;
            {
                plugkit::test::AllocationGuard guard;
                p.processBlock (audio, midi);
                allocations = guard.allocations();
            }
            REQUIRE (allocations == 0);
        }
        return audio.getRMSLevel (0, 0, 512);
    };
    REQUIRE (render (12) > 0.1f);
    edit (p, "hum_depth", 36);
    CHECK (render (120) < 0.01f);
    const double longTail = p.getTailLengthSeconds();
    edit (p, "hum_q", 3);
    render (1);
    CHECK (p.getTailLengthSeconds() >= longTail);
    render (24);
    CHECK (p.getTailLengthSeconds() < longTail);
    edit (p, "hum_mode", 1);
    for (int i = 0; i < 30; ++i)
    {
        edit (p, "hum_frequency", float (40 + i));
        edit (p, "hum_harmonics", float (1 + i));
        edit (p, "hum_depth", float (48 - i));
        edit (p, "hum_q", float (4 + i));
        edit (p, "hum_gate_floor", float (-100 + i));
        edit (p, "hum_hysteresis", 0.2f * float (i));
        render (1);
    }
    render (60);
    CHECK (p.display().hum == p.heldSettings().hum);
    CHECK_FALSE (p.display().settling);
    CHECK_FALSE (p.display().pending);
    CHECK (p.getLatencySamples() == 0);
    for (const auto& item : p.session().presetLibrary().factoryPresets())
        if (item.name == "Guitar Hum")
        {
            REQUIRE (p.session().loadPreset (item.preset, item.name));
            render (60);
            CHECK (p.display().hum == p.heldSettings().hum);
            CHECK (p.display().hum.mode == HumMode::fixed);
            return;
        }
    FAIL ("Missing Guitar Hum");
}

TEST_CASE ("A live Hum edit cancels replacement Learn and preserves the stored profile")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.requestQuality (Quality::monitor);
    edit (p, "hum_enabled", 1);
    p.prepareToPlay (48000, 512);
    const auto saved = record (p, 0.02f);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    audio.clear();
    REQUIRE (p.learn());
    p.processBlock (audio, midi);
    REQUIRE (p.display().capture.state == PluginProcessor::Learner::State::capturing);
    edit (p, "hum_frequency", 50);
    p.processBlock (audio, midi);
    CHECK (p.display().capture.state != PluginProcessor::Learner::State::capturing);
    CHECK (p.display().status == ProfileStatus::staleHum);
    CHECK (bool (profile (p) == saved));
    edit (p, "hum_frequency", 60);
    for (int i = 0; i < 60; ++i) p.processBlock (audio, midi);
    CHECK (p.display().status == ProfileStatus::ready);
    CHECK (bool (profile (p) == saved));
    CHECK (p.getLatencySamples() == 1024);
}
