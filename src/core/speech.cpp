#include "core/speech.h"
#include "core/analysis.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace myvoice
{
namespace
{
constexpr float kShortPause = 0.22f;    // , ; :
constexpr float kLongPause = 0.45f;     // . ! ? and line breaks
constexpr float kEllipsisPause = 0.65f; // ... or …
constexpr float kGeminatePause = 0.07f; // the small stop of a doubled consonant ("kitte")
constexpr double kSyllableSeconds = 0.15; // vowel part of a normal syllable at speed 1

bool IsLetter(unsigned char c)
{
    return std::isalpha(c) || c >= 0x80; // keep UTF-8 bytes together with the word
}

bool IsVowelLetter(char c)
{
    switch (std::tolower(static_cast<unsigned char>(c)))
    {
    case 'a':
    case 'e':
    case 'i':
    case 'o':
    case 'u':
        return true;
    default:
        return false;
    }
}

struct Phrase
{
    size_t first = 0; // index of the first syllable in the plan
    size_t count = 0;
    SentenceEnd end = SentenceEnd::Statement;
};

void ApplyIntonation(std::vector<SpeechSyllable> &syllables, const std::vector<Phrase> &phrases, float expressiveness)
{
    const float e = std::clamp(expressiveness, 0.0f, 3.0f);
    for (const auto &phrase : phrases)
    {
        if (phrase.count == 0)
        {
            continue;
        }
        const bool exclaim = phrase.end == SentenceEnd::Exclamation;
        const float range = (exclaim ? 1.4f : 1.0f) * e;
        const float lift = exclaim ? 1.5f * e : 0.0f;
        for (size_t k = 0; k < phrase.count; ++k)
        {
            auto &syllable = syllables[phrase.first + k];
            const float position = phrase.count > 1 ? static_cast<float>(k) / static_cast<float>(phrase.count - 1) : 0.0f;
            // Declination: start a little high and drift down across the phrase.
            float level = lift + range * (1.5f - 3.0f * position);
            if (syllable.wordStart)
            {
                level += 1.0f * range; // small word accent
            }
            syllable.startSemitones = level;
            syllable.endSemitones = level - 0.3f * range;
            if (k + 1 == phrase.count)
            {
                switch (phrase.end)
                {
                case SentenceEnd::Question:
                    syllable.startSemitones = level - 0.5f * range;
                    syllable.endSemitones = level + 5.0f * std::max(0.4f, e);
                    syllable.durationScale *= 1.25f;
                    break;
                case SentenceEnd::Exclamation:
                    syllable.endSemitones = level - 3.0f * range;
                    break;
                case SentenceEnd::Statement:
                    syllable.endSemitones = level - 2.0f * range;
                    break;
                }
            }
        }
    }
}
} // namespace

SpeechPlan PlanSpeech(const std::string &text, const PhonemeSet &set, float expressiveness)
{
    SpeechPlan plan;
    std::vector<Phrase> phrases;
    Phrase phrase;
    auto close_phrase = [&](SentenceEnd end, float pause)
    {
        if (plan.syllables.size() > phrase.first)
        {
            phrase.count = plan.syllables.size() - phrase.first;
            phrase.end = end;
            auto &last = plan.syllables.back();
            last.phraseEnd = true;
            last.durationScale *= 1.5f; // phrase-final lengthening
            last.pauseAfterSeconds = std::max(last.pauseAfterSeconds, pause);
            phrases.push_back(phrase);
        }
        else if (!plan.syllables.empty())
        {
            // Repeated punctuation ("?!", "..."): keep the strongest pause and ending.
            auto &last = plan.syllables.back();
            last.pauseAfterSeconds = std::max(last.pauseAfterSeconds, pause);
            if (!phrases.empty() && end != SentenceEnd::Statement)
            {
                phrases.back().end = end;
            }
        }
        phrase = Phrase{};
        phrase.first = plan.syllables.size();
    };
    auto add_word = [&](const std::string &word)
    {
        bool first = true;
        size_t i = 0;
        while (i < word.size())
        {
            size_t length = 0;
            const std::string id = LongestPhonemeAt(word, i, set, &length);
            if (!id.empty())
            {
                SpeechSyllable syllable;
                syllable.phoneme = id;
                syllable.wordStart = first;
                plan.syllables.push_back(syllable);
                first = false;
                i += length;
                continue;
            }
            const char c = word[i];
            const bool doubled = i + 1 < word.size() && std::tolower(static_cast<unsigned char>(word[i + 1])) == std::tolower(static_cast<unsigned char>(c));
            if (doubled && !IsVowelLetter(c) && !plan.syllables.empty() && !first)
            {
                plan.syllables.back().pauseAfterSeconds += kGeminatePause;
            }
            else
            {
                // Report whole UTF-8 characters, not single bytes.
                size_t length = 1;
                while (i + length < word.size() && (static_cast<unsigned char>(word[i + length]) & 0xC0) == 0x80)
                {
                    ++length;
                }
                plan.unknown.push_back(word.substr(i, length));
                i += length;
                continue;
            }
            ++i;
        }
    };

    std::string word;
    auto flush_word = [&]()
    {
        if (!word.empty())
        {
            add_word(word);
            word.clear();
        }
    };
    for (size_t i = 0; i < text.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        // U+2000..U+206F (curly quotes, dashes, "…") are punctuation, not letters.
        const bool general_punctuation = c == 0xE2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x80;
        if (IsLetter(c) && !general_punctuation)
        {
            word.push_back(static_cast<char>(c));
            continue;
        }
        flush_word();
        if (general_punctuation)
        {
            if (static_cast<unsigned char>(text[i + 2]) == 0xA6) // "…"
            {
                close_phrase(SentenceEnd::Statement, kEllipsisPause);
            }
            i += 2;
        }
        else if (c == '.' && i + 2 < text.size() && text[i + 1] == '.' && text[i + 2] == '.')
        {
            close_phrase(SentenceEnd::Statement, kEllipsisPause);
            i += 2;
        }
        else if (c == '.' || c == '\n')
        {
            close_phrase(SentenceEnd::Statement, kLongPause);
        }
        else if (c == '?')
        {
            close_phrase(SentenceEnd::Question, kLongPause);
        }
        else if (c == '!')
        {
            close_phrase(SentenceEnd::Exclamation, kLongPause);
        }
        else if (c == ',' || c == ';' || c == ':')
        {
            close_phrase(SentenceEnd::Statement, kShortPause);
        }
        // Spaces, hyphens and apostrophes only separate words.
    }
    flush_word();
    close_phrase(SentenceEnd::Statement, 0.0f);
    ApplyIntonation(plan.syllables, phrases, expressiveness);
    return plan;
}

std::string TypeableSpelling(const PhonemeEntry &entry, const PhonemeSet &set)
{
    auto spellings = TypedSpellings(entry);
    // Prefer the friendliest spelling: the display name ("hah") over the bare letters ("haa").
    for (auto it = spellings.rbegin(); it != spellings.rend(); ++it)
    {
        const std::string &spelling = *it;
        const bool letters = std::all_of(spelling.begin(), spelling.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; });
        size_t length = 0;
        if (letters && LongestPhonemeAt(spelling, 0, set, &length) == entry.id && length == spelling.size())
        {
            return spelling;
        }
    }
    return entry.id;
}

std::string ExampleFromPhonemes(const PhonemeSet &set, const std::vector<std::string> &ids, bool sentence, size_t max_syllables)
{
    std::vector<std::string> words;
    // Spread the picks over the list so the example is not just the first row.
    const size_t count = std::min(ids.size(), max_syllables);
    for (size_t k = 0; k < count; ++k)
    {
        const size_t index = count == ids.size() ? k : k * ids.size() / count;
        if (const PhonemeEntry *entry = FindEntry(set, ids[index]))
        {
            words.push_back(TypeableSpelling(*entry, set));
        }
    }
    std::string text;
    for (size_t k = 0; k < words.size(); ++k)
    {
        if (k > 0)
        {
            text += sentence && words.size() > 4 && k == words.size() / 2 ? ", " : " ";
        }
        text += words[k];
    }
    if (sentence && !text.empty())
    {
        text += ".";
    }
    return text;
}

float NaturalSpeakingPitch(const std::vector<const SingingSample *> &samples, float fallback)
{
    std::vector<float> pitches;
    for (const auto *sample : samples)
    {
        if (!sample)
        {
            continue;
        }
        float hz = sample->meanPitchHz;
        if (hz <= 0.0f && !sample->pitch.empty())
        {
            hz = MedianPitch(sample->pitch);
        }
        if (hz > 50.0f && hz < 1100.0f)
        {
            pitches.push_back(hz);
        }
    }
    if (pitches.empty())
    {
        return fallback;
    }
    std::nth_element(pitches.begin(), pitches.begin() + pitches.size() / 2, pitches.end());
    return pitches[pitches.size() / 2];
}

SingingRender RenderSpeech(const SpeechPlan &plan, const SpeechSettings &settings, float base_hz, const SampleProvider &provider, int output_rate)
{
    SingingRender render;
    render.audio.sampleRate = output_rate;
    const double speed = std::clamp(static_cast<double>(settings.speed), 0.3, 3.0);
    const double pause_scale = std::clamp(static_cast<double>(settings.pauseScale), 0.0, 4.0);
    const double base = std::clamp(base_hz, 50.0f, 1000.0f) * std::pow(2.0, settings.pitchSemitones / 12.0);
    constexpr double kMaxConsonant = 0.12;
    constexpr double kLeadIn = 0.3;

    // Lay out the timeline first so the output buffer has the right size.
    struct Placed
    {
        const SingingSample *sample = nullptr;
        double vowelStart = 0.0;
        double duration = 0.0;
    };
    std::vector<Placed> placed;
    std::vector<std::string> missing;
    double cursor = kLeadIn;
    for (const auto &syllable : plan.syllables)
    {
        Placed p;
        p.sample = provider(syllable.phoneme);
        if (!p.sample || p.sample->audio.samples.empty())
        {
            if (std::find(missing.begin(), missing.end(), syllable.phoneme) == missing.end())
            {
                missing.push_back(syllable.phoneme);
            }
            p.sample = nullptr;
        }
        double consonant = 0.0;
        if (p.sample)
        {
            consonant = std::clamp((p.sample->timing.vowelStartMs - p.sample->timing.offsetMs) / 1000.0, 0.0, kMaxConsonant);
        }
        p.vowelStart = cursor + consonant;
        p.duration = kSyllableSeconds * syllable.durationScale / speed;
        if (syllable.phoneme == "n")
        {
            p.duration *= 0.7; // the moraic N is short in connected speech
        }
        placed.push_back(p);
        render.noteStartSeconds.push_back(static_cast<float>(p.vowelStart));
        cursor = p.vowelStart + p.duration + syllable.pauseAfterSeconds * pause_scale / speed;
    }
    if (!missing.empty())
    {
        render.warnings.push_back(MissingRecordingsWarning(missing, "skipped as a short silence"));
    }
    std::vector<float> out(static_cast<size_t>((cursor + 0.8) * output_rate), 0.0f);

    double previous_end_hz = 0.0;
    for (size_t i = 0; i < plan.syllables.size(); ++i)
    {
        const auto &syllable = plan.syllables[i];
        const auto &p = placed[i];
        const double start_hz = base * std::pow(2.0, syllable.startSemitones / 12.0);
        const double end_hz = base * std::pow(2.0, syllable.endSemitones / 12.0);
        if (!p.sample)
        {
            previous_end_hz = 0.0;
            continue;
        }
        // Glide from where the previous syllable ended unless a pause separated them.
        const double glide_from = previous_end_hz;
        const double duration = p.duration;
        auto hz_at = [=](double t)
        {
            const double x = std::clamp(t / std::max(1e-3, duration), 0.0, 1.0);
            double hz = start_hz * std::pow(end_hz / start_hz, x);
            constexpr double glide = 0.04;
            if (glide_from > 0.0 && t < glide)
            {
                const double g = t / glide;
                hz = glide_from * std::pow(hz / glide_from, g * g * (3.0 - 2.0 * g));
            }
            return static_cast<float>(hz);
        };
        SyllableRenderOptions options;
        options.gain = settings.volume;
        options.crossfadeMs = settings.crossfadeMs;
        options.maxConsonantSeconds = kMaxConsonant;
        options.releaseFraction = syllable.phraseEnd ? 0.35 : 0.15;
        RenderSyllable(out, *p.sample, output_rate, p.vowelStart, duration, hz_at, options);
        previous_end_hz = syllable.pauseAfterSeconds > 0.1f ? 0.0 : end_hz;
    }
    NormalizePeak(out, 0.95f);
    render.audio.samples = std::move(out);
    return render;
}
} // namespace myvoice
