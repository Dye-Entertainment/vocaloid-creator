#include "core/dialogue.h"
#include "core/analysis.h"
#include "core/dsp.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <random>

namespace myvoice
{
namespace
{
DialoguePreset Make(const char *id, const char *name, const char *description, DialogueVoiceSettings s)
{
    s.presetId = id;
    return DialoguePreset{id, name, description, s};
}

uint32_t NextCodepoint(const std::string &text, size_t &i)
{
    const unsigned char c = static_cast<unsigned char>(text[i]);
    int extra = 0;
    uint32_t cp = c;
    if (c >= 0xF0)
    {
        cp = c & 0x07;
        extra = 3;
    }
    else if (c >= 0xE0)
    {
        cp = c & 0x0F;
        extra = 2;
    }
    else if (c >= 0xC0)
    {
        cp = c & 0x1F;
        extra = 1;
    }
    ++i;
    for (int k = 0; k < extra && i < text.size(); ++k, ++i)
    {
        cp = (cp << 6) | (static_cast<unsigned char>(text[i]) & 0x3F);
    }
    return cp;
}

float SemitonesToRatio(float semitones)
{
    return std::pow(2.0f, semitones / 12.0f);
}

uint32_t Hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
} // namespace

std::vector<DialoguePreset> DialoguePresets()
{
    std::vector<DialoguePreset> presets;
    {
        DialogueVoiceSettings s;
        s.sampleLengthMs = 70.0f;
        s.charactersPerBlip = 2;
        s.randomPitchSemitones = 1.5f;
        s.bitDepth = 12;
        s.sampleRate = 22050;
        s.filterMode = FilterMode::LowPass;
        s.filterHz = 6000.0f;
        presets.push_back(Make("classic_rpg", "Classic RPG", "Warm, slightly lo-fi blips every other letter with gentle pitch variation.", s));
    }
    {
        DialogueVoiceSettings s;
        s.sampleLengthMs = 45.0f;
        s.playbackSpeed = 1.2f;
        s.charactersPerBlip = 1;
        s.randomPitchSemitones = 0.0f;
        s.vowelConsonantVariation = false;
        s.randomizeVariation = false;
        s.bitDepth = 8;
        s.sampleRate = 16000;
        s.attackMs = 1.0f;
        s.releaseMs = 12.0f;
        s.charactersPerSecond = 30.0f;
        presets.push_back(Make("indie_monotone", "Undertale-inspired", "Very short, crisp blip on every letter at a fixed pitch, in the style of modern indie RPG text boxes (original sound made from your voice).", s));
    }
    {
        DialogueVoiceSettings s;
        s.sampleLengthMs = 55.0f;
        s.carrier = CarrierMode::Square;
        s.carrierMix = 0.85f;
        s.bitDepth = 4;
        s.sampleRate = 8000;
        s.randomPitchSemitones = 2.0f;
        s.charactersPerBlip = 2;
        presets.push_back(Make("retro_8bit", "Retro 8-bit", "Square-wave chiptune voice with 4-bit crunch.", s));
    }
    {
        DialogueVoiceSettings s;
        s.sampleLengthMs = 65.0f;
        s.carrier = CarrierMode::Triangle;
        s.carrierMix = 0.35f;
        s.bitDepth = 8;
        s.sampleRate = 22050;
        s.filterMode = FilterMode::LowPass;
        s.filterHz = 7000.0f;
        s.randomPitchSemitones = 1.0f;
        presets.push_back(Make("retro_16bit", "Retro 16-bit", "Soft sampler sound of 16-bit era consoles: 8-bit samples, warm low-pass.", s));
    }
    {
        DialogueVoiceSettings s;
        s.pitchSemitones = 7.0f;
        s.playbackSpeed = 1.3f;
        s.sampleLengthMs = 50.0f;
        s.randomPitchSemitones = 2.5f;
        s.vowelPitchSemitones = 2.0f;
        s.filterMode = FilterMode::HighPass;
        s.filterHz = 250.0f;
        presets.push_back(Make("cute", "Cute character", "Bright, bouncy, high voice with lively pitch jumps.", s));
    }
    {
        DialogueVoiceSettings s;
        s.pitchSemitones = -9.0f;
        s.playbackSpeed = 0.8f;
        s.sampleLengthMs = 110.0f;
        s.saturation = 0.6f;
        s.filterMode = FilterMode::LowPass;
        s.filterHz = 1100.0f;
        s.randomPitchSemitones = 0.8f;
        s.charactersPerBlip = 3;
        s.charactersPerSecond = 20.0f;
        presets.push_back(Make("deep_monster", "Deep monster", "Slow, growling, dark rumble.", s));
    }
    {
        DialogueVoiceSettings s;
        s.ringHz = 95.0f;
        s.ringDepth = 1.0f;
        s.bitDepth = 6;
        s.sampleRate = 11025;
        s.randomPitchSemitones = 0.0f;
        s.randomizeVariation = false;
        s.vowelPitchSemitones = 3.0f;
        s.consonantPitchSemitones = 0.0f;
        presets.push_back(Make("robotic", "Robotic character", "Ring-modulated metallic voice with stepped pitch.", s));
    }
    {
        DialogueVoiceSettings s;
        s.pitchSemitones = 12.0f;
        s.playbackSpeed = 1.5f;
        s.sampleLengthMs = 40.0f;
        s.randomPitchSemitones = 1.5f;
        s.charactersPerSecond = 34.0f;
        presets.push_back(Make("high_pitched", "High-pitched character", "Tiny, fast, an octave up.", s));
    }
    {
        DialogueVoiceSettings s;
        s.bitDepth = 3;
        s.sampleRate = 6000;
        s.distortion = 0.5f;
        s.randomPitchSemitones = 7.0f;
        s.randomVolume = 0.4f;
        s.randomPan = 0.7f;
        s.sampleLengthMs = 60.0f;
        s.ringHz = 340.0f;
        s.ringDepth = 0.4f;
        presets.push_back(Make("glitch", "Glitch character", "Corrupted, jumpy, crushed samples scattered across the stereo field.", s));
    }
    {
        DialogueVoiceSettings s;
        s.pitchSemitones = 5.0f;
        s.tremoloHz = 18.0f;
        s.tremoloDepth = 0.6f;
        s.randomPitchSemitones = 3.0f;
        s.sampleLengthMs = 80.0f;
        presets.push_back(Make("cartoon", "Cartoon character", "Wobbly, expressive toon voice with fast tremolo.", s));
    }
    {
        DialogueVoiceSettings s;
        s.carrier = CarrierMode::Square;
        s.carrierMix = 0.5f;
        s.ringHz = 40.0f;
        s.ringDepth = 0.35f;
        s.filterMode = FilterMode::BandPass;
        s.filterHz = 1800.0f;
        s.filterQ = 1.2f;
        presets.push_back(Make("electronic", "Electronic character", "Synthetic band-passed voice with a buzzy carrier.", s));
    }
    {
        DialogueVoiceSettings s;
        s.attackMs = 12.0f;
        s.releaseMs = 70.0f;
        s.volume = 0.6f;
        s.randomPitchSemitones = 0.5f;
        s.filterMode = FilterMode::LowPass;
        s.filterHz = 2500.0f;
        s.sampleLengthMs = 90.0f;
        s.charactersPerBlip = 3;
        s.charactersPerSecond = 22.0f;
        presets.push_back(Make("soft", "Soft character", "Gentle, breathy, rounded blips.", s));
    }
    {
        DialogueVoiceSettings s;
        s.pitchSemitones = -3.0f;
        s.playbackSpeed = 1.4f;
        s.distortion = 0.8f;
        s.saturation = 0.7f;
        s.filterMode = FilterMode::HighPass;
        s.filterHz = 300.0f;
        s.randomPitchSemitones = 2.0f;
        s.sampleLengthMs = 55.0f;
        s.punctuationBlips = true;
        s.charactersPerSecond = 32.0f;
        presets.push_back(Make("aggressive", "Aggressive character", "Distorted, punchy, fast — for villains and angry shopkeepers.", s));
    }
    return presets;
}

std::optional<DialogueVoiceSettings> DialoguePresetSettings(const std::string &id)
{
    for (const auto &preset : DialoguePresets())
    {
        if (preset.id == id)
        {
            return preset.settings;
        }
    }
    return std::nullopt;
}

AudioBuffer PrepareDialogueSample(const AudioBuffer &raw)
{
    AudioBuffer audio = raw;
    dsp::RemoveDcOffset(audio);
    dsp::HighPass(audio, 80.0f, 2);
    dsp::ReduceNoise(audio, 14.0f, 1.6f);
    dsp::TrimSilence(audio, -35.0f, 5.0f);
    dsp::NormalizeLoudness(audio, -16.0f, -1.0f);
    dsp::NormalizePeak(audio, -1.0f);
    dsp::ApplyFades(audio, 2.0f, 10.0f);
    return audio;
}

CharacterClass ClassifyCharacter(uint32_t cp)
{
    if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r')
    {
        return CharacterClass::Space;
    }
    if (cp == ',' || cp == ';' || cp == ':' || cp == 0x3001)
    {
        return CharacterClass::Comma;
    }
    if (cp == '.' || cp == '!' || cp == '?' || cp == 0x3002 || cp == 0x2026)
    {
        return CharacterClass::SentenceEnd;
    }
    if (cp >= '0' && cp <= '9')
    {
        return CharacterClass::Digit;
    }
    const uint32_t lower = (cp >= 'A' && cp <= 'Z') ? cp + 32 : cp;
    if (lower == 'a' || lower == 'e' || lower == 'i' || lower == 'o' || lower == 'u' || lower == 'y')
    {
        return CharacterClass::Vowel;
    }
    if ((lower >= 'a' && lower <= 'z') || cp >= 0xC0)
    {
        return CharacterClass::Consonant;
    }
    return CharacterClass::Other;
}

StereoBuffer RenderBlip(const AudioBuffer &sample, const DialogueVoiceSettings &s, const BlipVariation &variation, int output_rate)
{
    StereoBuffer out;
    out.sampleRate = output_rate;
    if (sample.samples.empty() || output_rate <= 0)
    {
        return out;
    }
    const float speed = std::clamp(s.playbackSpeed, 0.25f, 4.0f);
    const float length_ms = std::clamp(s.sampleLengthMs, 10.0f, 1000.0f) / speed;
    const size_t frames = static_cast<size_t>(output_rate * length_ms / 1000.0f);
    if (frames == 0)
    {
        return out;
    }
    const float ratio = SemitonesToRatio(s.pitchSemitones + variation.pitchOffsetSemitones);
    const double step = ratio * static_cast<double>(sample.sampleRate) / output_rate;
    const size_t source_start = std::min(sample.samples.size() - 1, static_cast<size_t>(s.sampleStartMs / 1000.0f * sample.sampleRate));
    const size_t source_length = sample.samples.size() - source_start;

    std::vector<float> mono(frames);
    double position = 0.0;
    for (size_t i = 0; i < frames; ++i)
    {
        double p = std::fmod(position, static_cast<double>(source_length));
        const size_t index = static_cast<size_t>(p);
        const float frac = static_cast<float>(p - index);
        const float a = sample.samples[source_start + index];
        const float b = sample.samples[source_start + std::min(index + 1, source_length - 1)];
        mono[i] = a + (b - a) * frac;
        position += step;
    }

    if (s.carrier != CarrierMode::Voice && s.carrierMix > 0.0f)
    {
        const float source_pitch = variation.sourcePitchHz > 0.0f ? variation.sourcePitchHz : MedianPitch(TrackPitch(sample), 0.5f);
        const float f0 = (source_pitch > 0.0f ? source_pitch : 220.0f) * ratio;
        float envelope = 0.0f;
        const float env_coefficient = std::exp(-1.0f / (0.004f * output_rate));
        double phase = 0.0;
        for (size_t i = 0; i < frames; ++i)
        {
            envelope = std::max(std::fabs(mono[i]), envelope * env_coefficient);
            phase += f0 / output_rate;
            phase -= std::floor(phase);
            float tone;
            if (s.carrier == CarrierMode::Square)
            {
                tone = phase < 0.5 ? 1.0f : -1.0f;
            }
            else
            {
                tone = static_cast<float>(phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase);
            }
            mono[i] = (1.0f - s.carrierMix) * mono[i] + s.carrierMix * tone * envelope * 0.8f;
        }
    }

    const float attack = std::max(1.0f, s.attackMs * output_rate / 1000.0f);
    const float release = std::max(1.0f, s.releaseMs * output_rate / 1000.0f);
    for (size_t i = 0; i < frames; ++i)
    {
        const float t = static_cast<float>(i) / output_rate;
        float gain = 1.0f;
        if (i < attack)
        {
            gain *= i / attack;
        }
        const float remaining = static_cast<float>(frames - i);
        if (remaining < release)
        {
            gain *= remaining / release;
        }
        if (s.tremoloDepth > 0.0f && s.tremoloHz > 0.0f)
        {
            gain *= 1.0f - s.tremoloDepth * 0.5f * (1.0f - std::sin(2.0f * static_cast<float>(M_PI) * s.tremoloHz * t));
        }
        if (s.ringDepth > 0.0f && s.ringHz > 0.0f)
        {
            gain *= (1.0f - s.ringDepth) + s.ringDepth * std::sin(2.0f * static_cast<float>(M_PI) * s.ringHz * t);
        }
        mono[i] *= gain;
    }

    if (s.filterMode != FilterMode::Off)
    {
        const float fs = static_cast<float>(output_rate);
        dsp::Biquad filter;
        switch (s.filterMode)
        {
        case FilterMode::LowPass:
            filter = dsp::MakeLowPass(fs, s.filterHz, s.filterQ);
            break;
        case FilterMode::HighPass:
            filter = dsp::MakeHighPass(fs, s.filterHz, s.filterQ);
            break;
        case FilterMode::BandPass:
            filter = dsp::MakeBandPass(fs, s.filterHz, std::max(0.2f, s.filterQ));
            break;
        case FilterMode::Off:
            break;
        }
        dsp::ProcessBuffer(filter, mono);
    }
    if (s.saturation > 0.0f)
    {
        const float drive = 1.0f + s.saturation * 6.0f;
        const float norm = 1.0f / std::tanh(drive);
        for (auto &v : mono)
        {
            v = std::tanh(v * drive) * norm;
        }
    }
    if (s.distortion > 0.0f)
    {
        const float drive = 1.0f + s.distortion * 20.0f;
        const float ceiling = 1.0f - s.distortion * 0.5f;
        for (auto &v : mono)
        {
            v = std::clamp(v * drive, -ceiling, ceiling) / ceiling * 0.9f;
        }
    }
    if (s.sampleRate > 0 && s.sampleRate < output_rate)
    {
        const double hold = static_cast<double>(output_rate) / s.sampleRate;
        double counter = 0.0;
        float held = 0.0f;
        for (auto &v : mono)
        {
            counter -= 1.0;
            if (counter <= 0.0)
            {
                held = v;
                counter += hold;
            }
            v = held;
        }
    }
    if (s.bitDepth >= 2 && s.bitDepth < 16)
    {
        const float levels = static_cast<float>(1 << (s.bitDepth - 1));
        for (auto &v : mono)
        {
            v = std::round(v * levels) / levels;
        }
    }
    const float volume = std::clamp(s.volume, 0.0f, 2.0f) * variation.gain;
    const float pan = std::clamp(s.pan + variation.pan, -1.0f, 1.0f);
    const float angle = (pan + 1.0f) * static_cast<float>(M_PI) / 4.0f;
    const float left = std::cos(angle) * volume * static_cast<float>(M_SQRT2);
    const float right = std::sin(angle) * volume * static_cast<float>(M_SQRT2);
    out.samples.resize(frames * 2);
    for (size_t i = 0; i < frames; ++i)
    {
        const float v = std::isfinite(mono[i]) ? mono[i] : 0.0f;
        out.samples[i * 2] = std::clamp(v * left, -1.0f, 1.0f);
        out.samples[i * 2 + 1] = std::clamp(v * right, -1.0f, 1.0f);
    }
    return out;
}

DialogueRender RenderDialogue(const AudioBuffer &sample, const DialogueVoiceSettings &s, const std::string &text, int output_rate)
{
    DialogueRender render;
    render.audio.sampleRate = output_rate;
    std::mt19937 rng(s.seed);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    const float char_time = 1.0f / std::clamp(s.charactersPerSecond, 1.0f, 200.0f);
    float t = 0.0f;
    int letter_counter = 0;
    const float source_pitch = s.carrier != CarrierMode::Voice ? MedianPitch(TrackPitch(sample), 0.5f) : 0.0f;
    std::vector<std::pair<float, StereoBuffer>> blips;
    size_t i = 0;
    while (i < text.size())
    {
        const uint32_t cp = NextCodepoint(text, i);
        const CharacterClass cls = ClassifyCharacter(cp);
        DialogueEvent event;
        event.byteOffset = i;
        event.timeSeconds = t;
        BlipVariation variation;
        variation.sourcePitchHz = source_pitch;
        bool play = false;
        switch (cls)
        {
        case CharacterClass::Vowel:
        case CharacterClass::Consonant:
        case CharacterClass::Digit:
        case CharacterClass::Other:
        {
            const int every = std::max(1, s.charactersPerBlip);
            play = cls != CharacterClass::Other && (letter_counter % every == 0);
            ++letter_counter;
            if (play)
            {
                float random_pitch;
                float random_gain;
                float random_pan;
                if (s.randomizeVariation)
                {
                    random_pitch = unit(rng);
                    random_gain = unit(rng);
                    random_pan = unit(rng);
                }
                else
                {
                    const uint32_t h = Hash(cp | 0x10000u);
                    random_pitch = ((h & 0xff) / 127.5f) - 1.0f;
                    random_gain = (((h >> 8) & 0xff) / 127.5f) - 1.0f;
                    random_pan = (((h >> 16) & 0xff) / 127.5f) - 1.0f;
                }
                variation.pitchOffsetSemitones = random_pitch * s.randomPitchSemitones;
                if (s.vowelConsonantVariation)
                {
                    variation.pitchOffsetSemitones += cls == CharacterClass::Vowel ? s.vowelPitchSemitones : s.consonantPitchSemitones;
                }
                variation.gain = std::clamp(1.0f + random_gain * s.randomVolume, 0.0f, 2.0f);
                variation.pan = random_pan * s.randomPan;
            }
            t += char_time;
            break;
        }
        case CharacterClass::Space:
            t += char_time;
            break;
        case CharacterClass::Comma:
            t += char_time + s.commaPauseMs / 1000.0f;
            letter_counter = 0;
            break;
        case CharacterClass::SentenceEnd:
            if (s.punctuationBlips && (cp == '!' || cp == '?'))
            {
                play = true;
                variation.pitchOffsetSemitones = cp == '?' ? 4.0f : -5.0f;
            }
            t += char_time + s.sentencePauseMs / 1000.0f;
            letter_counter = 0;
            break;
        }
        if (play)
        {
            event.blip = true;
            blips.emplace_back(event.timeSeconds, RenderBlip(sample, s, variation, output_rate));
        }
        render.events.push_back(event);
    }
    float end = t;
    for (const auto &[start, blip] : blips)
    {
        end = std::max(end, start + static_cast<float>(DurationSeconds(blip)));
    }
    render.durationSeconds = end;
    const size_t total_frames = static_cast<size_t>(std::ceil(end * output_rate)) + 1;
    render.audio.samples.assign(total_frames * 2, 0.0f);
    for (const auto &[start, blip] : blips)
    {
        const size_t offset = static_cast<size_t>(start * output_rate);
        for (size_t f = 0; f * 2 < blip.samples.size() && offset + f < total_frames; ++f)
        {
            render.audio.samples[(offset + f) * 2] += blip.samples[f * 2];
            render.audio.samples[(offset + f) * 2 + 1] += blip.samples[f * 2 + 1];
        }
    }
    for (auto &v : render.audio.samples)
    {
        v = std::clamp(v, -1.0f, 1.0f);
    }
    return render;
}

std::vector<StereoBuffer> RenderVariations(const AudioBuffer &sample, const DialogueVoiceSettings &s, int count, int output_rate)
{
    std::vector<StereoBuffer> result;
    const float source_pitch = s.carrier != CarrierMode::Voice ? MedianPitch(TrackPitch(sample), 0.5f) : 0.0f;
    for (int i = 0; i < count; ++i)
    {
        BlipVariation variation;
        variation.sourcePitchHz = source_pitch;
        if (count > 1)
        {
            variation.pitchOffsetSemitones = (static_cast<float>(i) / (count - 1) * 2.0f - 1.0f) * std::max(1.0f, s.randomPitchSemitones);
        }
        result.push_back(RenderBlip(sample, s, variation, output_rate));
    }
    return result;
}

void to_json(nlohmann::json &j, const DialogueVoiceSettings &s)
{
    j = nlohmann::json{
        {"presetId", s.presetId},
        {"pitchSemitones", s.pitchSemitones},
        {"playbackSpeed", s.playbackSpeed},
        {"sampleLengthMs", s.sampleLengthMs},
        {"sampleStartMs", s.sampleStartMs},
        {"attackMs", s.attackMs},
        {"releaseMs", s.releaseMs},
        {"volume", s.volume},
        {"bitDepth", s.bitDepth},
        {"sampleRate", s.sampleRate},
        {"distortion", s.distortion},
        {"saturation", s.saturation},
        {"filterMode", static_cast<int>(s.filterMode)},
        {"filterHz", s.filterHz},
        {"filterQ", s.filterQ},
        {"tremoloHz", s.tremoloHz},
        {"tremoloDepth", s.tremoloDepth},
        {"ringHz", s.ringHz},
        {"ringDepth", s.ringDepth},
        {"carrier", static_cast<int>(s.carrier)},
        {"carrierMix", s.carrierMix},
        {"charactersPerBlip", s.charactersPerBlip},
        {"randomPitchSemitones", s.randomPitchSemitones},
        {"randomVolume", s.randomVolume},
        {"pan", s.pan},
        {"randomPan", s.randomPan},
        {"vowelPitchSemitones", s.vowelPitchSemitones},
        {"consonantPitchSemitones", s.consonantPitchSemitones},
        {"vowelConsonantVariation", s.vowelConsonantVariation},
        {"punctuationBlips", s.punctuationBlips},
        {"randomizeVariation", s.randomizeVariation},
        {"charactersPerSecond", s.charactersPerSecond},
        {"commaPauseMs", s.commaPauseMs},
        {"sentencePauseMs", s.sentencePauseMs},
        {"seed", s.seed},
    };
}

void from_json(const nlohmann::json &j, DialogueVoiceSettings &s)
{
    const DialogueVoiceSettings d;
    if (!j.is_object())
    {
        s = d;
        return;
    }
    s.presetId = j.value("presetId", d.presetId);
    s.pitchSemitones = j.value("pitchSemitones", d.pitchSemitones);
    s.playbackSpeed = j.value("playbackSpeed", d.playbackSpeed);
    s.sampleLengthMs = j.value("sampleLengthMs", d.sampleLengthMs);
    s.sampleStartMs = j.value("sampleStartMs", d.sampleStartMs);
    s.attackMs = j.value("attackMs", d.attackMs);
    s.releaseMs = j.value("releaseMs", d.releaseMs);
    s.volume = j.value("volume", d.volume);
    s.bitDepth = j.value("bitDepth", d.bitDepth);
    s.sampleRate = j.value("sampleRate", d.sampleRate);
    s.distortion = j.value("distortion", d.distortion);
    s.saturation = j.value("saturation", d.saturation);
    s.filterMode = static_cast<FilterMode>(std::clamp(j.value("filterMode", 0), 0, 3));
    s.filterHz = j.value("filterHz", d.filterHz);
    s.filterQ = j.value("filterQ", d.filterQ);
    s.tremoloHz = j.value("tremoloHz", d.tremoloHz);
    s.tremoloDepth = j.value("tremoloDepth", d.tremoloDepth);
    s.ringHz = j.value("ringHz", d.ringHz);
    s.ringDepth = j.value("ringDepth", d.ringDepth);
    s.carrier = static_cast<CarrierMode>(std::clamp(j.value("carrier", 0), 0, 2));
    s.carrierMix = j.value("carrierMix", d.carrierMix);
    s.charactersPerBlip = j.value("charactersPerBlip", d.charactersPerBlip);
    s.randomPitchSemitones = j.value("randomPitchSemitones", d.randomPitchSemitones);
    s.randomVolume = j.value("randomVolume", d.randomVolume);
    s.pan = j.value("pan", d.pan);
    s.randomPan = j.value("randomPan", d.randomPan);
    s.vowelPitchSemitones = j.value("vowelPitchSemitones", d.vowelPitchSemitones);
    s.consonantPitchSemitones = j.value("consonantPitchSemitones", d.consonantPitchSemitones);
    s.vowelConsonantVariation = j.value("vowelConsonantVariation", d.vowelConsonantVariation);
    s.punctuationBlips = j.value("punctuationBlips", d.punctuationBlips);
    s.randomizeVariation = j.value("randomizeVariation", d.randomizeVariation);
    s.charactersPerSecond = j.value("charactersPerSecond", d.charactersPerSecond);
    s.commaPauseMs = j.value("commaPauseMs", d.commaPauseMs);
    s.sentencePauseMs = j.value("sentencePauseMs", d.sentencePauseMs);
    s.seed = j.value("seed", d.seed);
}
} // namespace myvoice
