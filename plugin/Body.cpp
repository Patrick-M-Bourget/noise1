#include "Body.h"

#include "plugkit/ui/ValueText.h"
#include "plugkit/ui/staple/Fonts.h"
#include "plugkit/ui/staple/Help.h"
#include "plugkit/ui/staple/controls/ParseValue.h"

namespace noise1
{
using namespace plugkit::ui;
using namespace staple::tokens::colour;
using namespace juce;
using Learner = PluginProcessor::Learner;
namespace refined = staple::tokens::knob::refined;

Controls::Controls (PluginProcessor& p)
    : amount (*p.parameterState().getParameter ("denoise_amount"), "Amount", refined::wheelCompact,
              [] (double x) { return valueText::percent (x); }, "Click power or press Space to toggle Denoise. Drag Amount or press F2 to set the blend. Learn a profile to hear it."),
      modeParameter (*p.parameterState().getParameter ("hum_mode")),
      mode (modeParameter, p.session().editHistory(), { .choose = [this, &p] (int choice) {
          if (choice == staple::choiceOf (modeParameter)) return;
          auto* enabled = p.parameterState().getParameter ("hum_enabled");
          const NewValue value { &modeParameter, modeParameter.convertTo0to1 (static_cast<float> (choice)) };
          auto& history = p.session().editHistory();
          if (enabled->getValue() < 0.5f)
              history.setAsOneEdit ({ value, { enabled, 1.f } });
          else
              history.setAsOneEdit ({ value });
      } })
{
    addAndMakeVisible (strip);
    amount.setLook (staple::Knob::Look::refined);
    addAndMakeVisible (amount);
    setInterceptsMouseClicks (false, true);
    addAndMakeVisible (mode);
    staple::setHelp (mode, "Changing mode turns on Hum. Static uses fixed notches, Gated checks each harmonic and Adaptive tracks drift.");

    auto add = [&] (Dial index, const char* id, const char* help, staple::LabelledKnob::Reading format, const char* caption = nullptr) {
        auto& param = *p.parameterState().getParameter (id);
        const float size = index >= gateFloor ? 46.f : index == sensitivity || index == floorDial ? refined::medium : refined::small;
        auto& knob = knobs[index];
        knob = std::make_unique<staple::LabelledKnob> (param, caption ? String (caption) : param.getName (40), size, format, help);
        knob->setLook (staple::Knob::Look::refined);
        knob->knob().setNumericFace (format);
        addAndMakeVisible (*knob);
    };
    auto db = [] (double x) { return valueText::signedDb (x, { 0, true, false, false }); };
    auto ms = [] (double x) { return valueText::time (x); };
    add (fundamental, "hum_frequency", "Tuning turns on Hum. Press 5 for 50 Hz or 6 for 60 Hz. The ring sets Q.", [] (double x) { return valueText::frequency (x); });
    add (depth, "hum_depth", "Drag to turn on Hum and set notch depth. Click the face or press Space to toggle. The ring sets Harmonics.", db);
    add (sensitivity, "denoise_sensitivity", "Raise or lower the measured noise level.", [] (double x) { return valueText::signedDb (x); });
    add (floorDial, "denoise_floor", "Residual depth below the measured profile.", db);
    add (ratio, "expand_ratio", "Expansion below threshold. The outer ring limits the reduction in dB.", valueText::ratio);
    add (threshold, "expand_threshold", "Click the face or press Space to toggle Expand. Drag or press F2 for Threshold. The ring sets Hysteresis.", db);
    add (gateFloor, "hum_gate_floor", "Detection threshold in Gated mode.", db);
    add (humMargin, "hum_hysteresis", "Detection margin in Gated and Adaptive modes.", [] (double x) { return valueText::signedDb (x, { 1, true, false, false }); }, "Hysteresis");
    add (attack, "expand_attack", "Time to open on a louder signal.", ms);
    add (release, "expand_release", "Time to return to expansion. The ring sets Hold.", ms);
    auto ring = [&] (Dial index, const char* id, const char* help) {
        auto& knob = *knobs[index];
        auto r = std::make_unique<staple::ParameterRing> (knob.knob(), *p.parameterState().getParameter (id));
        r->setStyle (staple::ParameterRing::Style::hairline);
        staple::setHelp (*r, help);
        if (index != release) knob.addAndMakeVisible (*r);
        return r;
    };
    q = ring (fundamental, "hum_q", "Adjust Q to turn on Hum. Higher Q narrows each notch.");
    harmonics = ring (depth, "hum_harmonics", "Set the number of notches including the fundamental. Changing it turns on Hum.");
    hysteresis = ring (threshold, "expand_hysteresis", "Difference between opening and closing thresholds.");
    range = ring (ratio, "expand_range", "Maximum attenuation from expansion.");
    hold = ring (release, "expand_hold", "Time to remain open before release.");
    detectorCard = std::make_unique<staple::SlideOutPanel> (*knobs[gateFloor], *knobs[humMargin]);
    timingCard = std::make_unique<staple::SlideOutPanel> (*knobs[attack], *knobs[release]);
    timingCard->addSecondRing (*hold);
    auto attach = [this] (staple::SectionTab& tab, staple::SectionTab& other, staple::SlideOutPanel& card, const char* help) {
        addChildComponent (card);
        addAndMakeVisible (tab);
        tab.setOpener ([this, &other] (bool opening) {
            if (opening) other.setOpen (false);
            if (relayout) relayout();
        });
        tab.setCard (card, tab, [this] { return drawerBounds(); });
        for (auto* button : { &tab.face(), static_cast<Button*> (tab.openButton()) })
            staple::setHelp (*button, help, tab.getName());
    };
    attach (detection, timing, *detectorCard, "Gated uses Gate floor and Hum hysteresis. Adaptive uses Hum hysteresis.");
    attach (timing, detection, *timingCard, "Adjust Attack, Release and the Hold ring.");
    auto powerOnDial = [&] (Dial index, const char* id) {
        auto& parameter = *p.parameterState().getParameter (id);
        auto& dial = *knobs[index];
        dial.knob().spokenValue = [&dial, stage = parameter.getName (64)] (double) {
            return dial.valueText() + ", " + stage + (dial.knob().isPowerOn() ? " on" : " off");
        };
        return staple::attachPowerToggle (dial.knob(), parameter);
    };
    humPower = powerOnDial (depth, "hum_enabled");
    auto& hz = knobs[fundamental]->knob();
    auto& attenuation = knobs[depth]->knob();
    staple::useUnitEntry (knobs[ratio]->knob(), ":1");
    staple::useUnitEntry (hz, "Hz");
    staple::useUnitEntry (attenuation, "dB");
    staple::useUnitEntry (*q, {});
    staple::useUnitEntry (*harmonics, {});
    humPower->activateOnEdit (hz);
    humPower->activateOnEdit (attenuation);
    humPower->activateOnEdit (*q);
    humPower->activateOnEdit (*harmonics);
    denoisePower = staple::attachPowerToggle (amount.knob(), *p.parameterState().getParameter ("denoise_enabled"));
    expandPower = powerOnDial (threshold, "expand_enabled");
}

bool Controls::keyPressed (const KeyPress& key)
{
    const int code = key.getKeyCode();
    if ((code != '5' && code != '6') || key.getModifiers().isAnyModifierKeyDown()
        || ! knobs.front()->isEnabled() || ! knobs.front()->knob().hasKeyboardFocus (false))
        return false;
    // Use the same activation and undo path as typed values.
    return knobs[fundamental]->knob().commitTypedText (code == '5' ? "50" : "60");
}

void Controls::refreshAvailability()
{
    // The three power targets must remain focusable while their stages are off.
    // A learned profile affects the audio path, not the ability to set up the controls.
    const bool hum = knobs[depth]->knob().isPowerOn();
    const bool denoise = amount.knob().isPowerOn();
    const bool expand = knobs[threshold]->knob().isPowerOn();
    mode.refresh();
    const auto choice = staple::choiceOf (modeParameter);
    const bool detecting = hum && choice != 0;
    detection.setEnabled (detecting);
    timing.setEnabled (expand);
    if (! detecting) detection.setOpen (false);
    if (! expand) timing.setOpen (false);
    // The visible Hum controls remain targets. Only the mode-specific drawer is unavailable.
    const float humAlpha = hum ? 1.f : staple::tokens::readout::offAlpha;
    knobs[fundamental]->setAlpha (humAlpha);
    harmonics->setAlpha (humAlpha);
    mode.setAlpha (humAlpha);
    hysteresis->setEnabled (expand);
    for (auto i : { sensitivity, floorDial }) knobs[i]->setEnabled (denoise);
    for (auto i : { ratio, attack, release }) knobs[i]->setEnabled (expand);
    knobs[gateFloor]->setEnabled (detecting && choice == 1);
    knobs[humMargin]->setEnabled (detecting);
    hold->setEnabled (expand);
}

void Controls::resized()
{
    namespace spacing = staple::tokens::strip;
    const int top = getHeight() - stripHeight;
    const int centre = getWidth() / 2;
    strip.setBounds (0, top, getWidth(), stripHeight);
    strip.setBulge (static_cast<float> (centre), refined::wheelCompact);
    const int names = getHeight() - 12 - staple::LabelledKnob::labelHeight;
    amount.setBounds (centre - amount.idealWidth() / 2, names - amount.labelTop(), amount.idealWidth(), amount.idealHeight());

    constexpr int inner = spacing::mediumToWheel;
    constexpr int flank = inner + spacing::toMedium + spacing::smallPitch / 2;
    constexpr int edge = flank + spacing::smallPitch + 20;
    auto place = [&] (Dial index, int offset) {
        auto& dial = *knobs[index];
        const int side = dial.knob().getIdealSize();
        const int width = std::max (side, spacing::smallPitch);
        dial.alignInColumn ({ centre + offset - width / 2, 0, width, 0 }, names - staple::LabelledKnob::gap - side / 2, names);
    };
    place (fundamental, -edge);
    place (depth, -flank);
    place (sensitivity, -inner);
    place (floorDial, inner);
    place (threshold, flank);
    place (ratio, edge);
    q->setBounds (knobs[fundamental]->knob().getBounds());
    harmonics->setBounds (knobs[depth]->knob().getBounds());
    hysteresis->setBounds (knobs[threshold]->knob().getBounds());
    range->setBounds (knobs[ratio]->knob().getBounds());

    const int y = staple::ControlStrip::displayBottom (strip.getBounds(), refined::wheelCompact) + 4;
    mode.setBounds (centre - edge - mode.widestIdealWidth() / 2 + 21, y, mode.widestIdealWidth(), 26);
    detection.setBounds (centre - flank - detection.idealWidth() / 2, y, detection.idealWidth(), 26);
    timing.setBounds (centre + edge - timing.idealWidth() / 2, y, timing.idealWidth(), 26);
    if (detection.isOpen()) detectorCard->showAsCard (detection, drawerBounds(), &detection);
    if (timing.isOpen()) timingCard->showAsCard (timing, drawerBounds(), &timing);
}

void Controls::paintOverChildren (Graphics& g)
{
    // Keep the two independent processing stages identifiable even when their dials are off.
    g.setFont (staple::labelFont());
    g.setColour (text2);
    g.drawText ("Hum", mode.getBounds().withLeft (0).withRight (mode.getX() - 4), Justification::centredRight, false);
    g.drawText ("Expand", timing.getBounds().withCentre ({ knobs[threshold]->getBounds().getCentreX(), timing.getBounds().getCentreY() }),
                Justification::centred, false);
}

Body::Body (PluginProcessor& p)
    : EditorTick::Client (static_cast<Component&> (*this)), owner (p), history (*this, *this), controls (p)
{
    owner.inputTap.skip();
    addAndMakeVisible (inputLabel);
    addAndMakeVisible (outputLabel);
    addAndMakeVisible (view);
    addAndMakeVisible (controls);

    for (auto* button : { &learn, &clear })
    {
        addAndMakeVisible (*button);
        button->setCompact (std::nullopt);
        button->getProperties().set ("plugkitLiveHelp", true);
    }
    learn.setCompact (staple::Icon::learn);
    learn.onClick = [this] {
        if (capturing()) owner.cancel();
        else owner.learn();
        tick (0);
    };
    clear.onClick = [this] {
        if (! clear.isEnabled() || ! clear.isVisible()) return;
        if (captureFailed())
        {
            // Dismissing a failed replacement must never erase the saved profile,
            // even if a second click lands on the newly revealed Clear action.
            if (clear.hasKeyboardFocus (false) && learn.isEnabled()) learn.grabKeyboardFocus();
            if (state.profile) dismissedAt = Time::getMillisecondCounter();
            owner.cancel();
            tick (0);
            return;
        }
        auto& edits = owner.session().editHistory();
        edits.beginTransaction();
        owner.clear();
        edits.endTransaction();
        tick (0);
    };
    addAndMakeVisible (listen);
    listen.setTitle ("Listen Removed");
    listen.setWantsKeyboardFocus (true);
    listen.setLitColour (anSc);
    listen.setClickingTogglesState (true);
    listen.onClick = [this] { owner.setListenRemoved (listen.getToggleState()); tick (0); };
}

int Body::readLevels (Peaks* data, int n)
{
    // A block from the previous output can still arrive after a switch.
    // Keep its input peak, but never latch its output under the new caption.
    const int count = owner.peaks.pop (data, n);
    const bool removed = listen.getToggleState();
    for (int i = 0; i < count; ++i)
        if (data[i].removed != removed)
            data[i].outLeft = data[i].outRight = plugkit::levelFloorDb;
    return count;
}

void Body::makeMeters (int channels)
{
    PeakMeter::Config config;
    config.highDb = 0;
    config.barThickness = 5;
    std::vector<double Peaks::*> in { &Peaks::inLeft }, out { &Peaks::outLeft };
    if (channels == 2)
    {
        config.barNames = StringArray { "Left", "Right" };
        in.push_back (&Peaks::inRight);
        out.push_back (&Peaks::outRight);
    }
    input = std::make_unique<PeakMeter> (history, in, "Input dBFS", config);
    output = std::make_unique<PeakMeter> (history, out, "Output dBFS", config);
    addAndMakeVisible (*input);
    addAndMakeVisible (*output);
}

bool Body::capturing() const { return state.capture.state == Learner::State::capturing; }

bool Body::captureFailed() const { return state.rejected || state.capture.error != Learner::Error::none; }

double Body::progress() const
{
    return state.capture.requiredSamples ? double (state.capture.receivedSamples) / state.capture.requiredSamples : 0;
}

String Body::statusText() const
{
    if (capturing()) return state.capture.receivedSamples == 0 ? "Play noise alone" : "Learning noise";
    const auto settings = owner.heldSettings();
    if (state.bypassed || settings.globalBypass) return {};
    if (owner.qualityPending()) return "Waiting for host to apply Quality";
    if (owner.preparedQuality() == Quality::live)
    {
        if (! settings.denoise.enabled && (settings.hum.mode != HumMode::off || settings.expand.enabled)) return {};
        return "Choose Monitor or Studio to learn";
    }
    if (state.settling) return "Wait for Hum to settle";
    const auto failure = [this] (const String& reason) {
        return state.profile ? reason + ". Profile kept" : reason;
    };
    if (state.rejected) return failure ("Try Learn again");
    switch (state.capture.error)
    {
        case Learner::Error::silent: return failure ("Too quiet to learn");
        case Learner::Error::clipped: return failure ("Clipped input");
        case Learner::Error::overRange: return failure ("Noise level too high");
        case Learner::Error::nonFinite: return failure ("Invalid samples");
        case Learner::Error::none: break;
        case Learner::Error::invalidFormat: return failure ("Invalid format");
        case Learner::Error::missingInput: return failure ("No input");
        case Learner::Error::incomplete: return failure ("Incomplete capture");
    }
    switch (state.status)
    {
        case ProfileStatus::ready:
            if (! state.activated) return "Profile pending";
            if (! settings.denoise.enabled) return "Turn on Denoise at Amount";
            return {};
        case ProfileStatus::staleHum: return "Hum changed. Restore or relearn";
        case ProfileStatus::wrongRate: return "Rate changed. Learn again";
        case ProfileStatus::wrongLayout: return "Channels changed. Learn again";
        case ProfileStatus::wrongWindow:
            return owner.preparedQuality() == Quality::studio ? "Return to Monitor or learn again"
                                                             : "Return to Studio or learn again";
        case ProfileStatus::invalid: return "Invalid profile. Learn again";
        case ProfileStatus::empty:
        case ProfileStatus::live: return "Play 3 s of noise alone";
    }
    return {};
}

void Body::tick (double seconds)
{
    const bool hadOverlay = view.hasOverlay();
    const bool wasActivated = state.activated;
    const auto oldStatus = state.status;
    const bool clearWasVisible = clear.isVisible();
    const auto oldGeneration = state.capture.generation;
    const auto oldChannels = state.channels;
    const auto oldRate = state.rate;
    const bool wasCapturing = capturing();
    state = owner.display();
    const bool prepared = state.rate > 0 && std::abs (oldRate - state.rate) > 0.01;
    if (prepared)
        view.prepare (state.rate);
    if (! input || oldChannels != state.channels)
        makeMeters (state.channels);
    if (state.profile)
        view.setProfile (state.profile->bins(), state.profile->sampleRate);
    else if (! capturing() && view.hasOverlay())
        view.clearProfile();
    if (capturing() && (prepared || ! wasCapturing || oldGeneration != state.capture.generation))
        view.beginCapture();
    else if (! capturing() && wasCapturing)
        view.endCapture();
    if (seconds > 0)
        view.advance (owner.inputTap, seconds, capturing() ? &owner.captureTap() : nullptr);
    const auto& h = state.hum;
    view.setHum (h.frequencyHz, h.mode == HumMode::off || h.depthDb <= 0 ? 0 : h.harmonics, state.confidence);
    const auto settings = owner.heldSettings();
    const bool bypass = settings.globalBypass || state.bypassed;
    const bool live = owner.preparedQuality() == Quality::live;
    learn.setEnabled (capturing() || (! live && ! bypass && ! state.settling && ! owner.qualityPending()));
    const String name = capturing() ? "Cancel" : "Learn";
    learn.setTitle (name);
    if (learn.getButtonText() != name)
    {
        learn.setButtonText (name);
        learn.setCompact (capturing() ? std::nullopt : std::optional { staple::Icon::learn });
    }
    const auto learnAction = [&]() -> String {
        if (capturing())
            return state.profile ? "Cancel to keep the previous profile. Let only noise play until capture finishes."
                                 : "Cancel to stop recording. Let only noise play until capture finishes.";
        if (bypass) return "Turn off bypass to learn a noise profile.";
        if (owner.qualityPending()) return "Wait for the host to prepare the selected quality.";
        if (live) return "Choose Monitor or Studio in Quality to learn a noise profile.";
        if (state.settling) return "Wait for Hum to finish changing before learning.";
        if (state.profile) return "Play 3 seconds of noise alone. A successful capture replaces the saved profile.";
        return settings.denoise.enabled
            ? "Play 3 seconds of noise alone. Learn saves a profile for Denoise."
            : "Play 3 seconds of noise alone. Turn on Denoise at Amount to hear the result.";
    }();
    staple::setHelp (learn, learnAction);
    const auto status = statusText();
    const bool failed = captureFailed();
    const bool stored = state.status != ProfileStatus::empty;
    if (capturing())
        learn.setDescription (status + " " + valueText::percent (progress() * 100) + ". " + learnAction);
    else if (learn.isEnabled() && (stored || failed) && status.isNotEmpty())
        learn.setDescription (status + ". " + learnAction);
    else
        learn.setDescription (learnAction);
    juce::String description = "Input in dBFS, 20 Hz to 20 kHz";
    if (status.isNotEmpty()) description += ". " + status;
    if (state.profile && ! capturing())
        description += state.activated && state.status == ProfileStatus::ready ? ". Profile ready" : ". Stored profile";
    if (view.harmonics())
        description += ". Hum " + valueText::frequency (view.fundamentalHz());
    if (const auto certainty = view.confidence())
        description += ". Confidence " + valueText::percent (*certainty * 100);
    if (view.getDescription() != description)
        view.setDescription (description);
    const String clearLabel = failed ? "Dismiss" : "Clear Profile";
    const bool relabel = clear.getButtonText() != clearLabel;
    if (relabel)
    {
        clear.setButtonText (clearLabel);
        clear.setTitle (clearLabel);
    }
    if (dismissedAt && Time::getMillisecondCounter() - *dismissedAt >= static_cast<uint32> (MouseEvent::getDoubleClickTimeout()))
        dismissedAt.reset();
    clear.setEnabled (failed || (stored && ! dismissedAt));
    const String clearAction = failed ? (state.profile ? "Dismiss the error and keep the previous profile. Press Learn to retry."
                                                       : "Dismiss the failed capture. Press Learn to try again.")
                             : stored ? "Remove the saved profile. Undo restores it." : "No saved profile to clear.";
    staple::setHelp (clear, clearAction);
    clear.setDescription (clearAction);
    clear.setVisible (! capturing() && (stored || failed));
    listen.setEnabled (! bypass);
    listen.setToggleState (owner.listeningRemoved(), dontSendNotification);
    const auto action = listen.getToggleState() ? "Stop Listening" : "Listen Removed";
    if (listen.getButtonText() != action)
    {
        listen.setButtonText (action);
        listen.setTitle (action);
    }
    const String listenAction = bypass ? "Turn off bypass to hear the removed signal."
                             : listen.getToggleState() ? "Hearing only what was removed. Click or press Return again to restore Mix and Auto Gain."
                             : "Hear what processing removes, including Hum phase changes. Mix and Auto Gain are ignored.";
    staple::setLiveHelp (listen, listenAction);
    const auto caption = listen.getToggleState() ? "REMOVED" : "OUT";
    if (outputLabel.getName() != caption)
    {
        output->reset();
        outputLabel.setText (caption);
    }
    output->setTitle (listen.getToggleState() ? "Removed dBFS" : "Output dBFS");
    controls.refreshAvailability();
    if (relabel || wasCapturing != capturing() || oldChannels != state.channels)
        resized();
    // The plot, meters and controls invalidate their own pixels. Only the
    // legend and capture progress belong to this component.
    if (capturing() || wasCapturing || relabel || clearWasVisible != clear.isVisible() || oldChannels != state.channels
        || hadOverlay != view.hasOverlay() || wasActivated != state.activated || oldStatus != state.status || lastStatus != status)
    {
        lastStatus = status;
        repaint (getLocalBounds().withBottom (view.getY()));
    }
}

void Body::resized()
{
    const int w = getWidth(), h = getHeight();
    if (w <= 0 || h <= 0 || ! input) return;
    const float scale = std::min ({ 1.0f, float (w - 24) / 1080.f, float (h - 142) / float (Controls::stripHeight) });
    controls.setSize (1080, Controls::stripHeight + Controls::cardSpace);
    const float x = (float (w) - 1080 * scale) / 2;
    const float y = float (h - 3) - float (controls.getHeight()) * scale;
    // With whole-pixel placement JUCE can reject controls outside the plot's
    // dirty rectangle. Keep the exact transform for fractional or scaled layouts.
    if (juce::exactlyEqual (scale, 1.0f) && w % 2 == 0)
    {
        controls.setTransform ({});
        controls.setTopLeftPosition (int (x), int (y));
    }
    else
    {
        controls.setTopLeftPosition (0, 0);
        controls.setTransform (AffineTransform::scale (scale).translated (x, y));
    }
    const int bottom = h - juce::roundToInt (float (Controls::stripHeight) * scale) - (h < 500 ? 3 : 12);
    auto meters = getLocalBounds().withTop (44).withBottom (bottom);
    view.setBounds (meters.withLeft (46).withRight (w - 64));
    meters.removeFromTop (3);
    meters.removeFromBottom (staple::tokens::layout::outerPadding);
    inputLabel.place (*input, meters.removeFromLeft (44));
    outputLabel.place (*output, meters.removeFromRight (62));
    learn.setBounds (12, 5, learn.idealWidth(), 26);
    clear.setBounds (learn.getRight() + 8, 5, clear.idealWidth(), 26);
    listen.setBounds (w - 94, 4, 28, 28);
}

void Body::paint (Graphics& g)
{
    const int w = getWidth();
    const int legend = std::max (426, w / 2 - 9);
    const auto status = statusText();
    g.setFont (staple::labelFont());
    g.setColour (text2);
    if (capturing())
    {
        g.drawText (status, learn.getRight() + 12, 5, 124, 26, Justification::centredLeft);
        const int bar = std::max (65, std::min (154, legend - 325));
        g.setColour (gridMajor);
        g.fillRoundedRectangle (218, 16, float (bar), 4, staple::tokens::size::r1 / 2);
        g.setColour (anSc);
        g.fillRoundedRectangle (218, 16, float (bar * progress()), 4, staple::tokens::size::r1 / 2);
        g.setFont (staple::labelFont());
        g.setColour (text2);
        g.drawText (valueText::q (3 * progress(), 1) + " / 3.0 s", 230 + bar, 5, 90, 26, Justification::centredLeft);
    }
    else
    {
        const int left = (clear.isVisible() ? clear : learn).getRight() + 12;
        g.drawFittedText (status, left, 5, legend - left - 7, 26, Justification::centredLeft, 1);
    }
    g.setFont (staple::labelFont());
    g.setColour (text2);
    g.fillRoundedRectangle (float (legend), 17, 21, 2, staple::tokens::size::r1 / 4);
    g.drawText ("Input", legend + 29, 5, 50, 26, Justification::centredLeft);
    if (view.hasOverlay())
    {
        g.setColour (anSc);
        g.fillRoundedRectangle (float (legend + 82), 17, 21, 2, staple::tokens::size::r1 / 4);
        const auto label = capturing() ? "Capture" : state.status == ProfileStatus::ready && state.activated ? "Profile" : "Stored";
        g.drawText (label, legend + 111, 5, 62, 26, Justification::centredLeft);
    }
    g.setFont (staple::capsLabelFont());
    g.setColour (text2);
    const int centre = outputLabel.getBounds().getCentreX();
    g.drawText ("dBFS", centre - 44, 5, 88, 26, Justification::centred);
}
} // namespace noise1
