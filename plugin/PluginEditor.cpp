#include "PluginEditor.h"

#include "Parameters.h"
#include "Body.h"
#include "plugkit/ui/ValueText.h"
#include "plugkit/ui/staple/Fonts.h"

#include "plugkit/ui/staple/Help.h"


namespace noise1
{

namespace
{
plugkit::ui::PluginFooter::Config footerConfig (PluginProcessor& p)
{
    return plugkit::ui::PluginFooter::Config::standardOutput (p.parameterState(), parameters::globalBypassId, {}, [&p] { return p.autoGainDb(); });
}

const juce::StringArray qualityNames { "Live", "Monitor", "Studio" };
constexpr auto qualityHelp = "Live has no delay. Monitor and Studio enable Learn. Changes apply when the host prepares audio.";
} // namespace

Footer::Footer (PluginProcessor& p)
    : PluginFooter (p, p.parameterState(), p.session(), footerConfig (p)), owner (p),
      quality ("Quality", qualityNames, [&p] { return int (p.requestedQuality()); }, [&p] (int i) {
          // An open menu can outlive the start of a capture. Re-preparing
          // for a new Quality cancels that recording.
          if (p.learnInProgress() || p.requestedQuality() == Quality (i))
              return;
          auto& history = p.session().editHistory();
          history.beginTransaction();
          p.requestQuality (Quality (i));
          history.endTransaction();
      }, &p.session().editHistory()),
      algorithm (*p.parameterState().getParameter ("denoise_algorithm"), p.session().editHistory(), "Algorithm",
                 { .available = [&p] { return p.heldSettings().denoise.enabled; } })
{
    latency.setFont (staple::font (staple::tokens::size::fs3));
    latency.setColour (juce::Label::textColourId, staple::tokens::colour::text2);
    latency.setInterceptsMouseClicks (false, false);
    latency.setTitle ("Prepared latency");
    latency.setJustificationType (juce::Justification::centredLeft);
    quality.chip().getProperties().set ("plugkitLiveHelp", true);
    staple::setHelp (quality.chip(), qualityHelp, "Quality");
    addRight (algorithm);
    addRight (quality);
    // Keep Quality under the pointer while the host prepares the requested mode.
    const int reserved = staple::textWidth (latency.getFont(), "Using Monitor 99.9 ms");
    addRight (latency, [this, reserved] { return std::max (reserved, staple::textWidth (latency.getFont(), latency.getText())) + 12; });
    algorithm.chip().getProperties().set ("plugkitLiveHelp", true);
    refresh();
}

bool Footer::tickItems (const Reading&)
{
    using namespace plugkit::ui;
    const bool recording = owner.learnInProgress();
    if (quality.isEnabled() == recording)
    {
        quality.setEnabled (! recording);
        staple::setHelp (quality.chip(), recording ? "Wait for Learn to finish or press Cancel before changing Quality." : qualityHelp, "Quality");
    }
    // The host may defer a Quality request. Explain the path actually running.
    const auto active = owner.preparedQuality();
    const auto* help = ! algorithm.chip().isEnabled() ? "Turn on Denoise at Amount to choose an algorithm."
                     : active == Quality::live ? "Live skips Denoise. This choice applies with a learned profile in Monitor or Studio."
                                               : "Choose Wiener filtering or spectral subtraction. A compatible noise profile is required.";
    if (staple::helpTextOf (algorithm.chip()) != help)
        staple::setHelp (algorithm.chip(), help, "Algorithm");
    auto text = owner.preparedRate() > 0 ? valueText::time (1000.0 * owner.getLatencySamples() / owner.preparedRate(), { 1, 1 })
                                           : juce::String ("Awaiting prepare");
    if (owner.qualityPending() && owner.preparedRate() > 0)
        text = "Using " + qualityNames[int (active)] + " " + text;
    if (latency.getText() == text) return false;
    latency.setText (text, juce::dontSendNotification);
    return true;
}

PluginEditor::PluginEditor (PluginProcessor& p)
    : EditorShell (p, p.session(), { "noise1", parameters::globalBypassId }), owner (p), bodyComponent (std::make_unique<Body> (p)), footerComponent (p)
{
    bodyComponent->setName ("Body");
    open (*bodyComponent, footerComponent);
    staple::setHelp (header().presetBrowser(),
                     "Type to search. Factory presets keep your profile. User presets replace it, even with an empty profile.", "Presets");
    // KeyboardControl adopts enabled controls during open. Apply Live and
    // profile restrictions after adoption so later enabling retains key access.
    bodyComponent->tick (0);
    bodyComponent->resized();
}

PluginEditor::~PluginEditor() { owner.setListenRemoved (false); }

juce::Component& PluginEditor::body() { return *bodyComponent; }

} // namespace noise1
