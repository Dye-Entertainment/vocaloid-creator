#include "core/singing.h"
#include "core/dsp.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace myvoice
{
namespace
{
std::string Lower(std::string text)
{
    for (auto &c : text)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::optional<int> ParseInt(const std::string &text)
{
    if (text.empty())
    {
        return std::nullopt;
    }
    char *end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != '\0' || value < -1000 || value > 1000)
    {
        return std::nullopt;
    }
    return static_cast<int>(value);
}

struct PitchMark
{
    double position = 0.0; // sample index
    double period = 0.0;   // samples
};

// Pitch marks every local period through the voiced part of the sample; unvoiced stretches use
// a nominal 5 ms period so PSOLA degrades to plain overlap-add there.
std::vector<PitchMark> BuildPitchMarks(const SingingSample &sample, double begin, double end)
{
    std::vector<PitchMark> marks;
    const double sr = sample.audio.sampleRate;
    const auto &frames = sample.pitch;
    auto period_at = [&](double position)
    {
        const double t = position / sr;
        const PitchFrame *best = nullptr;
        double distance = 1e9;
        for (const auto &f : frames)
        {
            const double d = std::fabs(f.timeSeconds - t);
            if (d < distance)
            {
                distance = d;
                best = &f;
            }
        }
        if (best && best->frequencyHz > 50.0f && best->confidence > 0.5f && distance < 0.03)
        {
            return sr / best->frequencyHz;
        }
        return sr * 0.005;
    };
    double position = std::max(0.0, begin);
    while (position < end)
    {
        const double period = std::clamp(period_at(position), sr / 1100.0, sr / 50.0);
        // Snap to the strongest peak within a quarter period for more stable grains.
        double snapped = position;
        float best_value = -1.0f;
        const double radius = period * 0.25;
        for (double p = position - radius; p <= position + radius; p += 1.0)
        {
            const long index = static_cast<long>(p);
            if (index >= 0 && index < static_cast<long>(sample.audio.samples.size()))
            {
                const float v = std::fabs(sample.audio.samples[index]);
                if (v > best_value)
                {
                    best_value = v;
                    snapped = static_cast<double>(index);
                }
            }
        }
        if (!marks.empty() && snapped <= marks.back().position + period * 0.5)
        {
            snapped = position;
        }
        marks.push_back({snapped, period});
        position = snapped + period;
    }
    return marks;
}

const PitchMark &NearestMark(const std::vector<PitchMark> &marks, double position)
{
    auto it = std::lower_bound(marks.begin(), marks.end(), position, [](const PitchMark &m, double p) { return m.position < p; });
    if (it == marks.end())
    {
        return marks.back();
    }
    if (it != marks.begin() && std::fabs((it - 1)->position - position) < std::fabs(it->position - position))
    {
        return *(it - 1);
    }
    return *it;
}
} // namespace

float MidiToHz(float midi)
{
    return 440.0f * std::pow(2.0f, (midi - 69.0f) / 12.0f);
}

std::optional<int> NoteNameToMidi(const std::string &name)
{
    if (name.empty())
    {
        return std::nullopt;
    }
    if (std::isdigit(static_cast<unsigned char>(name[0])) || name[0] == '-')
    {
        return ParseInt(name);
    }
    static const int offsets[] = {9, 11, 0, 2, 4, 5, 7}; // A B C D E F G
    const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    if (letter < 'A' || letter > 'G')
    {
        return std::nullopt;
    }
    int semitone = offsets[letter - 'A'];
    size_t i = 1;
    while (i < name.size() && (name[i] == '#' || name[i] == 'b'))
    {
        semitone += name[i] == '#' ? 1 : -1;
        ++i;
    }
    if (i >= name.size())
    {
        return std::nullopt;
    }
    const auto octave = ParseInt(name.substr(i));
    if (!octave)
    {
        return std::nullopt;
    }
    return (*octave + 1) * 12 + semitone;
}

std::string MidiToNoteName(int midi)
{
    static const char *names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int octave = midi / 12 - 1;
    return std::string(names[((midi % 12) + 12) % 12]) + std::to_string(octave);
}

std::vector<std::string> TypedSpellings(const PhonemeEntry &entry)
{
    std::vector<std::string> spellings;
    auto add = [&](const std::string &text)
    {
        if (!text.empty() && std::find(spellings.begin(), spellings.end(), text) == spellings.end())
        {
            spellings.push_back(text);
        }
    };
    const std::string id = Lower(entry.id);
    add(id);
    std::string letters;
    for (const char c : id)
    {
        if (std::isalpha(static_cast<unsigned char>(c)))
        {
            letters.push_back(c);
        }
    }
    add(letters);
    std::string display;
    bool plain = !entry.display.empty();
    for (const char c : entry.display)
    {
        if (std::isalpha(static_cast<unsigned char>(c)))
        {
            display.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        else if (c != ' ')
        {
            plain = false;
        }
    }
    if (plain)
    {
        add(display);
    }
    return spellings;
}

std::string LongestPhonemeAt(const std::string &word, size_t position, const PhonemeSet &set, size_t *match_length)
{
    const std::string w = Lower(word);
    std::string best;
    size_t best_length = 0;
    bool best_is_id = false;
    for (const auto &entry : set.entries)
    {
        const auto spellings = TypedSpellings(entry);
        for (size_t k = 0; k < spellings.size(); ++k)
        {
            const std::string &spelling = spellings[k];
            if (w.compare(position, spelling.size(), spelling) != 0)
            {
                continue;
            }
            // Longer matches win; on a tie an exact id beats another entry's alias.
            const bool is_id = k == 0;
            if (spelling.size() > best_length || (spelling.size() == best_length && is_id && !best_is_id))
            {
                best = entry.id;
                best_length = spelling.size();
                best_is_id = is_id;
            }
        }
    }
    if (match_length)
    {
        *match_length = best_length;
    }
    return best;
}

std::string MissingRecordingsWarning(const std::vector<std::string> &phonemes, const char *effect)
{
    std::string list;
    for (const auto &id : phonemes)
    {
        list += (list.empty() ? "" : ", ") + id;
    }
    return "No recording yet for: " + list + " (" + effect + "). Record them in the Recording Studio.";
}

std::vector<std::string> LyricsToPhonemes(const std::string &lyrics, const PhonemeSet &set, std::vector<std::string> *unknown)
{
    std::vector<std::string> result;
    std::string word;
    auto flush = [&]()
    {
        const std::string w = Lower(word);
        word.clear();
        size_t i = 0;
        while (i < w.size())
        {
            size_t length = 0;
            const std::string best = LongestPhonemeAt(w, i, set, &length);
            if (best.empty())
            {
                if (unknown)
                {
                    unknown->push_back(w.substr(i, 1));
                }
                ++i;
                continue;
            }
            result.push_back(best);
            i += length;
        }
    };
    for (const char c : lyrics)
    {
        if (std::isspace(static_cast<unsigned char>(c)) || c == '-' || c == ',' || c == '.' || c == '\'')
        {
            if (!word.empty())
            {
                flush();
            }
        }
        else
        {
            word.push_back(c);
        }
    }
    if (!word.empty())
    {
        flush();
    }
    return result;
}

std::vector<SingingNote> AutoMelody(const std::vector<std::string> &phonemes, int base_midi)
{
    static const int pattern[] = {0, 2, 4, 5, 7, 5, 4, 2, 0, 4, 7, 12, 7, 4};
    std::vector<SingingNote> notes;
    for (size_t i = 0; i < phonemes.size(); ++i)
    {
        SingingNote note;
        note.lyric = phonemes[i];
        note.midiNote = base_midi + pattern[i % (sizeof(pattern) / sizeof(pattern[0]))];
        note.beats = (i + 1) % 4 == 0 ? 2.0f : 1.0f;
        notes.push_back(note);
    }
    return notes;
}

std::vector<SingingNote> ParseScore(const std::string &text, std::vector<std::string> *errors)
{
    std::vector<SingingNote> notes;
    std::istringstream stream(text);
    std::string line;
    int line_number = 0;
    while (std::getline(stream, line))
    {
        ++line_number;
        const size_t comment = line.find('#');
        if (comment != std::string::npos && comment == line.find_first_not_of(" \t"))
        {
            continue;
        }
        std::istringstream fields(line);
        std::string lyric;
        std::string note_name;
        float beats = 1.0f;
        if (!(fields >> lyric))
        {
            continue;
        }
        SingingNote note;
        note.lyric = lyric;
        if (fields >> note_name)
        {
            if (lyric == "-" || lyric == "r" || lyric == "R")
            {
                note.lyric = "-";
                note.midiNote = 0;
            }
            else if (auto midi = NoteNameToMidi(note_name))
            {
                note.midiNote = *midi;
            }
            else if (errors)
            {
                errors->push_back("line " + std::to_string(line_number) + ": unknown note '" + note_name + "'");
                continue;
            }
            if (fields >> beats)
            {
                note.beats = std::clamp(beats, 0.0625f, 32.0f);
            }
        }
        notes.push_back(note);
    }
    return notes;
}

std::string FormatScore(const std::vector<SingingNote> &notes)
{
    std::ostringstream out;
    for (const auto &note : notes)
    {
        out << note.lyric << ' ' << (note.lyric == "-" ? std::string("-") : MidiToNoteName(note.midiNote)) << ' ' << note.beats << '\n';
    }
    return out.str();
}

double RenderSyllable(
    std::vector<float> &out, const SingingSample &sample, int output_rate, double start_seconds,
    double duration_seconds, const std::function<float(double)> &hz_at, const SyllableRenderOptions &options
)
{
    const SingingSample *use = &sample;
    SingingSample resampled;
    if (sample.audio.sampleRate != output_rate)
    {
        resampled = sample;
        resampled.audio = dsp::Resample(sample.audio, output_rate); // pitch frames are in seconds
        use = &resampled;
    }
    const auto &audio = use->audio.samples;
    const double sr = output_rate;
    const SampleTiming &timing = use->timing;
    const double offset = timing.offsetMs * sr / 1000.0;
    const double vowel_start = std::max(offset, timing.vowelStartMs * sr / 1000.0);
    double sustain_start = std::max(vowel_start, timing.sustainStartMs * sr / 1000.0);
    double sustain_end = std::max(sustain_start + 1.0, timing.sustainEndMs * sr / 1000.0);
    const double sample_end = std::min(static_cast<double>(audio.size()), std::max(sustain_end, timing.endMs * sr / 1000.0));
    sustain_end = std::min(sustain_end, sample_end);
    sustain_start = std::min(sustain_start, sustain_end - 1.0);
    const auto marks = BuildPitchMarks(*use, vowel_start, sample_end);
    if (marks.empty())
    {
        return 0.0;
    }

    const double start_sample = start_seconds * sr;
    const double note_length = duration_seconds * sr;
    // Consonant: copied unshifted so it keeps its natural timing, placed before the vowel onset.
    const double consonant_length = std::min(vowel_start - offset, options.maxConsonantSeconds * sr);
    if (consonant_length > 1.0)
    {
        const double source_begin = vowel_start - consonant_length;
        const double place = start_sample - consonant_length;
        const double fade = std::min(consonant_length, 0.005 * sr);
        for (double i = 0; i < consonant_length; i += 1.0)
        {
            const long src = static_cast<long>(source_begin + i);
            const long dst = static_cast<long>(place + i);
            if (src >= 0 && src < static_cast<long>(audio.size()) && dst >= 0 && dst < static_cast<long>(out.size()))
            {
                const float gain = i < fade ? static_cast<float>(i / fade) : 1.0f;
                out[dst] += audio[src] * gain * options.gain;
            }
        }
    }

    const double attack_length = sustain_start - vowel_start;
    const double release_length = std::min(sample_end - sustain_end, options.releaseFraction * note_length);
    const double loop_length = std::max(1.0, sustain_end - sustain_start);
    const double crossfade = std::min(options.crossfadeMs * sr / 1000.0, note_length * 0.5);
    double t_out = start_sample;
    while (t_out < start_sample + note_length)
    {
        const double rel = t_out - start_sample;
        double source_position;
        if (rel < attack_length)
        {
            source_position = vowel_start + rel;
        }
        else if (t_out > start_sample + note_length - release_length)
        {
            source_position = sustain_end + (t_out - (start_sample + note_length - release_length));
        }
        else
        {
            const double k = std::fmod(rel - attack_length, 2.0 * loop_length);
            source_position = sustain_start + (k < loop_length ? k : 2.0 * loop_length - k);
        }
        const PitchMark &mark = NearestMark(marks, source_position);
        const float hz = hz_at(rel / sr);
        const double out_period = sr / std::max(30.0f, hz);
        const double grain_half = std::min(mark.period, out_period * 2.0);
        const long center_src = static_cast<long>(mark.position);
        const long center_dst = static_cast<long>(t_out);
        const double end_fade_start = start_sample + note_length - crossfade;
        for (long k = -static_cast<long>(grain_half); k <= static_cast<long>(grain_half); ++k)
        {
            const long src = center_src + k;
            const long dst = center_dst + k;
            if (src < 0 || src >= static_cast<long>(audio.size()) || dst < 0 || dst >= static_cast<long>(out.size()))
            {
                continue;
            }
            const double w = 0.5 + 0.5 * std::cos(M_PI * k / grain_half);
            double envelope = 1.0;
            if (dst > end_fade_start)
            {
                envelope = std::max(0.0, 1.0 - (dst - end_fade_start) / std::max(1.0, crossfade));
            }
            out[dst] += static_cast<float>(audio[src] * w * envelope) * options.gain;
        }
        t_out += out_period;
    }
    return std::max(0.0, consonant_length) / sr;
}

void NormalizePeak(std::vector<float> &samples, float ceiling)
{
    const float peak = dsp::PeakLinear(samples);
    if (peak > ceiling)
    {
        for (auto &v : samples)
        {
            v *= ceiling / peak;
        }
    }
}

SingingRender RenderSinging(const std::vector<SingingNote> &notes, const SingingSettings &settings, const SampleProvider &provider, int output_rate)
{
    SingingRender render;
    render.audio.sampleRate = output_rate;
    const double beat_seconds = 60.0 / std::clamp(settings.tempoBpm, 30.0f, 300.0f);
    double total_seconds = 0.5;
    for (const auto &note : notes)
    {
        total_seconds += note.beats * beat_seconds;
    }
    const double lead_in = 0.3;
    std::vector<float> out(static_cast<size_t>((total_seconds + lead_in + 1.0) * output_rate), 0.0f);
    double note_start = lead_in;
    float previous_hz = 0.0f;
    std::vector<std::string> missing;
    for (const auto &note : notes)
    {
        const double duration = note.beats * beat_seconds;
        render.noteStartSeconds.push_back(static_cast<float>(note_start));
        if (note.lyric == "-" || note.lyric.empty())
        {
            note_start += duration;
            previous_hz = 0.0f;
            continue;
        }
        const SingingSample *sample = provider(note.lyric);
        if (!sample || sample->audio.samples.empty())
        {
            if (std::find(missing.begin(), missing.end(), note.lyric) == missing.end())
            {
                missing.push_back(note.lyric);
            }
            note_start += duration;
            continue;
        }
        const float target_hz = MidiToHz(static_cast<float>(note.midiNote + settings.transpose));
        const float from_hz = previous_hz;
        auto hz_at = [&](double seconds_in_note)
        {
            float hz = target_hz;
            if (from_hz > 0.0f && seconds_in_note * 1000.0 < settings.portamentoMs)
            {
                const float p = static_cast<float>(seconds_in_note * 1000.0 / std::max(1.0f, settings.portamentoMs));
                const float smooth = p * p * (3.0f - 2.0f * p);
                hz = from_hz * std::pow(target_hz / from_hz, smooth);
            }
            const double vibrato_time = seconds_in_note - settings.vibratoDelayMs / 1000.0;
            if (vibrato_time > 0.0 && settings.vibratoDepthCents > 0.0f)
            {
                const double ramp = std::min(1.0, vibrato_time / 0.25);
                const double cents = settings.vibratoDepthCents * ramp * std::sin(2.0 * M_PI * settings.vibratoRateHz * vibrato_time);
                hz *= static_cast<float>(std::pow(2.0, cents / 1200.0));
            }
            return hz;
        };
        SyllableRenderOptions options;
        options.gain = settings.volume * note.velocity;
        options.crossfadeMs = settings.crossfadeMs;
        RenderSyllable(out, *sample, output_rate, note_start, duration, hz_at, options);
        previous_hz = target_hz;
        note_start += duration;
    }
    if (!missing.empty())
    {
        render.warnings.push_back(MissingRecordingsWarning(missing, "those notes are silent"));
    }
    // Gentle overall normalisation so dense passages do not clip.
    NormalizePeak(out, 0.95f);
    render.audio.samples = std::move(out);
    return render;
}
} // namespace myvoice
