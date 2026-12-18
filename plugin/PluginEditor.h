#pragma once

#include "PluginProcessor.h"
#include "plugkit/ui/EditorShell.h"
#include "plugkit/ui/PluginFooter.h"
#include "plugkit/ui/FooterSelector.h"
#include "plugkit/ui/FooterReadout.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace noise1
{

// The ordinary Output and UI Scale items stay in PluginFooter.
class Footer final : public plugkit::ui::PluginFooter
{
public:
    explicit Footer (PluginProcessor& processor);
    bool tickItems (const Reading&) override;

private:
    PluginProcessor& owner;
    juce::Label latency;
    // Provide the selector's choice names only. Quality lives in session state, outside host automation.
    juce::AudioParameterChoice qualityNames { juce::ParameterID { "quality", 1 }, "Quality", { "Live", "Monitor", "Studio" }, 0 };
    plugkit::ui::FooterSelector quality;
    plugkit::ui::FooterReadout mix { "Mix", "Mix", "Dry and processed balance" };
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

class Body;
class PluginEditor final : public plugkit::ui::EditorShell
{
public:
    explicit PluginEditor (PluginProcessor& processor);
    ~PluginEditor() override;

    // The body's area: what the plugin's own controls fill.
    juce::Component& body();
    Footer& footer() { return footerComponent; }

protected:
    void layOutBody (juce::Rectangle<int> area) override;

private:
    PluginProcessor& owner;
    std::unique_ptr<Body> bodyComponent;
    Footer footerComponent;
};

} // namespace noise1
