#pragma once

#include <plugkit/Biquad.h>
#include <stdexcept>
#include <vector>

// A fresh Engine on each pass. No automation, so Gate's on-share is fixed.
// Spectral scale is the signed correction added to delayed dry.
namespace timeline
{
enum class Pass { idle, record, replay };
inline Pass pass {};
template <class T> struct Tape
{
    std::vector<T> values;
    size_t index {};
    T apply (T value)
    {
        if (pass == Pass::record) values.push_back (value);
        if (pass == Pass::replay) return values.at (index++);
        return value;
    }
    void rewind()
    {
        if (pass == Pass::replay && index != values.size())
            throw std::runtime_error ("Incomplete replay");
        index = 0;
    }
};
inline Tape<float> spectral;
inline Tape<double> reduction, preservation;
inline Tape<plugkit::BiquadCoefficients> sections;
inline float bin (float x) { return spectral.apply (x); }
inline double gate (double x) { return reduction.apply (x); }
inline void bank (plugkit::BiquadCoefficients* data, int count)
{
    for (int i = 0; i < count; ++i)
        data[i] = sections.apply (data[i]);
}
inline void start (Pass next)
{
    spectral.rewind();
    reduction.rewind();
    preservation.rewind();
    sections.rewind();
    pass = next;
}
}
