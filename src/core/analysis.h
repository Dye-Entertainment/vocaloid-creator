#pragma once
#include "core/audio_buffer.h"
#include "core/phoneme_set.h"

#include <string>
#include <vector>

namespace myvoice
{
struct PitchFrame
{
    float timeSeconds = 0.0f;
    float frequencyHz = 0.0f; // 0 when unvoiced
    float confidence = 0.0f;  // 1 - YIN aperiodicity
    float levelDb = -120.0f;
};

// YIN fundamental frequency estimation (de Cheveigné & Kawahara 2002) on a 16 kHz copy of
// the signal, 10 ms hop. Range 60-1100 Hz.
std::vector<PitchFrame> TrackPitch(const AudioBuffer &buffer, float hop_seconds = 0.01f);
float MedianPitch(const std::vector<PitchFrame> &frames, float min_confidence = 0.6f);

// Streaming voice activity detector used for automatic recording. It tracks the noise floor
// adaptively and reports speech when the short-term level is clearly above it.
class VoiceActivityDetector
{
  public:
    void Reset();
    // Feed a block of samples; returns true while voice is active.
    bool Process(const float *samples, size_t count, int sample_rate);
    [[nodiscard]] float NoiseFloorDb() const
    {
        return noiseFloorDb;
    }
    [[nodiscard]] float LevelDb() const
    {
        return levelDb;
    }
    [[nodiscard]] bool Active() const
    {
        return active;
    }
    float onsetMarginDb = 12.0f;
    float releaseMarginDb = 7.0f;
    float minimumSpeechDb = -52.0f;

  private:
    float noiseFloorDb = -70.0f;
    float levelDb = -120.0f;
    bool active = false;
    bool initialized = false;
    float hangoverSeconds = 0.0f;
};

struct Formants
{
    float f1 = 0.0f;
    float f2 = 0.0f;
    bool valid = false;
};

// LPC envelope peak picking on a segment resampled to 11 kHz.
Formants EstimateFormants(const AudioBuffer &buffer, size_t begin, size_t end);

enum class IssueSeverity
{
    Info,
    Warning,
    Error
};

struct QualityIssue
{
    IssueSeverity severity = IssueSeverity::Info;
    std::string code;
    std::string message;
};

enum class Verdict
{
    Accepted,
    NeedsReview,
    Rejected
};

struct PronunciationCheck
{
    float confidence = 0.0f;       // 0..1 overall
    float vowelConfidence = 0.0f;  // formant match of the expected vowel
    float consonantConfidence = 0.0f;
    float measuredF1 = 0.0f;
    float measuredF2 = 0.0f;
    std::string closestVowel;
    std::string explanation;
    bool evaluated = false;
};

struct QualityReport
{
    float durationSeconds = 0.0f;
    float peakDb = -120.0f;
    float rmsDb = -120.0f;         // over the voiced region
    float loudnessLufs = -120.0f;
    float noiseFloorDb = -120.0f;
    float snrDb = 0.0f;
    int clippedSamples = 0;
    bool voiceDetected = false;
    float voiceStartSeconds = 0.0f;
    float voiceEndSeconds = 0.0f;
    float voicedSeconds = 0.0f;
    float meanPitchHz = 0.0f;
    float pitchStabilityCents = 0.0f;
    bool cutOffStart = false;
    bool cutOffEnd = false;
    PronunciationCheck pronunciation;
    int score = 0; // 0..100
    Verdict verdict = Verdict::Rejected;
    std::vector<QualityIssue> issues;
};

struct AnalysisOptions
{
    const PhonemeEntry *entry = nullptr;
    const PhonemeSet *phonemeSet = nullptr;
    float minimumVoicedSeconds = 0.25f;
    float maximumSeconds = 8.0f;
    bool checkPronunciation = true;
};

QualityReport AnalyzeRecording(const AudioBuffer &buffer, const AnalysisOptions &options);
PronunciationCheck CheckPronunciation(
    const AudioBuffer &buffer, const PhonemeEntry &entry, const PhonemeSet &set
);

const char *ToString(Verdict verdict);
std::string SummarizeReport(const QualityReport &report);

// When a take may be saved without the user pressing Accept. Takes below the thresholds stay
// in review (or are retried in hands-free mode) so poor recordings never end up in the bank.
struct AutoSavePolicy
{
    int minQualityPercent = 80;       // QualityReport::score
    int minPronunciationPercent = 60; // PronunciationCheck::confidence, when it was evaluated
};

struct AutoSaveDecision
{
    bool save = false;
    std::string reason; // why it was (not) saved, for the UI
};

AutoSaveDecision DecideAutoSave(const QualityReport &report, const AutoSavePolicy &policy);

// Sample timing for synthesis, in milliseconds from the start of the (processed) sample.
// Mirrors the UTAU oto.ini fields so banks can also be exported to UTAU-compatible tools.
struct SampleTiming
{
    float offsetMs = 0.0f;        // where the sound begins
    float consonantEndMs = 0.0f;  // end of the fixed (non-stretchable) consonant region
    float vowelStartMs = 0.0f;    // voicing/vowel onset (preutterance point)
    float sustainStartMs = 0.0f;  // start of the stable, loopable vowel region
    float sustainEndMs = 0.0f;
    float endMs = 0.0f;           // where the useful sound ends
    float overlapMs = 0.0f;       // cross-fade length with the previous note
    bool manual = false;          // edited by the user, never overwritten automatically
};

SampleTiming EstimateTiming(const AudioBuffer &buffer, const PhonemeEntry *entry);
} // namespace myvoice
