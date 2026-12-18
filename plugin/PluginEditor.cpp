#include "PluginEditor.h"

#include "Parameters.h"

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
} // namespace

Footer::Footer (PluginProcessor& p) : PluginFooter (p, p.parameterState(), p.session(), footerConfig (p)) {}

PluginEditor::PluginEditor (PluginProcessor& p)
    : EditorShell (p, p.session(), { "noise1", parameters::globalBypassId }), owner (p), footerComponent (p)
{
    bodyComponent.setName ("Body");
    content().addAndMakeVisible (bodyComponent);
    bodyComponent.setExplicitFocusOrder (firstFocusOrder);
    footerComponent.uiScaleMenu().onPicked = [this] (int) { applyUiScale(); };
    open (footerComponent);
}

PluginEditor::~PluginEditor() { owner.setListenRemoved (false); }

void PluginEditor::layOutBody (juce::Rectangle<int> area)
{
    bodyComponent.setBounds (area);
}

} // namespace noise1
