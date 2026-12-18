#include "PluginEditor.h"

#include "Parameters.h"
#include "Body.h"
#include "plugkit/ui/ValueText.h"
#include "plugkit/ui/staple/Fonts.h"

#include "plugkit/ui/staple/Help.h"

#include <limits>

namespace noise1
{

namespace
{
plugkit::ui::PluginFooter::Config footerConfig (PluginProcessor& p)
{
    plugkit::ui::PluginFooter::Config config;
    config.outputGainId = parameters::outputGainId;
    config.read = [&p] {
        const auto settings = p.heldSettings();
        return plugkit::ui::PluginFooter::Reading { settings.outputGainDb, settings.globalBypass };
    };
    config.outputSilentDb = -std::numeric_limits<double>::infinity();
    return config;
}

staple::ChoiceChip::Config qualityConfig (PluginProcessor& p)
{
    staple::ChoiceChip::Config config;
    config.shown = [&p] { return int (p.requestedQuality()); };
    config.choose = [&p] (int i) {
        if (p.requestedQuality() == Quality (i))
            return;
        auto& history = p.session().editHistory();
        history.beginTransaction();
        p.requestQuality (Quality (i));
        history.endTransaction();
    };
    return config;
}
} // namespace

Footer::Footer (PluginProcessor& p)
    : PluginFooter (p, p.parameterState(), p.session(), footerConfig (p)), owner (p),
      quality (qualityNames, p.session().editHistory(), "Quality", qualityConfig (p))
{
    latency.setFont (staple::labelFont());
    latency.setColour (juce::Label::textColourId, staple::tokens::colour::text2);
    latency.setTitle ("Prepared latency");
    staple::setHelp (quality.chip(), "Live has no delay. Monitor and Studio enable Learn. Changes apply when the host prepares audio.", "Quality");
    addLeft (quality);
    addLeft (latency, [] { return 245; });
    mix.makeDraggable ("Mix", "Drag or use arrows to balance dry and processed sound. Double-click for 100%.");
    attachment = std::make_unique<juce::SliderParameterAttachment> (*p.parameterState().getParameter ("mix"), mix.setting());
    addRight (mix, [] { return 105; });
    refresh();
}

bool Footer::tickItems (const Reading&)
{
    using namespace plugkit::ui;
    const auto active = owner.preparedQuality();
    const auto& names = qualityNames.choices;
    auto text = owner.preparedRate() > 0 ? valueText::time (1000.0 * owner.getLatencySamples() / owner.preparedRate(), { 1, 1 })
                                           : juce::String ("Awaiting prepare");
    if (owner.qualityPending())
        text = names[int (active)] + " " + text + "  /  " + names[int (owner.requestedQuality())] + " pending";
    latency.setText (text, juce::dontSendNotification);
    mix.setButtonText ("Mix    " + valueText::percent (owner.heldSettings().mix * 100));
    mix.setNotApplied (owner.listeningRemoved() || owner.heldSettings().globalBypass);
    return false;
}

PluginEditor::PluginEditor (PluginProcessor& p)
    : EditorShell (p, p.session(), { "noise1", parameters::globalBypassId }), owner (p), bodyComponent (std::make_unique<Body> (p)), footerComponent (p)
{
    bodyComponent->setName ("Body");
    content().addAndMakeVisible (*bodyComponent);
    bodyComponent->setExplicitFocusOrder (firstFocusOrder);
    footerComponent.uiScaleMenu().onPicked = [this] (int) { applyUiScale(); };
    open (footerComponent);
    // KeyboardControl adopts enabled controls during open. Apply Live and
    // profile restrictions after adoption so later enabling retains key access.
    bodyComponent->tick (0);
    bodyComponent->resized();
}

PluginEditor::~PluginEditor() { owner.setListenRemoved (false); }

juce::Component& PluginEditor::body() { return *bodyComponent; }

void PluginEditor::layOutBody (juce::Rectangle<int> area)
{
    bodyComponent->setBounds (area);
}

} // namespace noise1
