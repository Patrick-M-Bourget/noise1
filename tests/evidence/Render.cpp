// Private pipe protocol for evidence.py. Fixed stereo planar float, native little endian.
#include "noise1/Engine.h"
#ifdef NOISE1_TRACE
#include "Timeline.h"
#endif
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace
{
using namespace noise1;
void require (bool ok)
{
    if (! ok) throw std::runtime_error ("Invalid probe input or incomplete render");
}

int number (std::string_view text, int low, int high)
{
    int v {};
    auto end = text.data() + text.size();
    auto r = std::from_chars (text.data(), end, v);
    require (r.ec == std::errc {} && r.ptr == end && v >= low && v <= high);
    return v;
}

using Audio = std::array<std::vector<float>, 2>;
Audio readAudio (int count)
{
    Audio audio;
    for (auto& ch : audio)
    {
        ch.resize (size_t (count));
        require (std::fread (ch.data(), sizeof (float), ch.size(), stdin) == ch.size());
        for (auto x : ch) require (std::isfinite (x));
    }
    return audio;
}

void process (Engine& engine, Audio& audio, int offset, int count, bool flush = false)
{
    float* data[] { audio[0].data() + offset, audio[1].data() + offset };
    if (flush) engine.flush (data, 2, count);
    else engine.process (data, 2, count);
}
}

int main (int argc, char** argv) try
{
   #ifdef _WIN32
    _setmode (_fileno (stdin), _O_BINARY);
    _setmode (_fileno (stdout), _O_BINARY);
   #endif
    require (argc == 11);
    int rate = number (argv[1], 44100, 192000);
    int n = number (argv[2], 1, rate * 62);
    Settings s;
    s.quality = Quality (number (argv[3], 0, 2));
    s.hum.mode = HumMode (number (argv[4], 0, 3));
    s.hum.frequencyHz = number (argv[5], 40, 100);
    s.hum.depthDb = 30;
    s.hum.harmonics = 4;
    s.denoise.algorithm = Algorithm (number (argv[6], 0, 1));
    s.denoise.amount = number (argv[7], 0, 100) / 100.;
    s.denoise.enabled = s.denoise.amount > 0;
    s.expand = { bool (number (argv[8], 0, 1)), -55, 6, 1.5, 2, 60, 220, 3 };
    int route = number (argv[9], 0, 2);
    int block = number (argv[10], 1, 8193);
    Engine::Bytes profile;
    if (s.denoise.enabled)
    {
        auto capture = readAudio (3 * rate);
        Engine learner;
        learner.setSettings (s);
        learner.prepare (rate, block, 2);
        require (learner.beginLearn (0, 1));
        process (learner, capture, 0, 3 * rate);
        require (learner.acceptLearn (1) && learner.submitLearned());
        profile = learner.saveProfile();
        require (! profile.empty());
    }
    s.globalBypass = route == 2;
    auto target = readAudio (n), noise = readAudio (n);
    require (std::getc (stdin) == EOF);
    auto mix = target;
    for (int c : { 0, 1 })
        for (int i = 0; i < n; ++i)
            mix[c][i] += noise[c][i];
    std::fwrite (profile.data(), 1, profile.size(), stdout);
    auto render = [&] (Audio& audio, bool observe) {
        Engine e;
        e.setSettings (s);
        if (! profile.empty()) require (e.restoreProfile (1, profile));
        e.prepare (rate, block, 2);
        e.setListenRemoved (route == 1);
        const int latency = e.latencySamples(), flush = e.flushSamples();
        require (flush >= latency);
        for (auto& ch : audio) ch.resize (size_t (n + flush));
        for (int i = 0; i < n; i += block)
        {
            int piece = std::min (block, n - i);
            process (e, audio, i, piece);
            if (observe && s.hum.mode == HumMode::adaptive)
                std::fprintf (stderr, "%d %.9g %.9g\n", i + piece, e.soundingHum().frequencyHz, e.humConfidence());
        }
        process (e, audio, n, flush, true);
        if (observe) std::fprintf (stderr, "%d %d %zu\n", latency, flush, profile.size());
        for (auto& ch : audio)
        {
            for (int i = 0; i < latency; ++i) require (ch[i] == 0);
            for (float x : ch) require (std::isfinite (x));
            require (std::fwrite (ch.data() + latency, sizeof (float), size_t (n), stdout) == size_t (n));
        }
    };
   #ifdef NOISE1_TRACE
    timeline::start (timeline::Pass::record);
   #endif
    render (mix, true);
   #ifdef NOISE1_TRACE
    timeline::start (timeline::Pass::replay);
    render (target, false);
    timeline::start (timeline::Pass::replay);
    render (noise, false);
    timeline::start (timeline::Pass::idle);
    std::fprintf (stderr, "%zu %zu %zu\n", timeline::spectral.values.size(), timeline::reduction.values.size(),
                  timeline::sections.values.size());
   #endif
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf (stderr, "%s\n", error.what());
    return 1;
}
