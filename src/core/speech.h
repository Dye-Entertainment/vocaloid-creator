#pragma once
#include "core/phoneme_set.h"
#include "core/singing.h"

#include <string>
#include <vector>

// EXPERIMENTAL speaking preview.
//
// Turns a typed sentence (romanised syllables of the voicebank's sound set) into speech by
// joining the recorded syllables at a natural speaking length. Instead of notes it applies a
// simple intonation model: the pitch starts slightly high and drifts down over each phrase
// (declination), the first syllable of a word gets a small accent, statements fall at the end,
// questions rise and exclamations are higher and livelier. Punctuation becomes pauses. It uses
// the same TD-PSOLA syllable renderer as the singing preview, so it is a preview, not a
// text-to-speech engine.
namespace myvoice
{
struct SpeechSettings
{
    float speed = 1.0f;          // 0.5 (slow) .. 2.0 (fast)
    float pitchSemitones = 0.0f; // shift relative to the voice's natural pitch
    float expressiveness = 1.0f; // 0 = monotone, 1 = normal, 2 = very lively
    float pauseScale = 1.0f;     // multiplies the pauses for punctuation
    float volume = 0.9f;
    float crossfadeMs = 20.0f;
};

enum class SentenceEnd
{
    Statement,
    Question,
    Exclamation
};

struct SpeechSyllable
{
    std::string phoneme;
    bool wordStart = false;
    bool phraseEnd = false;      // last syllable before a punctuation pause or the end
    float durationScale = 1.0f;  // relative to the normal syllable length
    float startSemitones = 0.0f; // intonation relative to the base pitch
    float endSemitones = 0.0f;
    float pauseAfterSeconds = 0.0f; // at speed 1 and pause scale 1
};

struct SpeechPlan
{
    std::vector<SpeechSyllable> syllables;
    std::vector<std::string> unknown; // text fragments that are not in the sound set
};

// Splits the sentence into syllables (greedy longest match per word, like the singing lyrics),
// adds pauses for punctuation (, ; : short, . ! ? and line breaks long, ... longer), a short
// stop for doubled consonants ("kitte") and the intonation contour.
SpeechPlan PlanSpeech(const std::string &text, const PhonemeSet &set, float expressiveness);

// How to type a phoneme so PlanSpeech/LyricsToPhonemes read it back as the same entry
// ("ka", "hah" for the English "h_aa"). Falls back to the id.
std::string TypeableSpelling(const PhonemeEntry &entry, const PhonemeSet &set);

// A short example text that only uses the given phonemes (ids), one syllable per word so the
// text cannot be split differently: "ka sa ta, na ha ma." With sentence = false there is no
// punctuation (singing lyrics). Empty when ids is empty.
std::string ExampleFromPhonemes(const PhonemeSet &set, const std::vector<std::string> &ids, bool sentence, size_t max_syllables = 12);

// The natural speaking pitch of the voicebank: the median of the samples' mean pitch.
// Returns `fallback` when no sample has pitch information.
float NaturalSpeakingPitch(const std::vector<const SingingSample *> &samples, float fallback = 160.0f);

// Renders the plan. base_hz is the speaking pitch before settings.pitchSemitones is applied.
// noteStartSeconds of the result holds the vowel onset of every syllable.
SingingRender RenderSpeech(
    const SpeechPlan &plan, const SpeechSettings &settings, float base_hz, const SampleProvider &provider,
    int output_rate
);
} // namespace myvoice
