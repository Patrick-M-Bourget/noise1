#include "../plugin/TemporaryProcessor.h"
#include "plugkit/test/EditorHarness.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

#if JUCE_MAC
#include <malloc/malloc.h>
#include <time.h>
#endif

namespace
{
struct Distribution
{
    double median, p95, p99, maximum;
    int misses;
};

Distribution distribution (std::vector<double> times, double deadline)
{
    std::sort (times.begin(), times.end());
    auto rank = [&] (size_t p) { return times[(times.size() * p + 99) / 100 - 1]; };
    return { rank (50), rank (95), rank (99), times.back(),
             int (times.end() - std::upper_bound (times.begin(), times.end(), deadline)) };
}

// Live heap delta on this machine. Measure before editor creation separately.
long long heap()
{
   #if JUCE_MAC
    malloc_statistics_t stats {};
    malloc_zone_statistics (nullptr, &stats);
    return static_cast<long long> (stats.size_in_use);
   #else
    return 0; // unavailable
   #endif
}

using Clock = std::chrono::steady_clock;
using namespace noise1;

void measure (Quality quality, int rate, int block, bool open, bool aggregate)
{
    const int count = aggregate ? (quality == Quality::live ? 8 : 4) : 1;
    const int channels = quality == Quality::live && aggregate ? 1 : 2;
    const int hop = quality == Quality::live ? 0 : quality == Quality::monitor ? 512 : 2048;
    const double deadline = 1e6 * block / rate;
    std::vector<std::unique_ptr<host::TemporaryProcessor>> processors;
    std::vector<std::unique_ptr<juce::AudioProcessorEditor>> editors;
    for (int i = 0; i < count; ++i)
    {
        auto& p = *processors.emplace_back (std::make_unique<host::TemporaryProcessor>());
        p.setPlayConfigDetails (channels, channels, rate, block);
        p.requestQuality (quality);
        auto set = [&] (const char* id, float v) { p.parameterState().getParameter (id)->setValueNotifyingHost (v); };
        for (auto id : { "hum_enabled", "hum_mode", "hum_harmonics", "expand_enabled", "denoise_enabled" })
            set (id, 1);
    }
    const auto initial = heap();
    for (auto& p : processors)
        p->prepareToPlay (rate, block);
    const auto prepared = (heap() - initial) / count;
    if (open)
    {
        auto& editor = editors.emplace_back (processors.front()->createEditor());
        editor->addToDesktop (0);
        editor->setVisible (true);
        harness::settle (200);
    }
    const int warm = (10 * rate + block - 1) / block;
    const int n = (60 * rate + block - 1) / block;
    std::atomic<int> progress { -warm };
    std::atomic<bool> done { false };
    std::atomic<bool> valid { true };
    if (hop)
        for (auto& p : processors) REQUIRE (p->learn());
    std::thread audio ([&] {
        std::vector<juce::AudioBuffer<float>> buffers;
        for (int i = 0; i < count; ++i)
            buffers.emplace_back (channels, block);
        juce::MidiBuffer midi;
        std::vector<double> times;
        times.reserve (size_t (n));
       #if JUCE_MAC
        // The extra clock reads enclose the original elapsed-time interval.
        // A deadline miss always counts, even when thread CPU is below budget.
        std::vector<double> cpu;
        cpu.reserve (size_t (n));
        int elapsedOnly = 0, hopMisses = 0;
       #endif
        const auto start = Clock::now();
        long long base = 0;
        double burst = 0;
        unsigned seed = 20261217;
        int gaps = 0;
        for (int i = -warm; i < 3 * n; ++i)
        {
            if (aggregate)
                std::this_thread::sleep_until (start + std::chrono::duration<double> ((i + warm) * deadline / 1e6));
            if (! i) base = heap();
            for (int j = 0; j < block; ++j)
            {
                seed = 1664525u * seed + 1013904223u;
                const auto x = float (std::sin ((double (i) * block + j) * 377 / rate)) * 0.05f + float (seed >> 8) * 2e-9f;
                for (auto& b : buffers)
                    for (int c = 0; c < channels; ++c)
                        b.setSample (c, j, x);
            }
           #if JUCE_MAC
            const auto cpuStart = aggregate ? clock_gettime_nsec_np (CLOCK_THREAD_CPUTIME_ID) : 0;
           #endif
            const auto before = Clock::now();
            for (int k = 0; k < count; ++k)
                processors[size_t (k)]->processBlock (buffers[size_t (k)], midi);
            const auto us = std::chrono::duration<double, std::micro> (Clock::now() - before).count();
           #if JUCE_MAC
            if (aggregate && i >= 0)
            {
                const auto used = double (clock_gettime_nsec_np (CLOCK_THREAD_CPUTIME_ID) - cpuStart) / 1000.;
                cpu.push_back (used);
                if (us > deadline)
                {
                    if (used <= deadline) ++elapsedOnly;
                    if (hop && ((i + warm + 1) * block) % hop == 0) ++hopMisses;
                }
            }
           #endif
            progress = i;
            if (i < 0) continue;
            times.push_back (us);
            if (hop && ((i + warm + 1) * block) % hop == 0) burst = std::max (burst, us);
            for (const auto& b : buffers)
                for (int c = 0; c < channels; ++c)
                {
                    const auto peak = b.getMagnitude (c, 0, block);
                    if (! std::isfinite (peak)) valid = false;
                    if (peak <= 0) ++gaps;
                }
            if ((i + 1) % n == 0)
            {
                const auto growth = heap() - base;
                auto d = distribution (times, deadline);
                std::printf ("COST,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%lld,%lld\n",
                             rate, block, channels, int (quality), count, int (open), (i + 1) / n, hop * 2, n,
                             d.median, d.p95, d.p99, d.maximum, burst, d.misses, gaps, prepared, growth);
               #if JUCE_MAC
                if (aggregate)
                {
                    auto thread = distribution (cpu, deadline);
                    std::printf ("THREAD,%d,%d,%d,%.3f,%.3f,%d,%d,%d\n", int (quality), int (open), (i + 1) / n,
                                 thread.p99, thread.maximum, thread.misses, elapsedOnly, hopMisses);
                    if (thread.maximum <= 0 || elapsedOnly > d.misses || hopMisses > d.misses) valid = false;
                    cpu.clear();
                    elapsedOnly = hopMisses = 0;
                }
               #endif
                std::fflush (stdout);
                times.clear();
                burst = 0;
                gaps = 0;
            }
        }
        done = true;
    });
    int next = 0, swaps = 0;
    while (! done)
    {
        harness::settle (10);
        if (hop && progress >= next && ! done)
        {
            for (auto& p : processors)
            {
                if (! p->display().profile) valid = false;
                if (! p->learn()) valid = false;
            }
            ++swaps;
            next += 6 * rate / block;
        }
    }
    audio.join();
    std::printf ("SWAPS,%d,%d,%d,%d,%d,%d\n", rate, block, int (quality), count, int (open), swaps);
    CHECK (valid.load());
    if (hop) CHECK (swaps >= 29);
}

TEST_CASE ("Synchronized processor cost", "[.aggregate]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    for (bool open : { false, true })
        for (auto q : { Quality::live, Quality::monitor, Quality::studio })
            measure (q, 48000, 128, open, true);
}

TEST_CASE ("Single processor sweep", "[.sweep-cost]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    for (int rate : { 44100, 48000, 88200, 96000, 176400, 192000 })
        for (auto q : { Quality::live, Quality::monitor, Quality::studio })
            for (int block : { 64, 128, 512 })
                for (bool open : { false, true })
                    measure (q, rate, block, open, false);
}

TEST_CASE ("Callback distribution counts overruns and uses nearest rank")
{
    auto result = distribution ({ 3, 1, 4, 2 }, 3);
    CHECK (result.misses == 1);
    CHECK (result.median == 2);
    CHECK (result.p99 == 4);
    CHECK (result.maximum == 4);
}
}
