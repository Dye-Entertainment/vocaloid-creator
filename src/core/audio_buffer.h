#pragma once
#include <cstdint>
#include <vector>

namespace myvoice
{
// Mono floating point audio in the range [-1, 1]. All recording, processing and analysis
// works on mono buffers; stereo only appears at the very end of dialogue rendering.
struct AudioBuffer
{
    std::vector<float> samples;
    int sampleRate = 48000;
};

// Interleaved stereo (left, right, left, right, ...).
struct StereoBuffer
{
    std::vector<float> samples;
    int sampleRate = 48000;
};

inline double DurationSeconds(const AudioBuffer &buffer)
{
    return buffer.sampleRate > 0 ? static_cast<double>(buffer.samples.size()) / buffer.sampleRate
                                 : 0.0;
}

inline double DurationSeconds(const StereoBuffer &buffer)
{
    return buffer.sampleRate > 0
               ? static_cast<double>(buffer.samples.size() / 2) / buffer.sampleRate
               : 0.0;
}
} // namespace myvoice
