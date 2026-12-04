#pragma once
#include "core/audio_buffer.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace myvoice
{
enum class WavSampleFormat
{
    Pcm16,
    Pcm24,
    Float32
};

int BitsPerSample(WavSampleFormat format);
WavSampleFormat WavFormatFromBits(int bits);

// RIFF/WAVE encoding. Supports PCM 8/16/24/32 bit and IEEE float 32/64 bit input with any
// channel count (decoded as a mono mix-down or as stereo), and writes PCM16, PCM24 or float32.
std::vector<uint8_t> EncodeWav(const AudioBuffer &buffer, WavSampleFormat format);
std::vector<uint8_t> EncodeWav(const StereoBuffer &buffer, WavSampleFormat format);
std::optional<AudioBuffer> DecodeWav(const std::vector<uint8_t> &bytes, std::string *error = nullptr);
std::optional<StereoBuffer> DecodeWavStereo(
    const std::vector<uint8_t> &bytes, std::string *error = nullptr
);

bool WriteWavFile(const std::string &path, const AudioBuffer &buffer, WavSampleFormat format);
bool WriteWavFile(const std::string &path, const StereoBuffer &buffer, WavSampleFormat format);
std::optional<AudioBuffer> ReadWavFile(const std::string &path, std::string *error = nullptr);
} // namespace myvoice
