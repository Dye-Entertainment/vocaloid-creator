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
    std::vector<PitchFrame> pitch;
};

// Returns the sample for a phoneme id, or nullptr if the bank has none.
using SampleProvider = std::function<const SingingSample *(const std::string &phoneme_id)>;

struct SingingRender
{
    AudioBuffer audio;
    std::vector<std::string> warnings;
    std::vector<float> noteStartSeconds;
};

SingingRender RenderSinging(
    const std::vector<SingingNote> &notes, const SingingSettings &settings,
    const SampleProvider &provider, int output_rate
);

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
