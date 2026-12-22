#pragma once

#include "PluginProcessor.h"
#include "plugkit/ui/staple/controls/ChoiceChip.h"
#include "plugkit/ui/staple/controls/SectionTab.h"
#include "plugkit/ui/staple/controls/SlideOutPanel.h"
#include "plugkit/ui/staple/controls/ParameterRing.h"
#include "plugkit/ui/NoiseView.h"
#include "plugkit/ui/PeakMeter.h"
#include "plugkit/ui/MeterLabel.h"
#include "plugkit/ui/staple/controls/ControlSlab.h"
#include "plugkit/ui/staple/controls/IconButton.h"
#include "plugkit/ui/staple/controls/LabelledKnob.h"
#include "plugkit/ui/staple/controls/PillButton.h"


namespace noise1
{
// Three stages share a fixed strip. Only the selected stage opens a card over the plot.
class Controls final : public juce::Component
{
public:
    explicit Controls (PluginProcessor&);
    bool keyPressed (const juce::KeyPress&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool drawerOpen() const { return detection.isOpen() || timing.isOpen(); }
    static constexpr int stripHeight = 218, cardSpace = 140;
    void update (const PluginProcessor::Display&);
    std::function<void()> relayout;

private:
    juce::RangedAudioParameter& frequency;
    staple::ControlSlab slab;
    juce::RangedAudioParameter& modeParameter;
    staple::ChoiceChip mode;
    std::array<std::unique_ptr<staple::IconButton>, 3> power;
    std::array<std::unique_ptr<juce::ButtonParameterAttachment>, 3> switches;
    std::vector<std::unique_ptr<staple::LabelledKnob>> knobs;
    std::unique_ptr<staple::ParameterRing> q, hysteresis, hold;
    std::unique_ptr<staple::SlideOutPanel> detectorCard, timingCard;
    staple::SectionTab detection { "Detection" }, timing { "Timing" };
    // Keep both cards inside the graph, clear of the meter columns at the smallest editor width.
    juce::Rectangle<int> drawerBounds() const { return getLocalBounds().reduced (76, 0); }
    void refreshAvailability();
    bool profileActive = false;
};

class Body final : public juce::Component, private plugkit::ui::EditorTick::Client,
                   private plugkit::ui::LevelHistorySource<PluginProcessor::Peaks>
{
public:
    explicit Body (PluginProcessor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void tick (double seconds) override;
    double progress() const;
    juce::String statusText() const;

private:
    using Peaks = PluginProcessor::Peaks;
    int readLevels (Peaks* data, int n) override { return owner.peaks.pop (data, n); }
    int levelHistoryCapacity() const override { return owner.peaks.capacity(); }
    void skipLevels() override { owner.peaks.skip(); }
    void makeMeters (int channels);
    PluginProcessor& owner;
    plugkit::ui::LevelHistory<Peaks> history;
    std::unique_ptr<plugkit::ui::PeakMeter> input, output;
    plugkit::ui::MeterLabel inputLabel { "In" }, outputLabel { "Out" };
    plugkit::ui::NoiseView view;
    staple::PillButton learn { "Learn" }, clear { "Clear Profile" }, listen { "Listen Removed" };
    Controls controls;
    PluginProcessor::Display state;
    bool capturing() const;
};
} // namespace noise1
