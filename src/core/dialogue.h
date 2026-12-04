#pragma once
#include "core/audio_buffer.h"

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Retro Dialogue Studio: turns a short voice sample into per-character "blip" sounds for RPG
// style text boxes. Everything is synthesised from the user's own sample; no game audio is
// bundled or imitated sample-for-sample.
namespace myvoice
{
enum class FilterMode
{
    Off,
    LowPass,
    HighPass,
    BandPass
};

enum class CarrierMode
{
    Voice,     // the user's sample as is
    Square,    // ring-modulated with a square wave at the voice pitch (chiptune)
    Triangle   // blended with a triangle tone (soft 16-bit feel)
};

struct DialogueVoiceSettings
{
    std::string presetId = "classic_rpg";
    float pitchSemitones = 0.0f;     // transposition of the sample
    float playbackSpeed = 1.0f;      // >1 shortens each blip
    float sampleLengthMs = 70.0f;    // portion of the sample used per blip
    float sampleStartMs = 0.0f;      // offset into the cleaned sample
    float attackMs = 3.0f;
    float releaseMs = 25.0f;
    float volume = 0.8f;
    int bitDepth = 16;               // 2..16 bit quantisation
    int sampleRate = 48000;          // sample-and-hold rate (decimation)
    float distortion = 0.0f;         // 0..1 hard clip drive
    float saturation = 0.0f;         // 0..1 tanh warmth
    FilterMode filterMode = FilterMode::Off;
    float filterHz = 3000.0f;
    float filterQ = 0.9f;
    float tremoloHz = 0.0f;
    float tremoloDepth = 0.0f;
    float ringHz = 0.0f;             // amplitude/ring modulation frequency
    float ringDepth = 0.0f;
    CarrierMode carrier = CarrierMode::Voice;
    float carrierMix = 0.5f;
    int charactersPerBlip = 2;       // repetition rate: one blip every N letters
    float randomPitchSemitones = 1.0f;
    float randomVolume = 0.1f;
    float pan = 0.0f;                // -1..1
    float randomPan = 0.0f;
    float vowelPitchSemitones = 1.0f;     // extra pitch for vowels
    float consonantPitchSemitones = -1.0f;
    bool vowelConsonantVariation = true;
    bool punctuationBlips = false;   // play a low blip on "!?"
    bool randomizeVariation = true;  // random variation vs. deterministic per letter
    float charactersPerSecond = 28.0f;
    float commaPauseMs = 180.0f;
    float sentencePauseMs = 380.0f;
    uint32_t seed = 1234;
};

struct DialoguePreset
{
    std::string id;
    std::string name;
    std::string description;
    DialogueVoiceSettings settings;
};

std::vector<DialoguePreset> DialoguePresets();
std::optional<DialogueVoiceSettings> DialoguePresetSettings(const std::string &id);

// Cleans a dialogue source sample: DC/rumble removal, noise reduction, silence trim, loudness
// and peak normalisation, short fades.
AudioBuffer PrepareDialogueSample(const AudioBuffer &raw);

enum class CharacterClass
{
    Vowel,
    Consonant,
    Digit,
    Space,
    Comma,
    SentenceEnd,
    Other
};

CharacterClass ClassifyCharacter(uint32_t codepoint);

struct BlipVariation
{
    float pitchOffsetSemitones = 0.0f;
    float gain = 1.0f;
    float pan = 0.0f;
    float sourcePitchHz = 0.0f; // pitch of the sample; measured when 0 and a carrier is used
};

// Renders one blip; variation adds per-letter randomness on top of the settings.
StereoBuffer RenderBlip(const AudioBuffer &sample, const DialogueVoiceSettings &settings, const BlipVariation &variation, int output_rate);

struct DialogueEvent
{
    size_t byteOffset = 0;      // offset in the UTF-8 text after this character
    float timeSeconds = 0.0f;   // when the character appears
    bool blip = false;
};

struct DialogueRender
{
    StereoBuffer audio;
    std::vector<DialogueEvent> events;
    float durationSeconds = 0.0f;
};

// Typewriter render of a full line: characters appear at charactersPerSecond, punctuation adds
// pauses and every N-th letter triggers a blip.
DialogueRender RenderDialogue(const AudioBuffer &sample, const DialogueVoiceSettings &settings, const std::string &text, int output_rate);

// N pitch variations of the blip, for exporting a reusable sample collection.
std::vector<StereoBuffer> RenderVariations(const AudioBuffer &sample, const DialogueVoiceSettings &settings, int count, int output_rate);

void to_json(nlohmann::json &json, const DialogueVoiceSettings &settings);
void from_json(const nlohmann::json &json, DialogueVoiceSettings &settings);
} // namespace myvoice
