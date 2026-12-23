#include "PluginProcessor.h"

#include "FactoryPresets.h"
#include "PluginEditor.h"

#include "plugkit/NoSubnormals.h"
#include "plugkit/ui/HostTransport.h"

#include <algorithm>
#include <limits>
#include <sstream>
#include <utility>

namespace noise1
{

namespace
{

const juce::Identifier versionProperty { "version" };

// A malformed number should use the parameter default. JUCE's permissive
// string conversion would accept a numeric prefix or turn arbitrary text into zero.
void validateSettings (juce::ValueTree tree)
{
    juce::StringArray seen;
    for (int i = 0; i < tree.getNumChildren();)
    {
        auto item = tree.getChild (i);
        if (item.hasType ("PARAM"))
        {
            auto id = item.getProperty ("id").toString();
            const auto text = item.getProperty ("value").toString().trim().toStdString();
            double number = 0;
            std::istringstream input (text);
            input.imbue (std::locale::classic());
            if (! (input >> number) || ! input.eof() || ! std::isfinite (number) || seen.contains (id))
            {
                tree.removeChild (i, nullptr);
                continue;
            }
            seen.add (id);
        }
        ++i;
    }
}

// Brings a saved state, or a Preset, from an older version up to stateVersion, one version at a time.
void migrate (juce::ValueTree& state)
{
    const int version = state.getProperty (versionProperty, 0);
    if (version < 1)
        state.setProperty (versionProperty, 1, nullptr);
    // 1 to 2: A/B Compare. The settings are side A's, B is a copy of them, and neither has a Loaded Preset.
    if (version < 2)
    {
        state.appendChild (plugkit::ui::ABCompare::initialState(), nullptr);
        state.setProperty (versionProperty, 2, nullptr);
    }
    // Session restores missing module parameters at their transparent defaults.
    if (version < 3)
    {
        state.removeProperty ("noiseProfile", nullptr);
        state.removeProperty ("quality", nullptr);
        state.setProperty (versionProperty, 3, nullptr);
    }
    // V3 used a single profile for both sides. Migrate it to both, even
    // when B was selected at the time of saving. Old settings-only presets
    // have no such properties and leave the current measurement alone.
    auto compare = state.getChildWithName (plugkit::ui::ABCompare::stateType);
    if (version == 3 && (state.hasProperty ("quality") || state.hasProperty ("noiseProfile")))
    {
        juce::ValueTree snapshot ("PresetData");
        snapshot.setProperty ("quality", state.getProperty ("quality", 0).toString(), nullptr);
        if (state.hasProperty ("noiseProfile"))
            snapshot.setProperty ("noiseProfile", state.getProperty ("noiseProfile"), nullptr);
        if (compare.isValid())
        {
            compare.appendChild (snapshot, nullptr);
            for (auto side : compare)
                if (side.hasType ("Side") || side.hasType ("LoadedPreset"))
                    side.appendChild (snapshot.createCopy(), nullptr);
        }
        else
            state.appendChild (snapshot, nullptr);
    }
    state.removeProperty ("quality", nullptr);
    state.removeProperty ("noiseProfile", nullptr);
    validateSettings (state);
    for (auto side : compare)
        if (side.hasType ("Side") || side.hasType ("LoadedPreset"))
            validateSettings (side);
    if (version < 4)
        state.setProperty (versionProperty, 4, nullptr);
}

// The Factory Presets the plugin bundles (presets/factory), each named by its file's name without the extension.
std::vector<plugkit::ui::PresetLibrary::FactoryPresetData> factoryPresets (const juce::String& fileExtension)
{
    std::vector<plugkit::ui::PresetLibrary::FactoryPresetData> presets;
    for (int i = 0; i < FactoryPresets::namedResourceListSize; ++i)
    {
        int size = 0;
        const auto* data = FactoryPresets::getNamedResource (FactoryPresets::namedResourceList[i], size);
        presets.push_back ({ juce::String::fromUTF8 (FactoryPresets::originalFilenames[i]).upToLastOccurrenceOf (fileExtension, false, false),
                             data,
                             size });
    }
    return presets;
}

plugkit::ui::Session::Config sessionConfig (juce::File userSettingsFile, juce::File presetFolder, plugkit::ui::PresetData data)
{
    plugkit::ui::Session::Config config;
    config.productName = "noise1";
    // The root type is the saved state's, noise1. The extension and the type are permanent once released: a Preset
    // file keeps both.
    config.presetFileExtension = ".noise1preset";
    config.factoryPresets = factoryPresets (config.presetFileExtension);
    config.stateVersion = PluginProcessor::stateVersion;
    config.migrate = migrate;
    config.presetData = std::move (data);
    config.window = PluginProcessor::window;
    config.userSettingsFile = std::move (userSettingsFile);
    config.presetFolder = std::move (presetFolder);
    return config;
}

} // namespace

PluginProcessor::PluginProcessor() : PluginProcessor (plugkit::ui::UserSettings::defaultFile ("noise1"), {}) {}

PluginProcessor::PluginProcessor (juce::File userSettingsFile, juce::File presetFolder)
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "noise1", parameters::createLayout()),
      sessionState (*this, parameters, sessionConfig (std::move (userSettingsFile), std::move (presetFolder),
          { [this] { return capturePresetData(); }, [this] (const juce::ValueTree& data) { applyPresetData (data); } }))
{
    tail = Engine::tailSecondsFor (heldSettings());
}

void PluginProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    command = ++sequence * 2;
    if (sampleRate >= 44100 && sampleRate <= 192000)
    {
        inputTap.prepare (sampleRate);
        peaks.prepare (sampleRate);
    }
    readings.publish ({});
    rate = sampleRate;
    channels = getMainBusNumOutputChannels();
    publishedSettings = reader.read();
    publishedSettings.quality = requestedQuality();
    engine.setSettings (publishedSettings);
    engine.prepare (sampleRate, maximumExpectedSamplesPerBlock, getMainBusNumOutputChannels());
    prepared = engine.latencySamples() ? publishedSettings.quality : Quality::live;
    tail = requestedTail = Engine::tailSecondsFor (heldSettings(), sampleRate);
    lastStart.reset();
    resetRequested = false;
    latency.reportNow (engine.latencySamples());
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Mono and stereo tracks, the same in and out.
    const auto& main = layouts.getMainOutputChannelSet();
    return layouts.getMainInputChannelSet() == main && (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo());
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    play (buffer, false);
}

void PluginProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    play (buffer, true);
}

bool PluginProcessor::discontinuity (int samples)
{
    const auto transport = plugkit::ui::hostTransport (getPlayHead());
    bool jump = resetRequested.exchange (false);
    if (lastStart && transport.timeInSamples)
    {
        // Stopped hosts may repeatedly supply the same position while processing
        // live input. A stationary stopped clock is not a seek.
        const bool stationary = ! wasPlaying && ! transport.isPlaying() && *lastStart == *transport.timeInSamples;
        if (! stationary && (*lastStart > std::numeric_limits<std::int64_t>::max() - lastLength
                             || *lastStart + lastLength != *transport.timeInSamples))
            jump = true;
    }
    lastStart = transport.timeInSamples;
    lastLength = samples;
    wasPlaying = transport.isPlaying();
    return jump;
}

void PluginProcessor::play (juce::AudioBuffer<float>& buffer, bool hostBypassed)
{
    const plugkit::NoSubnormals noSubnormals;
    if (buffer.getNumSamples() == 0)
        return;
    auto settings = heldSettings();
    settings.globalBypass = settings.globalBypass || hostBypassed;
    if (settings.globalBypass)
        audition = false;
    if (settings != publishedSettings)
    {
        publishedSettings = settings;
        engine.setSettings (settings);
        requestedTail = Engine::tailSecondsFor (settings, rate.load());
    }
    if (discontinuity (buffer.getNumSamples()))
        engine.reset();
    // Offline blocks always use the programme path. Preserve the editor's live audition request.
    engine.setListenRemoved (! isNonRealtime() && listeningRemoved());

    const auto request = command.load();
    if (handled != request)
    {
        handled = request;
        learning = 0;
        engine.cancelLearn();
        if ((request & 1) && engine.beginLearn (engine.position(), request / 2))
            learning = request / 2;
    }
    auto main = getBusBuffer (buffer, false, 0);
    const int count = main.getNumChannels(), samples = main.getNumSamples();
    Engine::InputMonitor input { inputTap };
    auto db = [&] (int c) {
        return c < count ? double (juce::Decibels::gainToDecibels (main.getMagnitude (c, 0, samples), -100.f)) : -100.0;
    };
    engine.process (main.getArrayOfWritePointers(), count, samples, &input);
    // Do not shorten the reported tail while a previous bank is still audible.
    const bool settling = engine.humTransitioning();
    tail = settling ? std::max (tail.load(), requestedTail) : requestedTail;
    Peaks levels { juce::Decibels::gainToDecibels (input.peaks[0], -100.f),
                   juce::Decibels::gainToDecibels (input.peaks[1], -100.f), -100, -100 };
    levels.outLeft = db (0);
    levels.outRight = db (1);
    levels.removed = engine.listeningRemoved();
    peaks.push (levels);

    const auto capture = engine.learnReadout();
    if (capture.state == Learner::State::pending && command.load() == handled)
        engine.acceptLearn (learning);
    if (engine.learnReadout().state != Learner::State::capturing)
        finished = request;
    readings.publish ({ engine.learnReadout(), engine.soundingHum(), engine.humConfidence(),
                        settings.globalBypass, bool ((request & 1) && ! learning), settling, request });
}

bool PluginProcessor::learn()
{
    if (preparedRate() <= 0 || preparedQuality() == Quality::live || heldSettings().globalBypass)
        return false;
    captureTap().skip();
    command = ++sequence * 2 + 1;
    // Completion must survive closing the editor. This control-side worker
    // only runs during a request and never touches a component.
    startTimerHz (30);
    return true;
}

void PluginProcessor::timerCallback()
{
    engine.submitLearned();
    const auto request = command.load();
    if (! (request & 1) || finished.load() == request)
    {
        engine.submitLearned();
        stopTimer();
    }
}

void PluginProcessor::cancel()
{
    command = ++sequence * 2;
}

void PluginProcessor::clear()
{
    const auto generation = ++sequence;
    command = generation * 2;
    engine.clearProfile (generation);
}

PluginProcessor::Display PluginProcessor::display()
{
    if (auto* next = readings.takeLatest())
        latest = *next;
    engine.submitLearned();
    Display result;
    static_cast<Reading&> (result) = latest;
    const auto request = command.load();
    if (latest.command != request)
    {
        result.capture = {};
        result.rejected = false;
        if (request & 1)
        {
            result.capture.state = Learner::State::capturing;
            result.capture.requiredSamples = juce::roundToInt (3 * rate.load());
            result.capture.generation = request / 2;
        }
    }
    result.status = engine.profileStatus (&result.profile, &result.activated);
    result.pending = qualityPending();
    result.rate = rate.load();
    result.channels = channels.load();
    return result;
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

juce::ValueTree PluginProcessor::capturePresetData()
{
    std::lock_guard lock (dataLock);
    engine.submitLearned();
    if (auto bytes = engine.changedProfile (encodedGeneration))
        encodedProfile = bytes->empty() ? juce::String() : juce::MemoryBlock (bytes->data(), bytes->size()).toBase64Encoding();
    juce::ValueTree snapshot ("PresetData");
    snapshot.setProperty ("quality", juce::String (int (requestedQuality())), nullptr);
    if (encodedProfile.isNotEmpty())
        snapshot.setProperty ("noiseProfile", encodedProfile, nullptr);
    return snapshot;
}

void PluginProcessor::applyPresetData (const juce::ValueTree& state)
{
    std::lock_guard lock (dataLock);
    setListenRemoved (false);
    const auto quality = state.getProperty ("quality").toString();
    requestQuality (quality == "1" ? Quality::monitor : quality == "2" ? Quality::studio : Quality::live);
    const auto generation = ++sequence;
    command = generation * 2;
    const auto text = state.getProperty ("noiseProfile").toString();
    if (text.isEmpty())
        engine.clearProfile (generation);
    else
    {
        juce::MemoryBlock bytes;
        // Bound the decoded length before JUCE allocates its length-prefixed block.
        const auto length = text.upToFirstOccurrenceOf (".", false, false).getLargeIntValue();
        if (text.length() < 90000 && length > 0 && length <= 65536 && text.startsWith (juce::String (length) + ".")
            && bytes.fromBase64Encoding (text) && bytes.toBase64Encoding() == text)
            engine.restoreProfile (generation, { static_cast<const std::uint8_t*> (bytes.getData()), bytes.getSize() });
        else
            engine.restoreProfile (generation, {});
    }
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (const auto xml = sessionState.saved().createXml())
        copyXmlToBinary (*xml, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    setListenRemoved (false);
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;
    auto state = juce::ValueTree::fromXml (*xml);
    // Early V3 hosts can lack a comparison node.
    if (int (state.getProperty (versionProperty, 0)) == 3 && ! state.getChildWithName (plugkit::ui::ABCompare::stateType).isValid())
        state.appendChild (plugkit::ui::ABCompare::initialState(), nullptr);
    sessionState.restore (state);
    reset();
}

} // namespace noise1

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new noise1::PluginProcessor();
}
