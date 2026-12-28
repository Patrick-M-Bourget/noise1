#include "Body.h"
#include "Parameters.h"
#include "PluginEditor.h"
#include "TemporaryProcessor.h"
#include "plugkit/test/EditorHarness.h"
#include "plugkit/ui/HeaderBar.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using Editor = harness::OpenEditor<host::TemporaryProcessor>;

TEST_CASE ("The editor opens with the product's header, on stereo and on mono")
{
    Editor host;
    const auto channels = GENERATE (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono());
    CAPTURE (channels.getDescription());
    host.editor.reset();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (channels);
    layout.outputBuses.add (channels);
    REQUIRE (host.processor.setBusesLayout (layout));
    host.processor.prepareToPlay (48000.0, 512);
    host.editor.reset (host.processor.createEditor());
    host.editor->addToDesktop (0);
    host.editor->setVisible (true);

    REQUIRE (dynamic_cast<noise1::PluginEditor*> (host.editor.get()) != nullptr);
    auto* header = harness::findChild<plugkit::ui::HeaderBar> (*host.editor);
    REQUIRE (header != nullptr);
    CHECK (header->wordmark() == "noise1");
    for (const auto* title : { "Presets", "A/B Compare", "Undo", "Redo" })
    {
        CAPTURE (title);
        host.showing<juce::Component> (title);
    }
}

TEST_CASE ("The Output readout reads Output Gain, and greys out under Global Bypass")
{
    Editor host;
    auto& editor = dynamic_cast<noise1::PluginEditor&> (*host.editor);
    auto& output = editor.footer().outputReadout();
    CHECK (output.getButtonText() == plugkit::ui::outputReadoutText (0.0));

    host.set (noise1::parameters::outputGainId, -6.0f);
    host.settleUntil ([&] { return output.getButtonText() == plugkit::ui::outputReadoutText (-6.0); });
    CHECK (output.getButtonText() == plugkit::ui::outputReadoutText (-6.0));
    CHECK_FALSE (output.isNotApplied());

    host.set (noise1::parameters::globalBypassId, 1.0f);
    host.settleUntil ([&] { return output.isNotApplied(); });
    CHECK (output.isNotApplied());
}

TEST_CASE ("The header ends with Global Bypass, fixed in both states")
{
    Editor host;
    auto& editor = dynamic_cast<noise1::PluginEditor&> (*host.editor);
    auto& bypass = editor.header().globalBypass();
    const auto right = editor.header().getWidth() - 6;
    CHECK (bypass.isShowing());
    CHECK (bypass.button().getTitle() == "Global Bypass");
    CHECK (editor.header().isParentOf (&bypass));
    CHECK (bypass.getRight() == right);
    CHECK_FALSE (bypass.isBypassed());

    host.set (noise1::parameters::globalBypassId, 1.0f);
    host.settleUntil ([&] { return bypass.isBypassed(); });
    CHECK (bypass.button().getToggleState());
    CHECK (host.showing<noise1::Body>().statusText().isEmpty());
    CHECK (bypass.getWidth() == bypass.buttonSize);
    CHECK (bypass.getRight() == right);
}

TEST_CASE ("Cmd-B toggles Global Bypass, as one undo step")
{
    Editor host;
    auto& editor = dynamic_cast<noise1::PluginEditor&> (*host.editor);
    const int steps = host.processor.session().editHistory().undoSteps();
    CHECK (editor.keyPressed (juce::KeyPress ('b', juce::ModifierKeys::commandModifier, 0)));
    CHECK (host.value (noise1::parameters::globalBypassId) == 1.0f);
    CHECK (host.processor.session().editHistory().undoSteps() == steps + 1);
    CHECK (editor.keyPressed (juce::KeyPress ('b', juce::ModifierKeys::commandModifier, 0)));
    CHECK (host.value (noise1::parameters::globalBypassId) == 0.0f);
}

TEST_CASE ("The noise1 editor opens at its default size", "[.screens]")
{
    Editor host;
    REQUIRE (host.editor->getWidth() > 0);
    REQUIRE (host.editor->getHeight() > 0);
    harness::writeSnapshot (*host.editor, "editor");
}

TEST_CASE ("Noise controls stay centred when moving between scaled, half-pixel and native layouts")
{
    Editor host;
    auto& body = host.showing<noise1::Body>();
    auto& controls = host.showing<noise1::Controls>();
    for (const int width : { 1172, 930, 1173, 1172 })
    {
        CAPTURE (width);
        body.setSize (width, 580);
        const auto centre = body.getLocalPoint (&controls, controls.getLocalBounds().toFloat().getCentre());
        CHECK (std::abs (centre.x - 0.5f * float (width)) < 0.001f);
        const auto bottom = body.getLocalPoint (&controls, controls.getLocalBounds().toFloat().getBottomLeft());
        CHECK (std::abs (bottom.y - float (body.getHeight() - 3)) < 0.001f);
        CHECK (controls.isTransformed() == (width != 1172));
    }
}
