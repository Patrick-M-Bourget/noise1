#include "noise1/Engine.h"

#include "plugkit/NonFinite.h"
#include "plugkit/Units.h"

namespace noise1
{

void Engine::prepare (double sampleRate, int, int)
{
    // A glide of plugkit's time constant, settled once within a millionth of the gain.
    gain.configure (plugkit::glideTimeConstantSeconds * sampleRate, 1.0e-6);
    gain.reset (targetGain());
}

void Engine::setSettings (const Settings& settings)
{
    current = settings;
    gain.setTarget (targetGain());
}

double Engine::tailSecondsFor (const Settings&) { return 0.0; }

int Engine::latencySamplesFor (const Settings&, double) { return 0; }

double Engine::targetGain() const { return current.globalBypass ? 1.0 : plugkit::decibelsToGain (current.outputGainDb); }

void Engine::process (float* const* channels, int numChannels, int numSamples)
{
    // A NaN or infinite input sample plays as silence, before anything reads it: once inside a filter's state, a
    // detector or a feedback loop, one would make every sample after it NaN.
    plugkit::silenceNonFinite ({ channels, numChannels, numSamples });
    for (int i = 0; i < numSamples; ++i)
    {
        const auto g = static_cast<float> (gain.next());
        for (int channel = 0; channel < numChannels; ++channel)
            channels[channel][i] *= g;
    }
}

} // namespace noise1
