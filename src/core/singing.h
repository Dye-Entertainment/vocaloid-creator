#pragma once
#include "core/analysis.h"
#include "core/audio_buffer.h"
#include "core/phoneme_set.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// EXPERIMENTAL singing preview.
//
// This is a concatenative preview, not a singing synthesizer: it pitch-shifts the recorded
// (spoken) samples with TD-PSOLA, loops the vowel sustain region to fill each note, adds vibrato
// and portamento and cross-fades notes. Spoken CV samples carry no singing-specific information
// (breath support, vowel modification, register, dynamics), so results sound robotic. The real
// synthesis engine is meant to live behind the same SampleProvider/SingingNote interfaces and can
// be replaced independently of the voicebank creator (see docs/architecture.md).
namespace myvoice
{
struct SingingNote
{
    std::string lyric;  // phoneme id from the voicebank ("ka"), or "-" for a rest
    int midiNote = 60;  // 60 = C4
    float beats = 1.0f;
    float velocity = 1.0f;
};

struct SingingSettings
{
    float tempoBpm = 110.0f;
    float vibratoDepthCents = 35.0f;
    float vibratoRateHz = 5.5f;
    float vibratoDelayMs = 280.0f;
    float portamentoMs = 70.0f;
    float crossfadeMs = 35.0f;
    float volume = 0.9f;
    int transpose = 0;
};

struct SingingSample
{
    AudioBuffer audio;
    SampleTiming timing;
    std::vector<PitchFrame> pitch; // TrackPitch() of audio; empty = unknown (PSOLA uses a nominal period)
    float meanPitchHz = 0.0f;      // natural speaking pitch of the take, 0 = unknown
    std::string source;            // which take/processing this was loaded from (cache key)
};

// Returns the sample for a phoneme id, or nullptr if the bank has none.
using SampleProvider = std::function<const SingingSample *(const std::string &phoneme_id)>;

struct SingingRender
{
    AudioBuffer audio;
    std::vector<std::string> warnings;
    std::vector<float> noteStartSeconds;
};

// One warning naming every phoneme that has no recording ("No recording yet for: ka, ki ...").
std::string MissingRecordingsWarning(const std::vector<std::string> &phonemes, const char *effect);

SingingRender RenderSinging(
    const std::vector<SingingNote> &notes, const SingingSettings &settings,
    const SampleProvider &provider, int output_rate
);

struct SyllableRenderOptions
{
    float gain = 1.0f;
    float crossfadeMs = 35.0f;
    double maxConsonantSeconds = 0.25; // longer consonant parts are cut at the front
    double releaseFraction = 0.3;      // at most this share of the note plays the sample's tail
};

// Shared by the singing and speaking previews: adds one syllable to `out` (at output_rate). The
// consonant is copied unshifted *before* start_seconds; the vowel starts at start_seconds, lasts
// duration_seconds (looping the sustain region if needed) and follows hz_at(seconds into the
// vowel) with TD-PSOLA. Returns the length of the consonant part in seconds.
double RenderSyllable(
    std::vector<float> &out, const SingingSample &sample, int output_rate, double start_seconds,
    double duration_seconds, const std::function<float(double)> &hz_at, const SyllableRenderOptions &options
);
// Scales the samples down so the peak does not exceed `ceiling` (never boosts).
void NormalizePeak(std::vector<float> &samples, float ceiling);

// How an entry can be typed in lyrics or sentences, best first: the id ("ka"), the id without
// separators ("h_aa" -> "haa") and the display name when it is plain letters ("h_aa" -> "hah",
// "s_iy" -> "see"). Lower case.
std::vector<std::string> TypedSpellings(const PhonemeEntry &entry);

// Longest phoneme of the set that matches `word` at `position` (case-insensitive, using
// TypedSpellings); returns its id, or empty if none. *match_length receives the number of
// characters consumed (which can differ from the id's length).
std::string LongestPhonemeAt(const std::string &word, size_t position, const PhonemeSet &set, size_t *match_length = nullptr);

// Splits romanised lyrics into phoneme ids of the set (greedy longest match per word).
std::vector<std::string> LyricsToPhonemes(
    const std::string &lyrics, const PhonemeSet &set, std::vector<std::string> *unknown
);
// Gives every phoneme a note following a simple melodic pattern starting at base_midi.
std::vector<SingingNote> AutoMelody(const std::vector<std::string> &phonemes, int base_midi);

// Text score: one note per line "lyric note beats" e.g. "ka C4 1", "- 0 0.5" for a rest.
std::vector<SingingNote> ParseScore(const std::string &text, std::vector<std::string> *errors);
std::string FormatScore(const std::vector<SingingNote> &notes);

std::optional<int> NoteNameToMidi(const std::string &name);
std::string MidiToNoteName(int midi);
float MidiToHz(float midi);
} // namespace myvoice
