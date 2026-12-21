#pragma once

#include "PluginProcessor.h"
#include "plugkit/ui/FooterAdvanced.h"
#include "plugkit/ui/NoiseView.h"
#include "plugkit/ui/PeakMeter.h"
#include "plugkit/ui/MeterLabel.h"
#include "plugkit/ui/staple/controls/ControlSlab.h"
#include "plugkit/ui/staple/controls/IconButton.h"
#include "plugkit/ui/staple/controls/LabelledKnob.h"
#include "plugkit/ui/staple/controls/PillButton.h"
#include "plugkit/ui/staple/controls/SegmentedSwitch.h"

namespace noise1
{
// All three groups grow together when Advanced is open. Keep the centre
// controls and their captions aligned at the reference size and below.
class Controls final : public juce::Component
{
public:
    explicit Controls (PluginProcessor&);
    bool keyPressed (const juce::KeyPress&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    int height (int available) const { return advanced.isOpen() ? (available < 500 ? 280 : 326) : 218; }
    void update (const PluginProcessor::Display&);
    std::function<void()> relayout;

private:
    juce::RangedAudioParameter& frequency;
    staple::ControlSlab slab;
    staple::SegmentedSwitch mode, algorithm;
    plugkit::ui::FooterAdvanced advanced;
    std::array<std::unique_ptr<staple::IconButton>, 3> power;
    std::array<std::unique_ptr<juce::ButtonParameterAttachment>, 3> switches;
    std::vector<std::unique_ptr<staple::LabelledKnob>> knobs;
    void refreshAvailability();
    bool waiting = false, profileActive = false;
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
    staple::PillButton learn { "Learn" }, clear { "Clear" }, listen { "Listen Removed" };
    Controls controls;
    PluginProcessor::Display state;
    bool capturing() const;
};
} // namespace noise1
