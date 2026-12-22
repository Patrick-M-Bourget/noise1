#include "Body.h"

#include "plugkit/ui/ValueText.h"
#include "plugkit/ui/staple/Fonts.h"
#include "plugkit/ui/staple/Help.h"

namespace noise1
{
using namespace plugkit::ui;
using namespace staple::tokens::colour;
using namespace juce;
using Learner = PluginProcessor::Learner;

Controls::Controls (PluginProcessor& p)
    : frequency (*p.parameterState().getParameter ("hum_frequency")), modeParameter (*p.parameterState().getParameter ("hum_mode")),
      mode (modeParameter, p.session().editHistory(), { .available = [&p] { return p.heldSettings().hum.mode != HumMode::off; } })
{
    addAndMakeVisible (slab);
    const char* ids[] { "hum_enabled", "denoise_enabled", "expand_enabled" };
    for (size_t i = 0; i < power.size(); ++i)
    {
        auto& parameter = *p.parameterState().getParameter (ids[i]);
        auto name = parameter.getName (40);
        auto& button = power[i];
        button = std::make_unique<staple::IconButton> (name, staple::Icon::power);
        button->setTitle (name);
        button->setWantsKeyboardFocus (true);
        button->setClickingTogglesState (true);
        button->setLitColour (text1);
        staple::setHelp (*button, "Turn " + name + " on or off.");
        addAndMakeVisible (*button);
        switches[i] = std::make_unique<ButtonParameterAttachment> (parameter, *button);
    }
    setInterceptsMouseClicks (false, true);
    addAndMakeVisible (mode);
    staple::setHelp (mode, "Static uses fixed notches. Gated checks each harmonic. Adaptive tracks drifting hum.");

    auto add = [&] (const char* id, const char* help, staple::LabelledKnob::Reading format, const char* caption = nullptr) {
        auto& param = *p.parameterState().getParameter (id);
        const auto index = knobs.size();
        const float size = index >= 9 ? 46.f : index % 3 == 1 ? 72.f : 54.f;
        auto& knob = *knobs.emplace_back (std::make_unique<staple::LabelledKnob> (param, caption ? String (caption) : param.getName (40), size, format, help));
        knob.setLook (staple::Knob::Look::refined);
        knob.knob().setNumericFace (format);
        addAndMakeVisible (knob);
    };
    auto db = [] (double x) { return valueText::signedDb (x, { 0, true, false, false }); };
    auto ms = [] (double x) { return valueText::time (x); };
    add ("hum_frequency", "Press 5 for 50 Hz or 6 for 60 Hz. The ring sets Q.", [] (double x) { return valueText::frequency (x); });
    add ("hum_depth", "Maximum attenuation per notch.", db);
    add ("hum_harmonics", "Number of notches including the fundamental.",
         [] (double x) { return valueText::number (x).upToFirstOccurrenceOf (".", false, false); });
    add ("denoise_sensitivity", "Raise or lower the measured noise level.", [] (double x) { return valueText::signedDb (x); });
    add ("denoise_amount", "Blend the filtered signal with the denoiser input.", [] (double x) { return valueText::percent (x); });
    add ("denoise_floor", "Residual depth below the measured profile.", db);
    add ("expand_ratio", "Expansion below threshold.", valueText::ratio);
    add ("expand_threshold", "Level where downward expansion starts. The ring sets Hysteresis.", db);
    add ("expand_range", "Maximum attenuation from expansion.", db);
    add ("hum_gate_floor", "Detection threshold in Gated mode.", db);
    add ("hum_hysteresis", "Detection margin in Gated and Adaptive modes.", [] (double x) { return valueText::signedDb (x, { 1, true, false, false }); }, "Hysteresis");
    add ("expand_attack", "Time to open on a louder signal.", ms);
    add ("expand_release", "Time to return to expansion. The ring sets Hold.", ms);
    auto ring = [&] (size_t index, const char* id, const char* help) {
        auto& knob = *knobs[index];
        auto r = std::make_unique<staple::ParameterRing> (knob.knob(), *p.parameterState().getParameter (id));
        r->setStyle (staple::ParameterRing::Style::hairline);
        staple::setHelp (*r, help);
        return r;
    };
    q = ring (0, "hum_q", "Higher Q narrows each notch.");
    hysteresis = ring (7, "expand_hysteresis", "Difference between opening and closing thresholds.");
    hold = ring (12, "expand_hold", "Time to remain open before release.");
    knobs[0]->addAndMakeVisible (*q);
    knobs[7]->addAndMakeVisible (*hysteresis);
    detectorCard = std::make_unique<staple::SlideOutPanel> (*knobs[9], *knobs[10]);
    timingCard = std::make_unique<staple::SlideOutPanel> (*knobs[11], *knobs[12]);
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
    // Wait for the editor to adopt the controls before the first refresh.
    for (auto& button : power)
        button->onStateChange = [this] { refreshAvailability(); };
}

bool Controls::keyPressed (const KeyPress& key)
{
    const int code = key.getKeyCode();
    if ((code != '5' && code != '6') || key.getModifiers().isAnyModifierKeyDown()
        || ! knobs.front()->isEnabled() || ! knobs.front()->knob().hasKeyboardFocus (false))
        return false;
    frequency.beginChangeGesture();
    frequency.setValueNotifyingHost (frequency.convertTo0to1 (code == '5' ? 50.f : 60.f));
    frequency.endChangeGesture();
    return true;
}

void Controls::update (const PluginProcessor::Display& state)
{
    // A stale Hum fingerprint calls for a new measurement, but the old one
    // can still be processing. Follow the prepared engine until it changes.
    profileActive = state.activated && (state.status == ProfileStatus::ready || state.status == ProfileStatus::staleHum);
    refreshAvailability();
}

void Controls::refreshAvailability()
{
    const bool hum = power[0]->getToggleState();
    const bool denoise = power[1]->getToggleState() && profileActive;
    const bool expand = power[2]->getToggleState();
    mode.refresh();
    const auto choice = staple::choiceOf (modeParameter);
    const bool detecting = hum && choice != 0;
    detection.setEnabled (detecting);
    timing.setEnabled (expand);
    if (! detecting) detection.setOpen (false);
    if (! expand) timing.setOpen (false);
    for (size_t i = 0; i < 3; ++i)
    {
        knobs[i]->setEnabled (hum);
        knobs[i + 3]->setEnabled (denoise);
        knobs[i + 6]->setEnabled (expand);
    }
    knobs[9]->setEnabled (detecting && choice == 1);
    knobs[10]->setEnabled (detecting);
    knobs[11]->setEnabled (expand);
    knobs[12]->setEnabled (expand);
    hold->setEnabled (expand);
}

void Controls::resized()
{
    const int top = getHeight() - stripHeight;
    slab.setBounds (0, top, getWidth(), stripHeight);
    slab.setDividers ({ { 360, 35, 1, 155 }, { 720, 35, 1, 155 } });
    for (int i = 0; i < 3; ++i)
        power[size_t (i)]->setBounds (12 + i * 360, top + 32, 30, 30);
    detection.setBounds (345 - detection.idealWidth(), top + 32, detection.idealWidth(), 30);
    mode.setBounds (detection.getX() - mode.widestIdealWidth() - 8, top + 34, mode.widestIdealWidth(), 26);
    timing.setBounds (1065 - timing.idealWidth(), top + 32, timing.idealWidth(), 30);
    for (int i = 0; i < 9; ++i)
    {
        const int centre = 70 + 360 * (i / 3) + 110 * (i % 3);
        knobs[size_t (i)]->alignInColumn ({ centre - 55, top, 110, stripHeight }, top + 133, top + 185);
    }
    q->setBounds (knobs[0]->knob().getBounds());
    hysteresis->setBounds (knobs[7]->knob().getBounds());
    if (detection.isOpen()) detectorCard->showAsCard (detection, drawerBounds(), &detection);
    if (timing.isOpen()) timingCard->showAsCard (timing, drawerBounds(), &timing);
}

void Controls::paintOverChildren (Graphics& g)
{
    g.setColour (text1);
    g.setFont (staple::font (staple::tokens::size::fs5, staple::Weight::bold));
    for (int i = 0; i < 3; ++i)
        g.drawText (power[size_t (i)]->getTitle(), 46 + i * 360, slab.getY() + 32, 96, 30, Justification::centredLeft);
}

Body::Body (PluginProcessor& p)
    : EditorTick::Client (static_cast<Component&> (*this)), owner (p), history (*this, *this), controls (p)
{
    owner.inputTap.skip();
    addAndMakeVisible (inputLabel);
    addAndMakeVisible (outputLabel);
    addAndMakeVisible (view);
    addAndMakeVisible (controls);

    for (auto* button : { &learn, &clear, &listen })
    {
        addAndMakeVisible (*button);
        button->setCompact (std::nullopt);
    }
    learn.setCompact (staple::Icon::learn);
    learn.onClick = [this] {
        if (capturing()) owner.cancel();
        else owner.learn();
        tick (0);
    };
    clear.onClick = [this] {
        if (state.status == ProfileStatus::empty)
        {
            // A failed first capture has no profile to delete or restore.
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
    listen.setCompact (staple::Icon::headphones);
    listen.setClickingTogglesState (true);
    listen.onClick = [this] { owner.setListenRemoved (listen.getToggleState()); tick (0); };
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

double Body::progress() const
{
    return state.capture.requiredSamples ? double (state.capture.receivedSamples) / state.capture.requiredSamples : 0;
}

String Body::statusText() const
{
    if (capturing()) return "Learning noise";
    const auto settings = owner.heldSettings();
    if (state.bypassed || settings.globalBypass) return {};
    if (owner.qualityPending()) return "Waiting for host to apply Quality";
    if (owner.preparedQuality() == Quality::live)
    {
        if (settings.denoise.enabled) return "Denoise needs Monitor or Studio";
        if (settings.hum.mode != HumMode::off || settings.expand.enabled) return {};
        return "For hiss, set Quality to Monitor or Studio";
    }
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
            if (! settings.denoise.enabled) return "Profile ready. Turn on Denoise";
            return "Profile ready. Adjust Amount";
        case ProfileStatus::staleHum: return "Hum changed. Relearn";
        case ProfileStatus::wrongRate: return "Sample rate mismatch";
        case ProfileStatus::wrongLayout: return "Channel mismatch";
        case ProfileStatus::wrongWindow: return "Window mismatch";
        case ProfileStatus::invalid: return "Invalid profile";
        case ProfileStatus::empty:
        case ProfileStatus::live: return "Press Learn on 3 s of noise alone";
    }
    return {};
}

void Body::tick (double seconds)
{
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
    const bool bypass = owner.heldSettings().globalBypass || state.bypassed;
    const bool live = owner.preparedQuality() == Quality::live;
    learn.setEnabled (capturing() || (! live && ! bypass && ! state.settling && ! owner.qualityPending()));
    const String name = capturing() ? "Cancel" : "Learn";
    learn.setTitle (name);
    if (learn.getButtonText() != name)
    {
        learn.setButtonText (name);
        learn.setCompact (capturing() ? std::nullopt : std::optional { staple::Icon::learn });
    }
    staple::setHelp (learn, capturing() ? "Cancel and retain the previous measurement."
                                      : bypass ? "Turn off bypass to learn a noise profile."
                                      : owner.qualityPending() ? "Wait for the host to prepare the selected quality."
                                      : state.settling ? "Wait for Hum to finish changing before learning."
                                      : live ? "Choose Monitor or Studio in Quality to learn a noise profile."
                                             : "Capture three seconds of noise alone. Success replaces the previous profile.");
    const auto status = statusText();
    learn.setDescription (capturing() ? status + " " + valueText::percent (progress() * 100)
                                      : learn.isEnabled() ? status : staple::helpTextOf (learn));
    juce::String description = "Input in dBFS, 20 Hz to 20 kHz";
    if (status.isNotEmpty()) description += ". " + status;
    if (view.harmonics())
        description += ". Hum " + valueText::frequency (view.fundamentalHz());
    if (const auto certainty = view.confidence())
        description += ". Confidence " + valueText::percent (*certainty * 100);
    if (view.getDescription() != description)
        view.setDescription (description);
    const bool failed = state.rejected || state.capture.error != Learner::Error::none;
    const bool stored = state.status != ProfileStatus::empty;
    const String clearLabel = ! stored && failed ? "Dismiss" : "Clear Profile";
    const bool relabel = clear.getButtonText() != clearLabel;
    if (relabel)
    {
        clear.setButtonText (clearLabel);
        clear.setTitle (clearLabel);
    }
    clear.setEnabled (stored || failed);
    const String clearAction = ! stored ? (failed ? "Dismiss the failed capture. Press Learn to try again." : "No saved profile to clear.")
                             : failed ? "Remove the previous profile. To keep it and retry, press Learn instead."
                                      : "Remove the saved profile. Undo restores it.";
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
                             : listen.getToggleState() ? "Hearing only what was removed. Mix is ignored. Click again for normal output."
                             : "Hear what processing removes, including Hum phase changes. Mix is ignored.";
    staple::setHelp (listen, listenAction);
    listen.setDescription (listenAction);
    outputLabel.setText (listen.getToggleState() ? "Removed" : "Out");
    output->setTitle (listen.getToggleState() ? "Removed dBFS" : "Output dBFS");
    controls.update (state);
    if (relabel || wasCapturing != capturing() || oldChannels != state.channels)
        resized();
    repaint();
}

void Body::resized()
{
    const int w = getWidth(), h = getHeight();
    if (w <= 0 || h <= 0 || ! input) return;
    const float scale = std::min ({ 1.0f, float (w - 24) / 1080.f, float (h - 142) / float (Controls::stripHeight) });
    controls.setSize (1080, Controls::stripHeight + Controls::cardSpace);
    controls.setTransform (AffineTransform::scale (scale).translated ((float (w) - 1080 * scale) / 2,
                                                                    float (h - 3) - float (controls.getHeight()) * scale));
    const int bottom = h - juce::roundToInt (float (Controls::stripHeight) * scale) - (h < 500 ? 3 : 12);
    auto meters = getLocalBounds().withTop (44).withBottom (bottom);
    view.setBounds (meters.withLeft (46).withRight (w - 64));
    meters.removeFromTop (3);
    meters.removeFromBottom (staple::tokens::layout::outerPadding);
    inputLabel.place (*input, meters.removeFromLeft (44));
    outputLabel.place (*output, meters.removeFromRight (62));
    learn.setBounds (12, 5, learn.idealWidth(), 26);
    clear.setBounds (learn.getRight() + 8, 5, clear.idealWidth(), 26);
    // Keep the target fixed when the action changes and when resizing during audition.
    const auto font = staple::labelFont();
    const auto listenWidth = listen.idealWidth() - staple::textWidth (font, listen.getButtonText())
                             + std::max (staple::textWidth (font, "Listen Removed"), staple::textWidth (font, "Stop Listening"));
    listen.setBounds (w - 66 - listenWidth, 5, listenWidth, 26);
}

void Body::paint (Graphics& g)
{
    const int w = getWidth();
    const int legend = std::max (426, w / 2 - 9);
    const auto status = statusText();
    const bool ready = status.startsWith ("Profile ready");
    g.setFont (staple::font (staple::tokens::size::fs4, staple::Weight::semiBold));
    g.setColour (ready ? anSc : text1);
    if (capturing())
    {
        g.drawText ("Learning noise", learn.getRight() + 12, 5, 124, 26, Justification::centredLeft);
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
        g.drawText (capturing() ? "Capture" : "Profile", legend + 111, 5, 62, 26, Justification::centredLeft);
    }
    g.setFont (staple::capsLabelFont());
    g.setColour (text2);
    const int centre = outputLabel.getBounds().getCentreX();
    g.drawText ("dBFS", centre - 44, 5, 88, 26, Justification::centred);
}
} // namespace noise1
