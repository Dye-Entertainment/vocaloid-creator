#include "core/phoneme_set.h"
#include "core/file_utils.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>

namespace myvoice
{
namespace
{
std::string Upper(std::string text)
{
    for (auto &c : text)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

struct ConsonantInfo
{
    ConsonantClass consonantClass;
    const char *guide;
};

const std::map<std::string, ConsonantInfo> &JapaneseConsonants()
{
    static const std::map<std::string, ConsonantInfo> table = {
        {"k", {ConsonantClass::Plosive, "Short 'k' from the back of the tongue, with only a light puff of air."}},
        {"g", {ConsonantClass::Plosive, "Voiced 'g' as in 'go', the voice starts before the release."}},
        {"s", {ConsonantClass::Fricative, "A clean, short hiss of 's' with the tongue behind the teeth."}},
        {"sh", {ConsonantClass::Fricative, "A soft 'sh' with relaxed, slightly spread lips."}},
        {"z", {ConsonantClass::Affricate, "Voiced 'dz' / 'z', buzzing lightly before the vowel."}},
        {"j", {ConsonantClass::Affricate, "'j' as in 'jeep', soft and quick."}},
        {"t", {ConsonantClass::Plosive, "Light tap of the tongue tip behind the upper teeth."}},
        {"d", {ConsonantClass::Plosive, "Voiced 'd', a light tap with the voice already on."}},
        {"ch", {ConsonantClass::Affricate, "'ch' as in 'cheese', quick and light."}},
        {"ts", {ConsonantClass::Affricate, "'ts' as at the end of 'cats', then the vowel."}},
        {"n", {ConsonantClass::Nasal, "Tongue on the ridge behind the teeth, hum through the nose, then open."}},
        {"ny", {ConsonantClass::Nasal, "'n' blended with 'y', as in 'canyon'."}},
        {"h", {ConsonantClass::Fricative, "A breathy 'h', like a soft sigh."}},
        {"hy", {ConsonantClass::Fricative, "A breathy 'h' with the tongue in an 'ee' position."}},
        {"f", {ConsonantClass::Fricative, "Japanese 'fu': blow gently through slightly rounded lips; teeth stay off the lip."}},
        {"b", {ConsonantClass::Plosive, "Voiced 'b', lips together, voice on."}},
        {"p", {ConsonantClass::Plosive, "Crisp 'p' with the lips, a small puff of air."}},
        {"m", {ConsonantClass::Nasal, "Close the lips and hum, then open into the vowel."}},
        {"y", {ConsonantClass::Approximant, "Glide quickly from an 'ee' shape into the vowel."}},
        {"r", {ConsonantClass::Approximant, "Japanese 'r': one quick flap of the tongue tip, between 'r', 'l' and 'd'."}},
        {"w", {ConsonantClass::Approximant, "Round the lips briefly, then open into the vowel."}},
        {"ky", {ConsonantClass::Plosive, "'k' blended with 'y', as in 'cute'."}},
        {"gy", {ConsonantClass::Plosive, "'g' blended with 'y', as in 'argue'."}},
        {"my", {ConsonantClass::Nasal, "'m' blended with 'y', as in 'music'."}},
        {"ry", {ConsonantClass::Approximant, "Flapped 'r' blended with 'y'."}},
        {"by", {ConsonantClass::Plosive, "'b' blended with 'y', as in 'beauty'."}},
        {"py", {ConsonantClass::Plosive, "'p' blended with 'y', as in 'pure'."}},
    };
    return table;
}

const char *JapaneseVowelGuide(const std::string &vowel)
{
    if (vowel == "a")
    {
        return "Open 'ah' as in 'father', relaxed jaw.";
    }
    if (vowel == "i")
    {
        return "'ee' as in 'see', lips gently spread.";
    }
    if (vowel == "u")
    {
        return "Japanese 'u': like 'oo' in 'food' but with relaxed, unrounded lips.";
    }
    if (vowel == "e")
    {
        return "'eh' as in 'bed'.";
    }
    if (vowel == "o")
    {
        return "'oh' as in 'go', without gliding into 'w' at the end.";
    }
    return "";
}

PhonemeEntry MakeVowel(const std::string &v, const std::string &native, const std::string &guide, const std::string &example)
{
    PhonemeEntry e;
    e.id = v;
    e.display = Upper(v);
    e.native = native;
    e.vowel = v;
    e.group = "Vowels";
    e.kind = PhonemeKind::Vowel;
    e.guide = guide;
    e.example = example;
    return e;
}

PhonemeEntry MakeJapaneseCv(const std::string &id, const std::string &consonant, const std::string &vowel, const std::string &native)
{
    PhonemeEntry e;
    e.id = id;
    e.display = Upper(id);
    e.native = native;
    e.consonant = consonant;
    e.vowel = vowel;
    e.kind = PhonemeKind::ConsonantVowel;
    const auto &table = JapaneseConsonants();
    const auto it = table.find(consonant);
    if (it != table.end())
    {
        e.consonantClass = it->second.consonantClass;
        e.guide = std::string(it->second.guide) + " Then: " + JapaneseVowelGuide(vowel);
    }
    std::string row = Upper(consonant);
    e.group = row + " row";
    return e;
}

std::vector<VowelTarget> JapaneseVowels()
{
    return {{"a", 780.0f, 1300.0f}, {"i", 300.0f, 2300.0f}, {"u", 350.0f, 1400.0f}, {"e", 480.0f, 1950.0f}, {"o", 480.0f, 880.0f}};
}

void AddJapaneseBasic(PhonemeSet &set)
{
    set.entries.push_back(MakeVowel("a", "あ", JapaneseVowelGuide("a"), "'a' in 'father'"));
    set.entries.push_back(MakeVowel("i", "い", JapaneseVowelGuide("i"), "'ee' in 'see'"));
    set.entries.push_back(MakeVowel("u", "う", JapaneseVowelGuide("u"), "'oo' in 'food'"));
    set.entries.push_back(MakeVowel("e", "え", JapaneseVowelGuide("e"), "'e' in 'bed'"));
    set.entries.push_back(MakeVowel("o", "お", JapaneseVowelGuide("o"), "'o' in 'go'"));
    struct Row
    {
        const char *id;
        const char *consonant;
        const char *vowel;
        const char *native;
    };
    static const Row rows[] = {
        {"ka", "k", "a", "か"}, {"ki", "k", "i", "き"}, {"ku", "k", "u", "く"}, {"ke", "k", "e", "け"}, {"ko", "k", "o", "こ"},
        {"sa", "s", "a", "さ"}, {"shi", "sh", "i", "し"}, {"su", "s", "u", "す"}, {"se", "s", "e", "せ"}, {"so", "s", "o", "そ"},
        {"ta", "t", "a", "た"}, {"chi", "ch", "i", "ち"}, {"tsu", "ts", "u", "つ"}, {"te", "t", "e", "て"}, {"to", "t", "o", "と"},
        {"na", "n", "a", "な"}, {"ni", "n", "i", "に"}, {"nu", "n", "u", "ぬ"}, {"ne", "n", "e", "ね"}, {"no", "n", "o", "の"},
        {"ha", "h", "a", "は"}, {"hi", "h", "i", "ひ"}, {"fu", "f", "u", "ふ"}, {"he", "h", "e", "へ"}, {"ho", "h", "o", "ほ"},
        {"ma", "m", "a", "ま"}, {"mi", "m", "i", "み"}, {"mu", "m", "u", "む"}, {"me", "m", "e", "め"}, {"mo", "m", "o", "も"},
        {"ya", "y", "a", "や"}, {"yu", "y", "u", "ゆ"}, {"yo", "y", "o", "よ"},
        {"ra", "r", "a", "ら"}, {"ri", "r", "i", "り"}, {"ru", "r", "u", "る"}, {"re", "r", "e", "れ"}, {"ro", "r", "o", "ろ"},
        {"wa", "w", "a", "わ"}, {"wo", "w", "o", "を"},
    };
    for (const auto &row : rows)
    {
        set.entries.push_back(MakeJapaneseCv(row.id, row.consonant, row.vowel, row.native));
    }
    PhonemeEntry n;
    n.id = "n";
    n.display = "N";
    n.native = "ん";
    n.consonant = "n";
    n.vowel = "n";
    n.group = "N";
    n.kind = PhonemeKind::Consonant;
    n.consonantClass = ConsonantClass::Nasal;
    n.guide = "Hum a long 'n' with the mouth slightly open and the tongue resting; the sound comes through the nose.";
    n.example = "'n' at the end of 'Nihon'";
    set.entries.push_back(n);
}

PhonemeSet JapaneseBasic()
{
    PhonemeSet set;
    set.id = "ja-cv-basic";
    set.name = "Japanese CV (basic, 46 sounds)";
    set.language = "ja";
    set.languageName = "Japanese";
    set.description = "The five vowels, the plain consonant + vowel syllables and the moraic N. "
                      "Enough for a first CV voicebank.";
    set.vowels = JapaneseVowels();
    AddJapaneseBasic(set);
    return set;
}

PhonemeSet JapaneseExtended()
{
    PhonemeSet set = JapaneseBasic();
    set.id = "ja-cv-extended";
    set.name = "Japanese CV (extended, voiced + palatal)";
    set.description = "Basic CV plus voiced (G Z D B), half-voiced (P) and palatalised (KYA, SHA, CHA...) syllables.";
    struct Row
    {
        const char *id;
        const char *consonant;
        const char *vowel;
        const char *native;
    };
    static const Row rows[] = {
        {"ga", "g", "a", "が"}, {"gi", "g", "i", "ぎ"}, {"gu", "g", "u", "ぐ"}, {"ge", "g", "e", "げ"}, {"go", "g", "o", "ご"},
        {"za", "z", "a", "ざ"}, {"ji", "j", "i", "じ"}, {"zu", "z", "u", "ず"}, {"ze", "z", "e", "ぜ"}, {"zo", "z", "o", "ぞ"},
        {"da", "d", "a", "だ"}, {"de", "d", "e", "で"}, {"do", "d", "o", "ど"},
        {"ba", "b", "a", "ば"}, {"bi", "b", "i", "び"}, {"bu", "b", "u", "ぶ"}, {"be", "b", "e", "べ"}, {"bo", "b", "o", "ぼ"},
        {"pa", "p", "a", "ぱ"}, {"pi", "p", "i", "ぴ"}, {"pu", "p", "u", "ぷ"}, {"pe", "p", "e", "ぺ"}, {"po", "p", "o", "ぽ"},
        {"kya", "ky", "a", "きゃ"}, {"kyu", "ky", "u", "きゅ"}, {"kyo", "ky", "o", "きょ"},
        {"sha", "sh", "a", "しゃ"}, {"shu", "sh", "u", "しゅ"}, {"sho", "sh", "o", "しょ"},
        {"cha", "ch", "a", "ちゃ"}, {"chu", "ch", "u", "ちゅ"}, {"cho", "ch", "o", "ちょ"},
        {"nya", "ny", "a", "にゃ"}, {"nyu", "ny", "u", "にゅ"}, {"nyo", "ny", "o", "にょ"},
        {"hya", "hy", "a", "ひゃ"}, {"hyu", "hy", "u", "ひゅ"}, {"hyo", "hy", "o", "ひょ"},
        {"mya", "my", "a", "みゃ"}, {"myu", "my", "u", "みゅ"}, {"myo", "my", "o", "みょ"},
        {"rya", "ry", "a", "りゃ"}, {"ryu", "ry", "u", "りゅ"}, {"ryo", "ry", "o", "りょ"},
        {"gya", "gy", "a", "ぎゃ"}, {"gyu", "gy", "u", "ぎゅ"}, {"gyo", "gy", "o", "ぎょ"},
        {"ja", "j", "a", "じゃ"}, {"ju", "j", "u", "じゅ"}, {"jo", "j", "o", "じょ"},
        {"bya", "by", "a", "びゃ"}, {"byu", "by", "u", "びゅ"}, {"byo", "by", "o", "びょ"},
        {"pya", "py", "a", "ぴゃ"}, {"pyu", "py", "u", "ぴゅ"}, {"pyo", "py", "o", "ぴょ"},
    };
    for (const auto &row : rows)
    {
        set.entries.push_back(MakeJapaneseCv(row.id, row.consonant, row.vowel, row.native));
    }
    return set;
}

PhonemeSet English()
{
    PhonemeSet set;
    set.id = "en-cv-basic";
    set.name = "English (vowels + CV syllables)";
    set.language = "en";
    set.languageName = "English";
    set.description = "General American monophthongs and diphthongs plus every common consonant "
                      "paired with three cardinal vowels. A starting point for an English CV bank; "
                      "English singing ideally also needs VC and CCV recordings (add them as a custom list).";
    set.vowels = {
        {"aa", 730, 1090}, {"ae", 660, 1720}, {"ah", 640, 1190}, {"ao", 570, 840}, {"eh", 530, 1840},
        {"ih", 390, 1990}, {"iy", 270, 2290}, {"uh", 440, 1020}, {"uw", 300, 870}, {"er", 490, 1350},
        {"ay", 730, 1090}, {"ey", 530, 1840}, {"ow", 570, 840}, {"aw", 730, 1090}, {"oy", 570, 840},
    };
    struct VowelRow
    {
        const char *id;
        const char *display;
        const char *example;
    };
    static const VowelRow vowels[] = {
        {"aa", "AH", "'a' in 'father'"}, {"ae", "AE", "'a' in 'cat'"}, {"ah", "UH", "'u' in 'cup'"},
        {"ao", "AW", "'aw' in 'law'"}, {"eh", "EH", "'e' in 'bed'"}, {"ih", "IH", "'i' in 'sit'"},
        {"iy", "EE", "'ee' in 'see'"}, {"uh", "OO (short)", "'oo' in 'book'"}, {"uw", "OO", "'oo' in 'food'"},
        {"er", "ER", "'er' in 'her'"}, {"ay", "EYE", "'i' in 'time'"}, {"ey", "AY", "'a' in 'day'"},
        {"ow", "OH", "'o' in 'go'"}, {"aw", "OW", "'ow' in 'now'"}, {"oy", "OY", "'oy' in 'boy'"},
    };
    for (const auto &v : vowels)
    {
        PhonemeEntry e = MakeVowel(v.id, "", std::string("Say ") + v.example + " and hold the vowel steady.", v.example);
        e.display = v.display;
        set.entries.push_back(e);
    }
    struct ConsonantRow
    {
        const char *symbol;
        const char *spelling;
        ConsonantClass consonantClass;
        const char *guide;
    };
    static const ConsonantRow consonants[] = {
        {"p", "P", ConsonantClass::Plosive, "Crisp 'p' as in 'pin'."},
        {"b", "B", ConsonantClass::Plosive, "Voiced 'b' as in 'bin'."},
        {"t", "T", ConsonantClass::Plosive, "Crisp 't' as in 'tin'."},
        {"d", "D", ConsonantClass::Plosive, "Voiced 'd' as in 'din'."},
        {"k", "K", ConsonantClass::Plosive, "'k' as in 'kin'."},
        {"g", "G", ConsonantClass::Plosive, "'g' as in 'go'."},
        {"f", "F", ConsonantClass::Fricative, "'f' with the top teeth on the lower lip."},
        {"v", "V", ConsonantClass::Fricative, "Buzzing 'v'."},
        {"th", "TH", ConsonantClass::Fricative, "'th' as in 'thin', tongue between the teeth."},
        {"s", "S", ConsonantClass::Fricative, "Clean 's' as in 'see'."},
        {"z", "Z", ConsonantClass::Fricative, "Buzzing 'z' as in 'zoo'."},
        {"sh", "SH", ConsonantClass::Fricative, "'sh' as in 'she'."},
        {"ch", "CH", ConsonantClass::Affricate, "'ch' as in 'cheese'."},
        {"j", "J", ConsonantClass::Affricate, "'j' as in 'jam'."},
        {"h", "H", ConsonantClass::Fricative, "Breathy 'h' as in 'hat'."},
        {"m", "M", ConsonantClass::Nasal, "Hum 'm', lips closed."},
        {"n", "N", ConsonantClass::Nasal, "Hum 'n', tongue behind the teeth."},
        {"l", "L", ConsonantClass::Approximant, "Clear 'l' as in 'leaf'."},
        {"r", "R", ConsonantClass::Approximant, "American 'r' as in 'red'."},
        {"w", "W", ConsonantClass::Approximant, "'w' as in 'we', rounded lips."},
        {"y", "Y", ConsonantClass::Approximant, "'y' as in 'yes'."},
    };
    struct CvVowel
    {
        const char *vowel;
        const char *spelling;
        const char *guide;
    };
    static const CvVowel cv_vowels[] = {
        {"aa", "AH", "then an open 'ah'."},
        {"iy", "EE", "then a bright 'ee'."},
        {"uw", "OO", "then a rounded 'oo'."},
    };
    for (const auto &c : consonants)
    {
        for (const auto &v : cv_vowels)
        {
            PhonemeEntry e;
            e.id = std::string(c.symbol) + "_" + v.vowel;
            e.display = std::string(c.spelling) + v.spelling;
            e.consonant = c.symbol;
            e.vowel = v.vowel;
            e.consonantClass = c.consonantClass;
            e.kind = PhonemeKind::ConsonantVowel;
            e.group = std::string(c.spelling) + " syllables";
            e.guide = std::string(c.guide) + " " + v.guide;
            set.entries.push_back(e);
        }
    }
    return set;
}

PhonemeSet Spanish()
{
    PhonemeSet set;
    set.id = "es-cv-basic";
    set.name = "Spanish (CV syllables)";
    set.language = "es";
    set.languageName = "Spanish";
    set.description = "The five Spanish vowels and the main consonant + vowel syllables.";
    set.vowels = {{"a", 750, 1350}, {"e", 480, 1900}, {"i", 300, 2300}, {"o", 480, 900}, {"u", 330, 800}};
    set.entries.push_back(MakeVowel("a", "", "Open 'a' as in 'casa'.", "casa"));
    set.entries.push_back(MakeVowel("e", "", "Pure 'e' as in 'mesa', no glide.", "mesa"));
    set.entries.push_back(MakeVowel("i", "", "Bright 'i' as in 'sí'.", "sí"));
    set.entries.push_back(MakeVowel("o", "", "Pure 'o' as in 'loco', no glide.", "loco"));
    set.entries.push_back(MakeVowel("u", "", "Rounded 'u' as in 'luna'.", "luna"));
    struct ConsonantRow
    {
        const char *symbol;
        ConsonantClass consonantClass;
        const char *guide;
    };
    static const ConsonantRow consonants[] = {
        {"b", ConsonantClass::Plosive, "Soft 'b' as in 'boca'."},
        {"ch", ConsonantClass::Affricate, "'ch' as in 'chico'."},
        {"d", ConsonantClass::Plosive, "Dental 'd' as in 'dos'."},
        {"f", ConsonantClass::Fricative, "'f' as in 'fuego'."},
        {"g", ConsonantClass::Plosive, "'g' as in 'gato'."},
        {"j", ConsonantClass::Fricative, "Spanish 'j' (a raspy 'h') as in 'jota'."},
        {"k", ConsonantClass::Plosive, "'k' / 'c' as in 'casa', no puff of air."},
        {"l", ConsonantClass::Approximant, "Clear 'l' as in 'luna'."},
        {"m", ConsonantClass::Nasal, "'m' as in 'mamá'."},
        {"n", ConsonantClass::Nasal, "'n' as in 'nada'."},
        {"ny", ConsonantClass::Nasal, "'ñ' as in 'niño'."},
        {"p", ConsonantClass::Plosive, "'p' as in 'papá', no puff of air."},
        {"r", ConsonantClass::Approximant, "Single tapped 'r' as in 'pero'."},
        {"rr", ConsonantClass::Approximant, "Rolled 'rr' as in 'perro'."},
        {"s", ConsonantClass::Fricative, "'s' as in 'sol'."},
        {"t", ConsonantClass::Plosive, "Dental 't' as in 'taza', no puff of air."},
        {"y", ConsonantClass::Approximant, "'y' as in 'yo'."},
    };
    static const char *vowels[] = {"a", "e", "i", "o", "u"};
    for (const auto &c : consonants)
    {
        for (const char *v : vowels)
        {
            PhonemeEntry e;
            e.id = std::string(c.symbol) + v;
            e.display = Upper(std::string(c.symbol) == "ny" ? std::string("Ñ") + v : e.id);
            if (std::string(c.symbol) == "ny")
            {
                e.display = std::string("NY") + Upper(v);
            }
            e.consonant = c.symbol;
            e.vowel = v;
            e.consonantClass = c.consonantClass;
            e.kind = PhonemeKind::ConsonantVowel;
            e.group = Upper(c.symbol) + " row";
            e.guide = std::string(c.guide) + " Then a pure '" + v + "'.";
            set.entries.push_back(e);
        }
    }
    return set;
}
} // namespace

const char *ToString(PhonemeKind kind)
{
    switch (kind)
    {
    case PhonemeKind::Vowel:
        return "vowel";
    case PhonemeKind::ConsonantVowel:
        return "cv";
    case PhonemeKind::Consonant:
        return "consonant";
    case PhonemeKind::Phrase:
        return "phrase";
    }
    return "cv";
}

const char *ToString(ConsonantClass consonant_class)
{
    switch (consonant_class)
    {
    case ConsonantClass::None:
        return "none";
    case ConsonantClass::Plosive:
        return "plosive";
    case ConsonantClass::Fricative:
        return "fricative";
    case ConsonantClass::Affricate:
        return "affricate";
    case ConsonantClass::Nasal:
        return "nasal";
    case ConsonantClass::Approximant:
        return "approximant";
    }
    return "none";
}

PhonemeKind PhonemeKindFromString(const std::string &text)
{
    if (text == "vowel")
    {
        return PhonemeKind::Vowel;
    }
    if (text == "consonant")
    {
        return PhonemeKind::Consonant;
    }
    if (text == "phrase")
    {
        return PhonemeKind::Phrase;
    }
    return PhonemeKind::ConsonantVowel;
}

ConsonantClass ConsonantClassFromString(const std::string &text)
{
    if (text == "plosive")
    {
        return ConsonantClass::Plosive;
    }
    if (text == "fricative")
    {
        return ConsonantClass::Fricative;
    }
    if (text == "affricate")
    {
        return ConsonantClass::Affricate;
    }
    if (text == "nasal")
    {
        return ConsonantClass::Nasal;
    }
    if (text == "approximant")
    {
        return ConsonantClass::Approximant;
    }
    return ConsonantClass::None;
}

std::vector<PhonemeSet> BuiltInPhonemeSets()
{
    return {JapaneseBasic(), JapaneseExtended(), English(), Spanish()};
}

static std::optional<PhonemeSet> ParsePhonemeSetJsonUnchecked(const std::string &text, std::string *error)
{
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object())
    {
        if (error)
        {
            *error = "invalid JSON";
        }
        return std::nullopt;
    }
    PhonemeSet set;
    set.id = json.value("id", "");
    set.name = json.value("name", set.id);
    set.language = json.value("language", "");
    set.languageName = json.value("languageName", set.language);
    set.description = json.value("description", "");
    if (set.id.empty() || !json.contains("entries") || !json["entries"].is_array())
    {
        if (error)
        {
            *error = "a phoneme set needs an \"id\" and an \"entries\" array";
        }
        return std::nullopt;
    }
    if (json.contains("vowels") && json["vowels"].is_array())
    {
        for (const auto &v : json["vowels"])
        {
            if (!v.is_object())
            {
                continue;
            }
            set.vowels.push_back({v.value("vowel", ""), v.value("f1", 500.0f), v.value("f2", 1500.0f)});
        }
    }
    for (const auto &item : json["entries"])
    {
        if (!item.is_object())
        {
            continue;
        }
        PhonemeEntry e;
        e.id = item.value("id", "");
        if (e.id.empty())
        {
            continue;
        }
        e.display = item.value("display", Upper(e.id));
        e.native = item.value("native", "");
        e.consonant = item.value("consonant", "");
        e.vowel = item.value("vowel", "");
        e.group = item.value("group", "");
        e.guide = item.value("guide", "");
        e.example = item.value("example", "");
        e.kind = PhonemeKindFromString(item.value("kind", e.consonant.empty() ? "vowel" : "cv"));
        e.consonantClass = ConsonantClassFromString(item.value("consonantClass", "none"));
        set.entries.push_back(e);
    }
    if (set.entries.empty())
    {
        if (error)
        {
            *error = "phoneme set has no valid entries";
        }
        return std::nullopt;
    }
    return set;
}

std::optional<PhonemeSet> ParsePhonemeSetJson(const std::string &text, std::string *error)
{
    return GuardJsonRead(
        [&] { return ParsePhonemeSetJsonUnchecked(text, error); },
        [&]
        {
            if (error)
            {
                *error = "a field has a value of the wrong type";
            }
            return std::optional<PhonemeSet>{};
        });
}

std::string PhonemeSetToJson(const PhonemeSet &set)
{
    nlohmann::json json;
    json["id"] = set.id;
    json["name"] = set.name;
    json["language"] = set.language;
    json["languageName"] = set.languageName;
    json["description"] = set.description;
    json["vowels"] = nlohmann::json::array();
    for (const auto &v : set.vowels)
    {
        json["vowels"].push_back({{"vowel", v.vowel}, {"f1", v.f1}, {"f2", v.f2}});
    }
    json["entries"] = nlohmann::json::array();
    for (const auto &e : set.entries)
    {
        json["entries"].push_back({
            {"id", e.id},
            {"display", e.display},
            {"native", e.native},
            {"consonant", e.consonant},
            {"vowel", e.vowel},
            {"group", e.group},
            {"guide", e.guide},
            {"example", e.example},
            {"kind", ToString(e.kind)},
            {"consonantClass", ToString(e.consonantClass)},
        });
    }
    return json.dump(2);
}

std::vector<PhonemeSet> LoadPhonemeSets(const std::vector<std::string> &directories)
{
    std::vector<PhonemeSet> sets = BuiltInPhonemeSets();
    for (const auto &directory : directories)
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(directory, ec))
        {
            continue;
        }
        std::vector<std::filesystem::path> files;
        for (const auto &entry : std::filesystem::directory_iterator(directory, ec))
        {
            if (entry.path().extension() == ".json")
            {
                files.push_back(entry.path());
            }
        }
        std::sort(files.begin(), files.end());
        for (const auto &file : files)
        {
            const auto text = ReadTextFile(file.string());
            if (!text)
            {
                continue;
            }
            auto set = ParsePhonemeSetJson(*text, nullptr);
            if (!set)
            {
                continue;
            }
            auto existing = std::find_if(sets.begin(), sets.end(), [&](const PhonemeSet &s) { return s.id == set->id; });
            if (existing != sets.end())
            {
                *existing = *set;
            }
            else
            {
                sets.push_back(*set);
            }
        }
    }
    return sets;
}

const PhonemeEntry *FindEntry(const PhonemeSet &set, const std::string &id)
{
    for (const auto &e : set.entries)
    {
        if (e.id == id)
        {
            return &e;
        }
    }
    return nullptr;
}

const VowelTarget *FindVowelTarget(const PhonemeSet &set, const std::string &vowel)
{
    for (const auto &v : set.vowels)
    {
        if (v.vowel == vowel)
        {
            return &v;
        }
    }
    return nullptr;
}
} // namespace myvoice
