#include "core/dialogue_profile.h"
#include "core/archive.h"
#include "core/file_utils.h"
#include "core/wav.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
using nlohmann::json;

namespace myvoice
{
namespace
{
const char *PROFILE_FILE = "profile.json";

void SetError(std::string *error, const std::string &message)
{
    if (error)
    {
        *error = message;
    }
}

std::string ProfileToJson(const DialogueProfile &p)
{
    json j{
        {"format", "myvoice-dialogue-profile"},
        {"formatVersion", p.formatVersion},
        {"id", p.id},
        {"name", p.name},
        {"description", p.description},
        {"createdAt", p.createdAt},
        {"modifiedAt", p.modifiedAt},
        {"source", {{"kind", p.sourceKind}, {"voicebank", p.sourceVoicebank}, {"phoneme", p.sourcePhoneme}}},
        {"originalFile", p.originalFile},
        {"processedFile", p.processedFile},
        {"settings", p.settings},
        {"previewText", p.previewText},
    };
    return j.dump(2);
}

std::optional<DialogueProfile> ProfileFromJsonUnchecked(const std::string &text, std::string *error)
{
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || j.value("format", "") != "myvoice-dialogue-profile")
    {
        SetError(error, "not a MyVoice dialogue profile");
        return std::nullopt;
    }
    DialogueProfile p;
    p.formatVersion = j.value("formatVersion", 1);
    p.id = j.value("id", "");
    p.name = j.value("name", "Character");
    p.description = j.value("description", "");
    p.createdAt = j.value("createdAt", "");
    p.modifiedAt = j.value("modifiedAt", "");
    if (j.contains("source") && j["source"].is_object())
    {
        p.sourceKind = j["source"].value("kind", "recording");
        p.sourceVoicebank = j["source"].value("voicebank", "");
        p.sourcePhoneme = j["source"].value("phoneme", "");
    }
    p.originalFile = j.value("originalFile", p.originalFile);
    p.processedFile = j.value("processedFile", p.processedFile);
    if (j.contains("settings"))
    {
        p.settings = j["settings"].get<DialogueVoiceSettings>();
    }
    p.previewText = j.value("previewText", p.previewText);
    return p;
}

std::optional<DialogueProfile> ProfileFromJson(const std::string &text, std::string *error)
{
    return GuardJsonRead(
        [&] { return ProfileFromJsonUnchecked(text, error); },
        [&]
        {
            SetError(error, "profile.json contains a value of the wrong type");
            return std::optional<DialogueProfile>{};
        });
}
} // namespace

DialogueProfileStore::DialogueProfileStore(std::string root_directory) : root(std::move(root_directory))
{
    EnsureDirectory(root);
}

std::string DialogueProfileStore::UniqueDirectory(const std::string &name) const
{
    const std::string base = SanitizeFileName(name);
    std::string candidate = JoinPath(root, base);
    int suffix = 2;
    std::error_code ec;
    while (fs::exists(candidate, ec))
    {
        candidate = JoinPath(root, base + "_" + std::to_string(suffix++));
    }
    return candidate;
}

std::vector<DialogueProfileSummary> DialogueProfileStore::List() const
{
    std::vector<DialogueProfileSummary> result;
    std::error_code ec;
    if (!fs::is_directory(root, ec))
    {
        return result;
    }
    for (const auto &item : fs::directory_iterator(root, ec))
    {
        if (!item.is_directory())
        {
            continue;
        }
        auto profile = Load(item.path().string(), nullptr);
        if (profile)
        {
            result.push_back({profile->directory, profile->name, profile->settings.presetId, profile->modifiedAt});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) { return a.modifiedAt > b.modifiedAt; });
    return result;
}

std::optional<DialogueProfile> DialogueProfileStore::Create(const std::string &name, const AudioBuffer &raw, const std::string &preset_id, std::string *error) const
{
    if (name.empty())
    {
        SetError(error, "Please give the character a name.");
        return std::nullopt;
    }
    DialogueProfile profile;
    profile.id = MakeUniqueId("dp_");
    profile.name = name;
    profile.createdAt = CurrentIsoTimestamp();
    if (auto preset = DialoguePresetSettings(preset_id))
    {
        profile.settings = *preset;
    }
    profile.directory = UniqueDirectory(name);
    EnsureDirectory(JoinPath(profile.directory, "samples"));
    EnsureDirectory(JoinPath(profile.directory, "presets"));
    if (!ReplaceSample(profile, raw))
    {
        SetError(error, "Cannot write the character's samples.");
        return std::nullopt;
    }
    if (!Save(profile))
    {
        SetError(error, "Cannot write profile.json.");
        return std::nullopt;
    }
    return profile;
}

std::optional<DialogueProfile> DialogueProfileStore::Load(const std::string &directory, std::string *error) const
{
    const std::string path = JoinPath(directory, PROFILE_FILE);
    auto text = ReadTextFile(path);
    std::optional<DialogueProfile> profile;
    if (text)
    {
        profile = ProfileFromJson(*text, error);
    }
    if (!profile)
    {
        if (auto backup = ReadTextFile(path + ".bak"))
        {
            profile = ProfileFromJson(*backup, nullptr);
        }
    }
    if (!profile)
    {
        if (!text)
        {
            SetError(error, "Cannot read " + path);
        }
        return std::nullopt;
    }
    profile->directory = directory;
    return profile;
}

bool DialogueProfileStore::Save(DialogueProfile &profile) const
{
    profile.modifiedAt = CurrentIsoTimestamp();
    return WriteFileAtomic(JoinPath(profile.directory, PROFILE_FILE), ProfileToJson(profile));
}

bool DialogueProfileStore::ReplaceSample(DialogueProfile &profile, const AudioBuffer &raw) const
{
    const AudioBuffer processed = PrepareDialogueSample(raw);
    return WriteWavFile(JoinPath(profile.directory, profile.originalFile), raw, WavSampleFormat::Float32) &&
           WriteWavFile(JoinPath(profile.directory, profile.processedFile), processed, WavSampleFormat::Pcm24);
}

bool DialogueProfileStore::SavePreset(const DialogueProfile &profile, const std::string &preset_name) const
{
    json j = profile.settings;
    j["name"] = preset_name;
    return WriteFileAtomic(JoinPath(profile.directory, "presets/" + SanitizeFileName(preset_name) + ".json"), j.dump(2));
}

std::vector<std::string> DialogueProfileStore::ListPresets(const DialogueProfile &profile) const
{
    std::vector<std::string> names;
    std::error_code ec;
    const std::string directory = JoinPath(profile.directory, "presets");
    if (!fs::is_directory(directory, ec))
    {
        return names;
    }
    for (const auto &file : fs::directory_iterator(directory, ec))
    {
        if (file.path().extension() == ".json")
        {
            names.push_back(file.path().stem().string());
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::optional<DialogueVoiceSettings> DialogueProfileStore::LoadPreset(const DialogueProfile &profile, const std::string &preset_name) const
{
    auto text = ReadTextFile(JoinPath(profile.directory, "presets/" + preset_name + ".json"));
    if (!text)
    {
        return std::nullopt;
    }
    const json j = json::parse(*text, nullptr, false);
    if (j.is_discarded())
    {
        return std::nullopt;
    }
    return GuardJsonRead([&] { return std::optional<DialogueVoiceSettings>(j.get<DialogueVoiceSettings>()); }, [] { return std::optional<DialogueVoiceSettings>{}; });
}

std::optional<std::string> DialogueProfileStore::Duplicate(const std::string &directory, const std::string &new_name, std::string *error) const
{
    const std::string target = UniqueDirectory(new_name);
    std::error_code ec;
    fs::copy(directory, target, fs::copy_options::recursive, ec);
    if (ec)
    {
        SetError(error, ec.message());
        return std::nullopt;
    }
    auto profile = Load(target, error);
    if (!profile)
    {
        return std::nullopt;
    }
    profile->id = MakeUniqueId("dp_");
    profile->name = new_name;
    Save(*profile);
    return target;
}

bool DialogueProfileStore::Delete(const std::string &directory, std::string *error) const
{
    std::error_code ec;
    if (fs::weakly_canonical(directory, ec).parent_path() != fs::weakly_canonical(root, ec) || !FileExists(JoinPath(directory, PROFILE_FILE)))
    {
        SetError(error, "Refusing to delete a folder that is not a dialogue profile.");
        return false;
    }
    fs::remove_all(directory, ec);
    if (ec)
    {
        SetError(error, ec.message());
        return false;
    }
    return true;
}

std::optional<AudioBuffer> DialogueProfileStore::LoadProcessedSample(const DialogueProfile &profile) const
{
    return ReadWavFile(JoinPath(profile.directory, profile.processedFile));
}

std::optional<AudioBuffer> DialogueProfileStore::LoadOriginalSample(const DialogueProfile &profile) const
{
    return ReadWavFile(JoinPath(profile.directory, profile.originalFile));
}

std::string BuildGameDialogueConfig(const DialogueProfile &p, const std::vector<std::string> &blip_files)
{
    const auto &s = p.settings;
    json j{
        {"format", "myvoice-dialogue-config"},
        {"formatVersion", 1},
        {"character", p.name},
        {"blips", blip_files},
        {"selection", s.randomizeVariation ? "random" : "per_letter"},
        {"charactersPerSecond", s.charactersPerSecond},
        {"charactersPerBlip", s.charactersPerBlip},
        {"randomPitchSemitones", s.randomPitchSemitones},
        {"randomVolume", s.randomVolume},
        {"vowelPitchSemitones", s.vowelConsonantVariation ? s.vowelPitchSemitones : 0.0f},
        {"consonantPitchSemitones", s.vowelConsonantVariation ? s.consonantPitchSemitones : 0.0f},
        {"commaPauseMs", s.commaPauseMs},
        {"sentencePauseMs", s.sentencePauseMs},
        {"pan", s.pan},
        {"volume", s.volume},
        {"usage", "Reveal one character every 1/charactersPerSecond s; play a blip every charactersPerBlip letters "
                  "(skip spaces and punctuation), choosing a file from 'blips' and applying the random pitch/volume; "
                  "pause after commas and sentence ends."},
    };
    return j.dump(2);
}

std::optional<std::vector<uint8_t>> DialogueProfileStore::Export(const DialogueProfile &profile, int variation_count, std::string *error) const
{
    std::vector<ArchiveEntry> entries;
    const std::string prefix = SanitizeFileName(profile.name);
    if (!AddDirectoryToArchive(profile.directory, prefix, entries))
    {
        SetError(error, "Cannot read the profile folder.");
        return std::nullopt;
    }
    auto sample = LoadProcessedSample(profile);
    if (!sample)
    {
        SetError(error, "The processed sample is missing.");
        return std::nullopt;
    }
    std::vector<std::string> files;
    const auto variations = RenderVariations(*sample, profile.settings, std::max(1, variation_count), 44100);
    for (size_t i = 0; i < variations.size(); ++i)
    {
        const std::string file = "blips/" + prefix + "_" + std::to_string(i + 1) + ".wav";
        entries.push_back({prefix + "/" + file, EncodeWav(variations[i], WavSampleFormat::Pcm16)});
        files.push_back(file);
    }
    const std::string config = BuildGameDialogueConfig(profile, files);
    entries.push_back({prefix + "/game_config.json", std::vector<uint8_t>(config.begin(), config.end())});
    return WriteZip(entries);
}

std::optional<std::string> DialogueProfileStore::Import(const std::vector<uint8_t> &zip_bytes, std::string *error) const
{
    auto entries = ReadZip(zip_bytes, error);
    if (!entries)
    {
        return std::nullopt;
    }
    std::string prefix;
    std::string profile_json;
    for (const auto &entry : *entries)
    {
        const fs::path path(entry.path);
        if (path.filename() == PROFILE_FILE)
        {
            prefix = path.parent_path().generic_string();
            profile_json.assign(entry.data.begin(), entry.data.end());
            break;
        }
    }
    auto profile = ProfileFromJson(profile_json, error);
    if (!profile)
    {
        return std::nullopt;
    }
    std::vector<ArchiveEntry> contents;
    for (auto &entry : *entries)
    {
        std::string relative = entry.path;
        if (!prefix.empty())
        {
            if (relative.rfind(prefix + "/", 0) != 0)
            {
                continue;
            }
            relative = relative.substr(prefix.size() + 1);
        }
        contents.push_back({relative, std::move(entry.data)});
    }
    const std::string target = UniqueDirectory(profile->name);
    if (!ExtractArchive(contents, target, error))
    {
        std::error_code ec;
        fs::remove_all(target, ec);
        return std::nullopt;
    }
    return target;
}
} // namespace myvoice
