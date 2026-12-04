#pragma once
#include <optional>
#include <string>
#include <vector>

namespace myvoice
{
enum class PhonemeKind
{
    Vowel,
    ConsonantVowel,
    Consonant,
    Phrase
};

// Manner of articulation of the leading consonant; drives the heuristic pronunciation check
// and the consonant timing defaults.
enum class ConsonantClass
{
    None,
    Plosive,
    Fricative,
    Affricate,
    Nasal,
    Approximant
};

struct PhonemeEntry
{
    std::string id;          // stable key, also used for file names ("ka", "shi")
    std::string display;     // what the user reads ("KA")
    std::string native;      // native script (kana, hangul...) kept as metadata
    std::string consonant;   // leading consonant symbol ("k", "sh", "" for vowels)
    std::string vowel;       // vowel symbol used for sustain/formant targets ("a")
    std::string group;       // UI grouping ("K row", "Vowels")
    std::string guide;       // pronunciation guide shown while recording
    std::string example;     // example word
    PhonemeKind kind = PhonemeKind::ConsonantVowel;
    ConsonantClass consonantClass = ConsonantClass::None;
};

struct VowelTarget
{
    std::string vowel;
    float f1 = 500.0f;
    float f2 = 1500.0f;
};

struct PhonemeSet
{
    std::string id;
    std::string name;
    std::string language;     // BCP-47 language code ("ja", "en", "es")
    std::string languageName; // "Japanese"
    std::string description;
    std::vector<VowelTarget> vowels;
    std::vector<PhonemeEntry> entries;
};

const char *ToString(PhonemeKind kind);
const char *ToString(ConsonantClass consonant_class);
PhonemeKind PhonemeKindFromString(const std::string &text);
ConsonantClass ConsonantClassFromString(const std::string &text);

// Built-in recording lists: Japanese CV (basic and extended), English and Spanish.
std::vector<PhonemeSet> BuiltInPhonemeSets();

// Parses a recording list in the JSON format documented in docs/phoneme_sets.md.
std::optional<PhonemeSet> ParsePhonemeSetJson(const std::string &text, std::string *error);
std::string PhonemeSetToJson(const PhonemeSet &set);

// Built-in sets plus every *.json in the given directories (later ids override earlier ones).
std::vector<PhonemeSet> LoadPhonemeSets(const std::vector<std::string> &directories);

const PhonemeEntry *FindEntry(const PhonemeSet &set, const std::string &id);
const VowelTarget *FindVowelTarget(const PhonemeSet &set, const std::string &vowel);
} // namespace myvoice
