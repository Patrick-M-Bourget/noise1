#include "Body.h"
#include "plugkit/ui/staple/Help.h"
#include "plugkit/ui/staple/controls/KnobTooltip.h"
#include "plugkit/ui/UiScale.h"
#include "PluginEditor.h"
#include "TemporaryProcessor.h"
#include "plugkit/test/EditorHarness.h"
#include "plugkit/test/AllocationGuard.h"
#include <catch2/catch_test_macros.hpp>
#include <random>
#include <thread>
#include <numbers>

namespace
{
using namespace noise1;
using Host = harness::OpenEditor<host::TemporaryProcessor>;

struct Stream
{
    int position = 0;
    std::mt19937 random { 20261217 };
    void play (PluginProcessor& p, int count, float noise = 0.023f, bool music = false)
    {
        juce::MidiBuffer midi;
        std::size_t allocations = 0;
        for (int i = 0; i < count; i += 512)
        {
            const int n = std::min (count - i, 512);
            juce::AudioBuffer<float> audio (2, n);
            for (int j = 0; j < n; ++j)
            {
                double t = (position + i + j) * 2 * std::numbers::pi / 48000;
                double sample = noise * (std::sin (60 * t) * 5 + std::sin (120 * t));
                if (music)
                    for (int h = 1; h <= 18; ++h)
                        sample += 0.12 * std::sin (220 * h * t) / h;
                for (int c = 0; c < 2; ++c)
                    audio.setSample (c, j, float (sample + noise * (double (random()) / random.max() * 2 - 1)));
            }
            plugkit::test::AllocationGuard guard;
            p.processBlock (audio, midi);
            allocations += guard.allocations();
        }
        position += count;
        CHECK (allocations == 0);
    }
};

TEST_CASE ("Listen Removed updates the helper in place when monitoring changes")
{
    Host host;
    auto& button = host.showing<staple::IconButton> ("Listen Removed");
    auto& strip = host.showing<plugkit::ui::HelpStrip>();
    host.prepareStationaryHover();
    strip.showHelpOf (&button);
    const auto idle = strip.shown();
    REQUIRE (idle.title == "Listen Removed");
    REQUIRE (idle.text == button.getDescription());
    host.processor.setListenRemoved (true);
    REQUIRE (host.settleUntil ([&] { return strip.shown().title == "Stop Listening"; }));
    CHECK (strip.shown().text.contains ("Return"));
    CHECK (button.getDescription() == strip.shown().text);
    host.processor.setListenRemoved (false);
    CHECK (host.settleUntil ([&] { return strip.shown() == idle; }));
}

TEST_CASE ("Listen Removed never relabels a held or pending mix peak as removed noise")
{
    Host host;
    auto& p = host.processor;
    p.prepareToPlay (48000, 512);
    host.showing<Body>().tick (0);
    Stream stream;
    stream.play (p, 8192);
    auto& out = host.showing<plugkit::ui::PeakMeter> ("Output dBFS");
    auto& in = host.showing<plugkit::ui::PeakMeter> ("Input dBFS");
    REQUIRE (host.settleUntil ([&] { return out.heldDb() > -30 && in.heldDb() > -30; }));

    // Leave loud programme blocks waiting for the next editor tick.
    stream.play (p, 2048, 0.1f);
    p.setListenRemoved (true);
    host.showing<Body>().tick (0);
    CHECK (out.getTitle() == "Removed dBFS");
    CHECK (out.heldDb() < -80);
    stream.play (p, 4096);
    host.settle();
    CHECK (out.heldDb() < -80);
    CHECK (in.heldDb() > -8);
    p.setListenRemoved (false);
    host.showing<Body>().tick (0);
    stream.play (p, 4096);
    REQUIRE (host.settleUntil ([&] { return out.heldDb() > -30; }));
    CHECK (out.getTitle() == "Output dBFS");
    CHECK (out.heldDb() < -12);
}

TEST_CASE ("Profile workflow survives editor closure, cancellation, failed replacement, restore and clear")
{
    Host host;
    auto& p = host.processor;
    Stream stream;
    p.requestQuality (Quality::live);
    p.prepareToPlay (48000, 512);
    CHECK_FALSE (p.learn());
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 512);
    REQUIRE (p.learn());
    stream.play (p, 86400);
    CHECK (p.display().capture.receivedSamples == 86400);
    host.editor.reset();
    stream.play (p, 57600);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    CHECK (p.display().status == ProfileStatus::ready);
    REQUIRE (p.learn());
    stream.play (p, 512);
    p.cancel();
    stream.play (p, 512);
    CHECK (p.display().status == ProfileStatus::ready);
    REQUIRE (p.learn());
    stream.play (p, 144000, 0);
    CHECK (p.display().capture.error == plugkit::dynamics::NoiseProfileLearner::Error::silent);
    CHECK (p.display().status == ProfileStatus::ready);
    p.clear();
    CHECK (p.display().status == ProfileStatus::empty);
    p.requestQuality (Quality::studio);
    p.prepareToPlay (48000, 512);
    p.setStateInformation (state.getData(), int (state.getSize()));
    CHECK (p.display().status == ProfileStatus::wrongWindow);
    CHECK (p.qualityPending());
    CHECK (p.requestedQuality() == Quality::monitor);
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 512);
    CHECK (p.display().status == ProfileStatus::ready);
    host.editor.reset (p.createEditor());
    REQUIRE (p.learn());
    stream.play (p, 144000, 0.012f);
    auto replacement = p.display();
    REQUIRE (replacement.profile);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), int (state.getSize()));
    REQUIRE (xml);
    auto* compare = xml->getChildByName ("ABCompare");
    REQUIRE (compare);
    auto* profile = compare->getChildByName ("PresetData");
    REQUIRE (profile);
    profile->setAttribute ("noiseProfile", "70000.bad");
    harness::restoreState (p, *xml);
    CHECK (p.display().status == ProfileStatus::invalid);
    CHECK_FALSE (p.display().profile);
    p.clear();
    CHECK (p.display().status == ProfileStatus::empty);
}
}

namespace
{
using namespace plugkit::ui;

void key (Host& host, juce::Component& button)
{
    REQUIRE (button.isEnabled());
    button.grabKeyboardFocus();
    REQUIRE (host.settleUntil ([&] { return button.hasKeyboardFocus (false); }));
    REQUIRE (host.press (juce::KeyPress (juce::KeyPress::returnKey)));
    host.settle (160);
}

TEST_CASE ("Profile workflow distinguishes a failed first Learn from a failed replacement")
{
    Host host;
    auto& p = host.processor;
    Stream stream;
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 512);
    REQUIRE (p.learn());
    stream.play (p, 144000, 0);
    host.settle (180);
    auto& clear = host.showing<staple::PillButton> ("Dismiss");
    REQUIRE (clear.isEnabled());
    CHECK (clear.getDescription().contains ("Dismiss"));
    CHECK (clear.getButtonText() == "Dismiss");
    const auto beforeDismiss = p.session().editHistory().undoSteps();
    key (host, clear);
    stream.play (p, 4096);
    host.settle (120);
    CHECK_FALSE (clear.isVisible());
    CHECK (p.display().capture.error == plugkit::dynamics::NoiseProfileLearner::Error::none);
    CHECK (p.session().editHistory().undoSteps() == beforeDismiss);
    REQUIRE (p.learn());
    stream.play (p, 144000);
    REQUIRE (p.display().status == ProfileStatus::ready);
    REQUIRE (p.learn());
    stream.play (p, 144000, 0);
    host.settle (180);
    CHECK (clear.isVisible());
    CHECK (clear.getButtonText() == "Dismiss");
    CHECK (clear.getTitle() == "Dismiss");
    CHECK (host.showing<Body>().statusText().contains ("Profile kept"));
    CHECK (clear.getDescription().contains ("previous profile"));
    CHECK (clear.getDescription() == staple::helpTextOf (clear));
    CHECK (p.display().status == ProfileStatus::ready);
    const auto beforeRetry = p.session().editHistory().undoSteps();
    clear.onClick();
    CHECK_FALSE (clear.isEnabled());
    clear.onClick(); // Second click of a double-click on Dismiss.
    stream.play (p, 4096);
    REQUIRE (host.settleUntil ([&] { return clear.isEnabled() && clear.getTitle() == "Clear Profile"; }));
    CHECK (p.display().status == ProfileStatus::ready);
    CHECK (p.display().capture.error == plugkit::dynamics::NoiseProfileLearner::Error::none);
    CHECK (p.session().editHistory().undoSteps() == beforeRetry);
    key (host, clear);
    CHECK_FALSE (p.display().profile);
    p.session().editHistory().undo();
    REQUIRE (p.display().profile);
}

TEST_CASE ("Learn distinguishes noise alone, a stopped source, Denoise off and a protected replacement")
{
    Host host;
    auto& p = host.processor;
    p.prepareToPlay (48000, 512);
    auto& body = host.showing<Body>();
    auto& learn = host.showing<staple::PillButton> ("Learn");
    auto& amount = host.showing<staple::Knob> ("Amount");
    body.tick (0);
    CHECK (learn.getDescription().contains ("3 seconds of noise alone"));
    CHECK_FALSE (learn.getDescription().contains ("replaces"));
    key (host, amount);
    REQUIRE_FALSE (amount.isPowerOn());
    CHECK (staple::helpTextOf (learn).contains ("Turn on Denoise at Amount"));
    key (host, learn);
    CHECK (body.statusText() == "Play noise alone");
    CHECK (learn.getDescription().contains ("Cancel"));
    Stream stream;
    stream.play (p, 48000);
    body.tick (0);
    CHECK (body.statusText() == "Learning noise");
    CHECK (learn.getDescription().contains ("33%"));
    stream.play (p, 96000);
    REQUIRE (host.settleUntil ([&] { return learn.getTitle() == "Learn"; }));
    stream.play (p, 4096);
    REQUIRE (host.settleUntil ([&] { return body.statusText() == "Turn on Denoise at Amount"; }));
    CHECK (learn.getDescription().contains ("Turn on Denoise at Amount"));
    CHECK (learn.getDescription().contains ("replaces"));
    CHECK (staple::helpTextOf (learn).contains ("3 seconds of noise alone"));
    key (host, learn);
    CHECK (learn.getDescription().contains ("keep the previous profile"));
    key (host, learn);
    CHECK (p.display().status == ProfileStatus::ready);
    CHECK_FALSE (amount.isPowerOn());
}

TEST_CASE ("Footer keeps Algorithm and Quality still while the active latency changes")
{
    Host host;
    host.editor->setSize (960, 600);
    auto& p = host.processor;
    auto& latency = host.showing<juce::Label> ("Prepared latency");
    auto& algorithm = host.showing<staple::ChoiceChip> ("Algorithm");
    auto& quality = host.showing<staple::ChoiceChip> ("Quality");
    CHECK (latency.getText() == "Awaiting prepare");
    REQUIRE (algorithm.getInlineLabel() == "Algorithm");
    REQUIRE (quality.getInlineLabel() == "Quality");
    const auto qualityX = quality.getScreenX();
    p.prepareToPlay (48000, 512);
    algorithm.pick (1);
    quality.pick (2);
    REQUIRE (host.settleUntil ([&] { return latency.getText() == "Using Monitor 21.3 ms"; }));
    CHECK (quality.getScreenX() == qualityX);
    CHECK (algorithm.getButtonText() == "Subtraction");
    CHECK (algorithm.getScreenBounds().getRight() < quality.getScreenX());
    CHECK (quality.getScreenBounds().getRight() < latency.getScreenX());
    CHECK (quality.getButtonText() == "Studio");
    CHECK (latency.getWidth() >= staple::textWidth (latency.getFont(), latency.getText()));
    p.prepareToPlay (48000, 512);
    REQUIRE (host.settleUntil ([&] { return latency.getText() == "85.3 ms"; }));
    CHECK (quality.getScreenX() == qualityX);
}

TEST_CASE ("Quality cannot interrupt Learn and Algorithm preserves the capture and profile")
{
    Host host;
    auto& p = host.processor;
    p.prepareToPlay (48000, 512);
    Stream stream;
    auto& quality = host.showing<staple::ChoiceChip> ("Quality");
    auto& algorithm = host.showing<staple::ChoiceChip> ("Algorithm");
    auto& history = p.session().editHistory();
    const auto before = history.undoSteps();
    REQUIRE (p.learn());
    quality.pick (2); // a menu still open as Learn started
    REQUIRE (p.requestedQuality() == Quality::monitor);
    stream.play (p, 24000);
    REQUIRE (host.settleUntil ([&] { return ! quality.isEnabled(); }));
    CHECK (staple::helpTextOf (quality).contains ("Cancel"));
    CHECK (algorithm.isEnabled());
    quality.pick (0);
    quality.pick (1);
    CHECK (history.undoSteps() == before);
    CHECK_FALSE (p.qualityPending());
    algorithm.pick (1);
    algorithm.pick (1);
    REQUIRE (history.undoSteps() == before + 1);
    history.undo();
    CHECK (p.heldSettings().denoise.algorithm == Algorithm::wiener);
    algorithm.pick (0);
    REQUIRE (history.canRedo());
    history.redo();
    CHECK (p.heldSettings().denoise.algorithm == Algorithm::subtraction);
    stream.play (p, 120000);
    REQUIRE (host.settleUntil ([&] { return quality.isEnabled() && p.display().profile.has_value(); }));
    const auto steps = history.undoSteps();
    quality.pick (1);
    CHECK (steps == history.undoSteps());
    REQUIRE (p.learn());
    REQUIRE (host.settleUntil ([&] { return ! quality.isEnabled(); }));
    p.cancel();
    REQUIRE (host.settleUntil ([&] { return quality.isEnabled(); }));
    CHECK (p.display().profile.has_value());
    CHECK (history.undoSteps() == steps);
    quality.pick (2);
    CHECK (p.requestedQuality() == Quality::studio);
    CHECK (history.undoSteps() == steps + 1);
    history.undo();
    CHECK (p.requestedQuality() == Quality::monitor);
    CHECK (p.display().profile.has_value());
}

TEST_CASE ("Quality changes distinguish a stored profile from an active measurement without erasing it")
{
    Host host;
    auto& p = host.processor;
    auto& body = host.showing<Body>();
    auto& plot = host.showing<NoiseView>();
    const auto presetHelp = staple::helpTextOf (static_cast<PluginEditor&> (*host.editor).header().presetBrowser());
    CHECK (presetHelp.contains ("Factory presets keep"));
    CHECK (presetHelp.contains ("User presets replace"));
    Stream stream;
    p.prepareToPlay (48000, 512);
    REQUIRE (p.learn());
    stream.play (p, 144000);
    REQUIRE (p.display().profile);
    const auto prepare = [&] (Quality quality, double rate) {
        p.requestQuality (quality);
        p.prepareToPlay (rate, 512);
        stream.play (p, 8192);
        body.tick (0);
        CHECK (plot.hasOverlay());
        CHECK (p.display().profile.has_value());
    };
    prepare (Quality::studio, 48000);
    CHECK (body.statusText() == "Return to Monitor or learn again");
    CHECK (host.showing<staple::PillButton> ("Learn").getDescription().contains ("Return to Monitor"));
    CHECK (plot.getDescription().contains ("Stored profile"));
    prepare (Quality::monitor, 44100);
    CHECK (body.statusText() == "Rate changed. Learn again");
    prepare (Quality::monitor, 48000);
    CHECK (body.statusText().isEmpty());
    CHECK (plot.getDescription().contains ("Profile ready"));
}

TEST_CASE ("Profile workflow keyboard controls and actual meter data follow the processor")
{
    Host host;
    auto& p = host.processor;
    auto& live = host.showing<staple::PillButton> ("Learn");
    auto& body = host.showing<Body>();
    CHECK (p.requestedQuality() == Quality::monitor);
    CHECK (live.isEnabled());
    CHECK (body.statusText() == "Play 3 s of noise alone");
    p.requestQuality (Quality::live);
    p.prepareToPlay (48000, 512);
    host.settle (180);
    CHECK_FALSE (live.isEnabled());
    CHECK (live.getDescription().contains ("Monitor"));
    auto& algorithm = host.showing<staple::ChoiceChip> ("Algorithm");
    CHECK (algorithm.isEnabled());
    CHECK (staple::helpTextOf (algorithm).contains ("Live skips Denoise"));
    CHECK (body.statusText() == "Choose Monitor or Studio to learn");
    auto& power = host.showing<staple::Knob> ("Amount");
    key (host, power);
    CHECK (body.statusText() == "Choose Monitor or Studio to learn");
    auto& expand = host.showing<staple::Knob> ("Threshold");
    key (host, expand);
    CHECK (body.statusText().isEmpty());
    key (host, expand);
    key (host, power);
    auto& quality = host.showing<staple::ChoiceChip> ("Quality");
    quality.grabKeyboardFocus();
    REQUIRE (host.settleUntil ([&] { return quality.hasKeyboardFocus (false); }));
    const int qualityX = quality.getScreenX();
    REQUIRE (host.press (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (quality.getButtonText() == "Monitor");
    auto& latency = host.showing<juce::Label> ("Prepared latency");
    CHECK (host.settleUntil ([&] { return latency.getText().startsWith ("Using Live"); }));
    CHECK (quality.getScreenX() == qualityX);
    REQUIRE (p.qualityPending());
    CHECK (p.display().pending);
    CHECK (body.statusText() == "Waiting for host to apply Quality");
    CHECK (staple::helpTextOf (algorithm).contains ("Live skips Denoise"));
    p.session().editHistory().undo();
    CHECK (p.requestedQuality() == Quality::live);
    p.session().editHistory().redo();
    CHECK (p.requestedQuality() == Quality::monitor);
    p.setRateAndBufferSizeDetails (48000, 512);
    p.prepareToPlay (48000, 512);
    host.settle (180);
    CHECK (latency.getText() == "21.3 ms");
    CHECK (staple::helpTextOf (algorithm).contains ("Wiener"));
    CHECK (quality.getScreenX() == qualityX);
    CHECK (quality.getScreenBounds().getRight() <= latency.getScreenX());
    CHECK (algorithm.getScreenBounds().getRight() <= quality.getScreenX());
    CHECK (algorithm.getParentComponent()->getExplicitFocusOrder() < quality.getParentComponent()->getExplicitFocusOrder());
    CHECK_FALSE (latency.getWantsKeyboardFocus());
    CHECK_FALSE (latency.hitTest (1, 1));
    auto& view = host.showing<NoiseView>();
    CHECK_FALSE (view.confidence());
    CHECK (view.harmonics() == 0);
    key (host, host.showing<staple::Knob> ("Depth"));
    key (host, expand);
    host.showing<staple::ChoiceChip> ("Hum mode").pick (2);
    host.settle (160);
    CHECK (host.showing<staple::ChoiceChip> ("Algorithm").isEnabled());
    const auto s = p.heldSettings();
    CHECK (s.hum.mode == HumMode::adaptive);
    CHECK (s.denoise.enabled);
    CHECK (host.showing<staple::Knob> ("Amount").isPowerOn());
    CHECK (s.expand.enabled);
    Stream stream;
    stream.play (p, 40000);
    host.settle (180);
    REQUIRE (view.confidence());
    CHECK (*view.confidence() > 0.5);
    CHECK (std::abs (view.fundamentalHz() - 60) < 3);
    CHECK (view.harmonics() == 8);
    CHECK (host.showing<PeakMeter> ("Input dBFS").bars() == 2);
    key (host, live);
    INFO (host.showing<Body>().statusText().toStdString());
    REQUIRE (view.isCapturing());
    stream.play (p, 86400);
    host.settle (180);
    auto data = p.display();
    CAPTURE (int (data.capture.state), int (data.capture.error), data.capture.receivedSamples, data.rejected, data.pending);
    REQUIRE (view.isCapturing());
    host.editor.reset();
    host.editor.reset (p.createEditor());
    host.editor->addToDesktop (0);
    host.editor->setVisible (true);
    host.settle (180);
    CHECK (std::abs (host.showing<Body>().progress() - 0.6) < 1e-6);
    key (host, host.showing<staple::PillButton> ("Cancel"));
    CHECK_FALSE (host.showing<NoiseView>().isCapturing());
    key (host, host.showing<staple::PillButton> ("Learn"));
    stream.play (p, 144000);
    host.settle (180);
    REQUIRE (host.showing<NoiseView>().hasOverlay());
    stream.play (p, 4096);
    auto& amount = host.showing<staple::Knob> ("Amount");
    REQUIRE (host.settleUntil ([&] { return host.showing<NoiseView>().getDescription().contains ("Profile ready"); }));
    CHECK (host.showing<Body>().statusText().isEmpty());
    CHECK (host.showing<NoiseView>().hasOverlay());
    host.showing<staple::ChoiceChip> ("Algorithm").pick (1);
    CHECK (p.heldSettings().denoise.algorithm == Algorithm::subtraction);
    key (host, amount);
    CHECK_FALSE (amount.isPowerOn());
    CHECK (host.showing<Body>().statusText() == "Turn on Denoise at Amount");
    key (host, amount);
    CHECK (amount.isEnabled());
    key (host, host.showing<staple::PillButton> ("Clear Profile"));
    CHECK (amount.isPowerOn());
    CHECK_FALSE (host.showing<NoiseView>().hasOverlay());
    p.session().editHistory().undo();
    REQUIRE (p.display().profile);
    p.session().editHistory().redo();
    CHECK_FALSE (p.display().profile);
    auto& listen = host.showing<staple::IconButton> ("Listen Removed");
    CHECK (staple::helpTextOf (listen).contains ("Mix and Auto Gain"));
    CHECK (listen.getDescription() == staple::helpTextOf (listen));
    const auto listenBounds = listen.getBounds();
    key (host, listen);
    CHECK (listen.getButtonText() == "Stop Listening");
    CHECK (listen.getDescription() == staple::helpTextOf (listen));
    CHECK (listen.getTitle() == "Stop Listening");
    CHECK (staple::helpTextOf (listen).contains ("restore Mix and Auto Gain"));
    CHECK (p.listeningRemoved());
    host.showing<PeakMeter> ("Removed dBFS");
    key (host, listen);
    CHECK_FALSE (p.listeningRemoved());
    CHECK (listen.getButtonText() == "Listen Removed");
    CHECK (listen.getBounds() == listenBounds);
    host.showing<PeakMeter> ("Output dBFS");
    host.showing<staple::ChoiceChip> ("Hum mode").pick (0);
    host.settle (160);
    stream.play (p, 12000);
    host.settle (180);
    CHECK_FALSE (host.showing<NoiseView>().confidence());
    auto& frequency = host.showing<staple::Knob> ("Frequency");
    frequency.grabKeyboardFocus();
    REQUIRE (host.settleUntil ([&] { return frequency.hasKeyboardFocus (false); }));
    for (int digit : { 5, 6, 5 })
    {
        REQUIRE (host.press (juce::KeyPress ('0' + digit)));
        CHECK (std::abs (host.value ("hum_frequency") - 10.f * float (digit)) < 0.01f);
    }
    stream.play (p, 512);
    host.settle (180);
    CHECK_FALSE (p.display().pending);
    CHECK (p.display().settling);
    CHECK (host.showing<Body>().statusText() == "Wait for Hum to settle");
    auto& learn = host.showing<staple::PillButton> ("Learn");
    CHECK_FALSE (learn.isEnabled());
    CHECK (staple::helpTextOf (learn).contains ("Hum"));
    stream.play (p, 24000);
    host.settle (180);
    CHECK_FALSE (p.display().pending);
    CHECK_FALSE (p.display().settling);
    CHECK (learn.isEnabled());
    CHECK (std::abs (host.showing<NoiseView>().fundamentalHz() - 50) < 0.01);
    key (host, host.showing<staple::SectionTab> ("Timing").face());
    for (auto name : { "Attack", "Release" })
        CHECK (host.showing<staple::Knob> (name).getWidth() > 0);
    for (auto name : { "Q", "Hold", "Hysteresis" })
        CHECK (host.showing<staple::ParameterRing> (name).getWidth() > 0);
    REQUIRE (host.press (juce::KeyPress (juce::KeyPress::escapeKey)));
    host.settle (160);
    CHECK_FALSE (host.showing<Controls>().drawerOpen());
}

TEST_CASE ("Hum turns on with the first changed value and Undo restores both the value and power")
{
    Host host;
    auto& p = host.processor;
    p.requestQuality (Quality::live);
    p.prepareToPlay (48000, 512);
    auto& history = p.session().editHistory();
    auto& frequency = host.showing<staple::Knob> ("Frequency");
    auto& depth = host.showing<staple::Knob> ("Depth");
    auto& q = host.showing<staple::ParameterRing> ("Q");
    auto& harmonics = host.showing<staple::ParameterRing> ("Harmonics");
    auto& mode = host.showing<staple::ChoiceChip> ("Hum mode");
    host.settle();
    const auto steps = history.undoSteps();
    CHECK_FALSE (depth.isPowerOn());
    CHECK_FALSE (frequency.commitTypedText ("bad"));
    CHECK_FALSE (harmonics.commitTypedText ("bad"));
    REQUIRE (depth.commitTypedText ("24 dB"));
    mode.pick (0);
    frequency.grabKeyboardFocus();
    REQUIRE (host.settleUntil ([&] { return frequency.hasKeyboardFocus (false); }));
    REQUIRE (host.press (juce::KeyPress ('6')));
    CHECK_FALSE (depth.isPowerOn());
    CHECK (history.undoSteps() == steps);
    auto activate = [&] (const char* id, float next, auto edit) {
        CAPTURE (id);
        const auto saved = host.value (id);
        edit();
        host.settle();
        REQUIRE (depth.isPowerOn());
        CHECK (std::abs (host.value (id) - next) < 0.01f);
        REQUIRE (history.undoSteps() == steps + 1);
        history.undo();
        host.settle();
        CHECK_FALSE (depth.isPowerOn());
        CHECK (std::abs (host.value (id) - saved) < 0.01f);
        history.redo();
        host.settle();
        CHECK (depth.isPowerOn());
        CHECK (std::abs (host.value (id) - next) < 0.01f);
        history.undo();
        host.settle();
    };
    activate ("hum_frequency", 50.f, [&] { REQUIRE (host.press (juce::KeyPress ('5'))); });
    activate ("hum_frequency", 55.f, [&] { REQUIRE (frequency.commitTypedText ("55 Hz")); });
    activate ("hum_depth", 32.f, [&] { REQUIRE (depth.commitTypedText ("32 dB")); });
    activate ("hum_q", 16.f, [&] { REQUIRE (q.commitTypedText ("16")); });
    activate ("hum_harmonics", 10.f, [&] { REQUIRE (harmonics.commitTypedText ("10")); });
    activate ("hum_mode", 2.f, [&] { mode.pick (2); });
    host.set ("hum_frequency", 52.f);
    host.set ("hum_mode", 1.f);
    host.settle();
    CHECK_FALSE (depth.isPowerOn());
    CHECK_FALSE (host.showing<staple::SectionTab> ("Detection").isEnabled());
    CHECK (history.undoSteps() == steps);
    CHECK (p.getLatencySamples() == 0);
}

TEST_CASE ("Hum end stops, rejected units and cancelled ring edits leave a pending Redo intact")
{
    Host host;
    auto& history = host.processor.session().editHistory();
    auto& frequency = host.showing<staple::Knob> ("Frequency");
    auto& depth = host.showing<staple::Knob> ("Depth");
    auto& harmonics = host.showing<staple::ParameterRing> ("Harmonics");
    host.set ("hum_frequency", 100.f);
    host.set ("hum_harmonics", 32.f);
    host.settle();
    REQUIRE_FALSE (depth.isPowerOn());
    const auto steps = history.undoSteps();
    REQUIRE (harmonics.commitTypedText ("12"));
    REQUIRE (depth.isPowerOn());
    history.undo();
    host.settle();
    REQUIRE (history.canRedo());
    REQUIRE_FALSE (depth.isPowerOn());
    const juce::KeyPress up (juce::KeyPress::upKey);
    REQUIRE (frequency.keyPressed (up));
    frequency.keyStateChanged (false);
    REQUIRE (harmonics.keyPressed (up));
    harmonics.keyStateChanged (false);
    REQUIRE (harmonics.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    auto* tip = depth.getKnobTooltip();
    REQUIRE (tip);
    REQUIRE (tip->getEditor());
    tip->getEditor()->setText ("6 Hz");
    tip->getEditor()->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    REQUIRE (tip->getEditor());
    CHECK (tip->getEditor()->getHighlightedText() == "6 Hz");
    tip->getEditor()->setText ("6");
    tip->getEditor()->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    CHECK_FALSE (tip->isEditing());
    CHECK_FALSE (depth.isPowerOn());
    CHECK (host.value ("hum_frequency") == 100.f);
    CHECK (host.value ("hum_harmonics") == 32.f);
    CHECK (history.undoSteps() == steps);
    REQUIRE (history.canRedo());
    history.redo();
    host.settle();
    CHECK (depth.isPowerOn());
    CHECK (host.value ("hum_harmonics") == 12.f);
}

TEST_CASE ("A stationary Hum press does not turn host automation into an edit")
{
    Host host;
    auto& frequency = host.showing<staple::Knob> ("Frequency");
    auto& depth = host.showing<staple::Knob> ("Depth");
    auto& history = host.processor.session().editHistory();
    const auto steps = history.undoSteps();
    const auto centre = frequency.getFaceCentre();
    const auto down = harness::mouseEvent (frequency, centre, juce::ModifierKeys::leftButtonModifier);
    frequency.mouseDown (down);
    host.set ("hum_frequency", 50.f);
    host.settle();
    REQUIRE (frequency.getValue() == 50.);
    frequency.mouseDrag (down);
    frequency.mouseUp (harness::mouseEvent (frequency, centre));
    CHECK_FALSE (depth.isPowerOn());
    CHECK (host.value ("hum_frequency") == 50.f);
    CHECK (history.undoSteps() == steps);

    // A real movement after automation starts from the latest host value.
    frequency.mouseDown (down);
    host.set ("hum_frequency", 70.f);
    host.settle();
    REQUIRE (frequency.getValue() == 70.);
    const auto moved = centre.translated (0.f, -20.f);
    frequency.mouseDrag (down.withNewPosition (moved));
    frequency.mouseUp (harness::mouseEvent (frequency, moved, {}, centre));
    CHECK (depth.isPowerOn());
    CHECK (host.value ("hum_frequency") > 70.f);
    REQUIRE (history.undoSteps() == steps + 1);
    history.undo();
    host.settle();
    CHECK_FALSE (depth.isPowerOn());
    CHECK (host.value ("hum_frequency") == 70.f);
}

TEST_CASE ("Activating Hum during a replacement Learn keeps the existing profile and Undo restores compatibility")
{
    Host host;
    auto& p = host.processor;
    p.prepareToPlay (48000, 512);
    Stream stream;
    REQUIRE (p.learn());
    stream.play (p, 144000);
    REQUIRE (p.display().status == ProfileStatus::ready);
    REQUIRE (p.learn());
    stream.play (p, 512);
    REQUIRE (p.display().capture.state == PluginProcessor::Learner::State::capturing);
    REQUIRE (host.showing<staple::Knob> ("Depth").commitTypedText ("12"));
    stream.play (p, 512);
    CHECK (p.display().capture.state != PluginProcessor::Learner::State::capturing);
    CHECK (p.display().status == ProfileStatus::staleHum);
    CHECK (p.display().profile.has_value());
    p.session().editHistory().undo();
    stream.play (p, 32000);
    CHECK (p.display().status == ProfileStatus::ready);
    CHECK_FALSE (p.display().pending);
    CHECK (p.getLatencySamples() == 1024);
}

TEST_CASE ("Local power preserves values and respects Hum mode and drawer availability")
{
    Host host;
    auto& detection = host.showing<staple::SectionTab> ("Detection");
    auto& timing = host.showing<staple::SectionTab> ("Timing");
    auto& frequency = host.showing<staple::Knob> ("Frequency");
    auto& hum = host.showing<staple::Knob> ("Depth");
    CHECK (hum.spokenValue (hum.getValue()).endsWith ("Hum off"));
    CHECK (frequency.isEnabled());
    CHECK_FALSE (timing.isEnabled());
    CHECK_FALSE (frequency.commitTypedText ("oops"));
    CHECK_FALSE (hum.isPowerOn());
    key (host, hum);
    CHECK (hum.spokenValue (hum.getValue()).endsWith ("Hum on"));
    CHECK (frequency.isEnabled());
    CHECK_FALSE (detection.isEnabled());
    host.showing<staple::ChoiceChip> ("Hum mode").pick (1);
    host.settle (160);
    key (host, detection.face());
    CHECK (host.showing<staple::Knob> ("Gate floor").isEnabled());
    CHECK (host.showing<staple::Knob> ("Hum hysteresis").isEnabled());
    key (host, hum);
    CHECK_FALSE (detection.isOpen());
    host.set ("hum_frequency", 50.0f);
    key (host, host.showing<staple::Knob> ("Threshold"));
    CHECK (timing.isEnabled());
    CHECK (frequency.isEnabled());
    key (host, hum);
    CHECK (frequency.getValue() == 50.0);
    host.showing<staple::ChoiceChip> ("Hum mode").pick (2);
    host.settle (160);
    key (host, detection.face());
    CHECK_FALSE (host.showing<staple::Knob> ("Gate floor").isEnabled());
    CHECK (host.showing<staple::Knob> ("Hum hysteresis").isEnabled());
    CHECK (host.showing<staple::Knob> ("Hum hysteresis").hasKeyboardFocus (false));
    REQUIRE (host.press (juce::KeyPress (juce::KeyPress::escapeKey)));
    REQUIRE (host.settleUntil ([&] { return detection.face().hasKeyboardFocus (false); }));
    key (host, detection.face());
    key (host, timing.face());
    CHECK_FALSE (detection.isOpen());
    CHECK (host.showing<staple::Knob> ("Attack").isEnabled());
    key (host, host.showing<staple::Knob> ("Amount"));
    CHECK_FALSE (host.showing<staple::Knob> ("Amount").isPowerOn());
    CHECK_FALSE (host.showing<staple::Knob> ("Floor").isEnabled());
    CHECK_FALSE (host.showing<staple::Knob> ("Sensitivity").isEnabled());
    auto& algorithm = host.showing<staple::ChoiceChip> ("Algorithm");
    CHECK_FALSE (algorithm.isEnabled());
    CHECK (host.settleUntil ([&] { return staple::helpTextOf (algorithm).contains ("Turn on Denoise"); }));
    CHECK (host.showing<staple::ChoiceChip> ("Quality").isEnabled());
}

TEST_CASE ("The seven main dials keep stage power accessible and edit Harmonics and Range independently")
{
    Host host;
    auto& wheel = host.showing<staple::Wheel> ("Amount");
    CHECK (wheel.faceCaption().isEmpty());
    CHECK (wheel.knob().isPowerOn());
    CHECK (host.value ("denoise_amount") == 50.f);
    REQUIRE (wheel.knob().commitTypedText ("62"));
    CHECK (host.value ("denoise_amount") == 62.f);
    CHECK_FALSE (host.processor.display().profile);
    for (auto name : { "Depth", "Amount", "Threshold" })
    {
        auto& dial = host.showing<staple::Knob> (name);
        CHECK (dial.isEnabled());
        CHECK (dial.hasPowerToggle());
    }
    host.set ("denoise_enabled", 0);
    REQUIRE (host.settleUntil ([&] { return ! wheel.knob().isPowerOn(); }));
    key (host, wheel.knob());
    CHECK (wheel.knob().isPowerOn());
    CHECK (host.value ("denoise_amount") == 62.f);
    int previous = -1;
    for (auto name : { "Frequency", "Depth", "Sensitivity", "Amount", "Floor", "Threshold", "Ratio" })
    {
        const auto bounds = host.inEditor (host.showing<staple::Knob> (name));
        CHECK (bounds.getX() > previous);
        previous = bounds.getRight();
    }
    auto& harmonics = host.showing<staple::ParameterRing> ("Harmonics");
    auto& range = host.showing<staple::ParameterRing> ("Range");
    CHECK (harmonics.isEnabled());
    CHECK_FALSE (range.isEnabled());
    key (host, host.showing<staple::Knob> ("Depth"));
    key (host, host.showing<staple::Knob> ("Threshold"));
    const float depth = host.value ("hum_depth");
    const float ratio = host.value ("expand_ratio");
    REQUIRE (harmonics.commitTypedText ("12"));
    REQUIRE (range.commitTypedText ("16"));
    CHECK (host.value ("hum_harmonics") == 12.0f);
    CHECK (host.value ("expand_range") == 16.0f);
    CHECK (host.value ("hum_depth") == depth);
    CHECK (host.value ("expand_ratio") == ratio);
    auto& ratioDial = host.showing<staple::Knob> ("Ratio");
    CHECK_FALSE (ratioDial.commitTypedText ("3 dB"));
    CHECK_FALSE (ratioDial.commitTypedText ("inf"));
    CHECK (host.value ("expand_ratio") == ratio);
    REQUIRE (ratioDial.commitTypedText ("3:1"));
    CHECK (host.value ("expand_ratio") == 3.0f);
    CHECK (host.value ("expand_range") == 16.0f);
}

TEST_CASE ("Profile workflow keeps controls inside the editor at every offered scale")
{
    Host host;
    auto& editor = dynamic_cast<PluginEditor&> (*host.editor);
    key (host, host.showing<staple::Knob> ("Threshold"));
    key (host, host.showing<staple::SectionTab> ("Timing").face());
    for (int percent : uiScale::percents)
    for (auto size : { juce::Point<int> { 960, 600 }, juce::Point<int> { 2560, 1600 } })
    {
        CAPTURE (percent, size.x, size.y);
        host.processor.session().pickUiScale (percent);
        host.processor.session().setEditorSize (size);
        editor.applyUiScale();
        host.settle();
        auto plot = host.inEditor (host.showing<NoiseView>());
        REQUIRE (plot.getHeight() >= 90);
        const auto boundsOf = [&host] (const char* name) { return host.inEditor (host.showing<staple::Knob> (name)); };
        CHECK (host.inEditor (host.showing<PeakMeter> ("Input dBFS")).getRight() <= plot.getX());
        CHECK (host.inEditor (host.showing<PeakMeter> ("Output dBFS")).getX() >= plot.getRight());
        CHECK (boundsOf ("Release").getRight() <= plot.getRight());
        CHECK (boundsOf ("Attack").getRight() <= boundsOf ("Release").getX());
        CHECK (boundsOf ("Attack").getBottom() < boundsOf ("Amount").getY());
        for (auto* dial : host.findAll<staple::Knob>())
        {
            if (! dial->isShowing()) continue;
            auto bounds = host.inEditor (*dial);
            CHECK_FALSE (dial->getTitle().isEmpty());
            CHECK (editor.getLocalBounds().contains (bounds));
            if (! dial->findParentComponentOfClass<staple::SlideOutPanel>()) CHECK_FALSE (bounds.intersects (plot));
        }
        for (auto* button : host.findAll<staple::PillButton>())
            if (button->isShowing())
                CHECK (editor.getLocalBounds().contains (host.inEditor (*button)));
    }
}

TEST_CASE ("Profile workflow renders prepared Monitor and real capture progress", "[.screens]")
{
    Host host;
    Stream stream;
    auto& p = host.processor;
    for (auto id : { "hum_enabled", "denoise_enabled", "expand_enabled" })
        host.set (id, 1);
    host.set ("hum_mode", 2);
    host.set ("denoise_amount", 65);
    host.set ("denoise_sensitivity", 2);
    p.requestQuality (Quality::monitor);
    p.setRateAndBufferSizeDetails (48000, 512);
    p.prepareToPlay (48000, 512);
    host.fixTickSeconds (1.0 / 60);
    auto& body = host.showing<Body>();
    auto& view = host.showing<NoiseView>();
    stream.play (p, 32000);
    body.tick (1.0 / 60);
    REQUIRE (p.learn());
    for (int i = 0; i < 180; ++i)
    {
        stream.play (p, 800);
        body.tick (1.0 / 60);
    }
    REQUIRE (p.display().status == ProfileStatus::ready);
    for (int i = 0; i < 20; ++i)
    {
        stream.play (p, 800, 0.023f, true);
        body.tick (1.0 / 60);
    }
    host.settle (120);
    CHECK (view.hasOverlay());
    CHECK_FALSE (view.isCapturing());
    CHECK (body.statusText().isEmpty());
    harness::writeSnapshot (*host.editor, "profile-ready");
    REQUIRE (p.learn());
    for (int i = 0; i < 108; ++i)
    {
        stream.play (p, 800);
        body.tick (1.0 / 60);
    }
    host.settle (120);
    CHECK (view.isCapturing());
    CHECK (std::abs (body.progress() - 0.6) < 1e-6);
    CHECK (p.display().capture.receivedSamples == 86400);
    harness::writeSnapshot (*host.editor, "learning");
    key (host, host.showing<staple::SectionTab> ("Timing").face());
    auto& editor = dynamic_cast<PluginEditor&> (*host.editor);
    for (int scale : { 75, 200 })
    {
        p.session().pickUiScale (scale);
        p.session().setEditorSize (scale == 75 ? juce::Point<int> (960, 600) : juce::Point<int> (1200, 760));
        editor.applyUiScale();
        host.settle (100);
        harness::writeSnapshot (*host.editor, scale == 75 ? "compact" : "expanded", {}, 1);
    }
}
}

TEST_CASE ("Profile workflow handles concurrent display, recording and clear without callback allocation")
{
    juce::ScopedJuceInitialiser_GUI gui;
    host::TemporaryProcessor p;
    p.requestQuality (Quality::monitor);
    p.prepareToPlay (48000, 256);
    REQUIRE (p.learn());
    std::atomic<bool> started { false }, restarted { false }, done { false };
    std::size_t allocations = 0;
    std::thread render ([&] {
        juce::AudioBuffer<float> data (2, 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < 1800; ++i)
        {
            // Let the display thread clear and restart capture before rendering can finish,
            // even if the scheduler gives this thread the entire first time slice.
            if (i == 1) started = true;
            if (i == 900)
                while (! restarted) std::this_thread::yield();
            data.clear();
            data.setSample (0, 0, 0.125f);
            plugkit::test::AllocationGuard guard;
            p.processBlock (data, midi);
            allocations += guard.allocations();
        }
        done = true;
    });
    while (! started) std::this_thread::yield();
    int reads = 0;
    bool valid = true;
    while (! done)
    {
        auto frame = p.display();
        valid &= frame.capture.receivedSamples <= frame.capture.requiredSamples;
        if (++reads == 5) p.clear();
        if (reads == 10)
        {
            p.learn();
            restarted = true;
        }
        std::this_thread::yield();
    }
    render.join();
    CHECK (valid);
    CHECK (reads >= 10);
    CHECK (allocations == 0);
    p.clear();
    CHECK_FALSE (p.display().profile);
}

TEST_CASE ("Profile workflow text and signal colours remain legible against the editor surface")
{
    using namespace staple::tokens::colour;
    auto luminance = [] (juce::Colour c) {
        auto linear = [] (double x) { return x <= 0.04045 ? x / 12.92 : std::pow ((x + 0.055) / 1.055, 2.4); };
        return 0.2126 * linear (c.getFloatRed()) + 0.7152 * linear (c.getFloatGreen()) + 0.0722 * linear (c.getFloatBlue());
    };
    for (auto ink : { text1, text2, text3, anSc, curveMain })
    {
        const auto contrast = (luminance (bg0.overlaidWith (ink)) + 0.05) / (luminance (bg0) + 0.05);
        CAPTURE (ink.toString().toStdString(), contrast);
        CHECK (contrast >= 4.5);
    }
}
