#pragma once
#include "core/audio_buffer.h"

#include <cstddef>
#include <vector>

// Basic DSP building blocks used by the recording pipeline, the dialogue synthesizer and the
// singing preview. Everything operates on mono float buffers and is deterministic.
namespace myvoice::dsp
{
constexpr float SILENCE_DB = -120.0f;

float LinearToDb(float linear);
float DbToLinear(float db);
float PeakLinear(const std::vector<float> &samples);
float PeakDb(const std::vector<float> &samples);
float RmsDb(const std::vector<float> &samples, size_t begin = 0, size_t end = static_cast<size_t>(-1));

// RBJ audio EQ cookbook biquad, transposed direct form II.
struct Biquad
{
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float z1 = 0.0f;
    float z2 = 0.0f;
};

Biquad MakeHighPass(float sample_rate, float frequency, float q = 0.7071f);
Biquad MakeLowPass(float sample_rate, float frequency, float q = 0.7071f);
Biquad MakeBandPass(float sample_rate, float frequency, float q);
Biquad MakeHighShelf(float sample_rate, float frequency, float gain_db, float q = 0.7071f);
Biquad MakePeaking(float sample_rate, float frequency, float gain_db, float q);
float ProcessSample(Biquad &filter, float x);
void ProcessBuffer(Biquad filter, std::vector<float> &samples);

// Removes the mean (constant DC offset). Returns the removed offset.
float RemoveDcOffset(AudioBuffer &buffer);
// Butterworth high/low pass; stages=2 gives 24 dB/octave.
void HighPass(AudioBuffer &buffer, float frequency, int stages = 2);
void LowPass(AudioBuffer &buffer, float frequency, int stages = 2);

struct NoiseReductionResult
{
    float estimatedNoiseDb = SILENCE_DB;
    bool applied = false;
};

// STFT spectral gating. The noise profile is estimated from the quietest frames of the clip
// (recordings always include a little room tone before and after the voice). reduction_db
// caps how far noise-only bins are attenuated so the voice keeps its natural breathiness.
NoiseReductionResult ReduceNoise(AudioBuffer &buffer, float reduction_db, float sensitivity = 1.5f);

// Detects isolated impulsive clicks (much larger second derivative than the local context,
// shorter than ~1.5 ms) and repairs them with cubic interpolation. Returns repaired clicks.
int ReduceClicks(AudioBuffer &buffer, float sensitivity = 1.0f);

struct TrimRange
{
    size_t begin = 0;
    size_t end = 0;
};

// Finds the voiced region; threshold_db is relative to the loudest 20 ms frame.
TrimRange FindSoundRange(const AudioBuffer &buffer, float threshold_db = -40.0f);
// Keeps the voiced region plus padding on both sides.
TrimRange TrimSilence(AudioBuffer &buffer, float threshold_db, float pad_ms);

// Integrated loudness following ITU-R BS.1770 (K-weighting, 400 ms gated blocks). Clips
// shorter than a block are measured as a single block. Returns LUFS.
float MeasureLoudness(const AudioBuffer &buffer);
// Gain to reach target_lufs, limited so the peak never exceeds max_peak_db. Returns gain dB.
float NormalizeLoudness(AudioBuffer &buffer, float target_lufs, float max_peak_db);
float NormalizePeak(AudioBuffer &buffer, float peak_db);
void ApplyGain(std::vector<float> &samples, float gain_db);

struct CompressorSettings
{
    float thresholdDb = -20.0f;
    float ratio = 2.5f;
    float attackMs = 8.0f;
    float releaseMs = 120.0f;
    float kneeDb = 6.0f;
    float makeupDb = 0.0f;
};

// Feed-forward soft-knee compressor. Returns the maximum gain reduction in dB.
float Compress(AudioBuffer &buffer, const CompressorSettings &settings);
// Attenuates sibilant energy above frequency when it exceeds threshold. Returns max reduction.
float DeEss(AudioBuffer &buffer, float frequency, float threshold_db, float max_reduction_db);
void ApplyFades(AudioBuffer &buffer, float fade_in_ms, float fade_out_ms);

// Band-limited windowed-sinc resampler.
AudioBuffer Resample(const AudioBuffer &buffer, int target_rate);

// Frame-wise RMS in dB, frame_size samples per frame, hop samples apart.
std::vector<float> FrameRmsDb(const std::vector<float> &samples, size_t frame_size, size_t hop);
} // namespace myvoice::dsp
