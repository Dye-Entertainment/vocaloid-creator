#pragma once
#include "core/dialogue.h"

#include <optional>
#include <string>
#include <vector>

namespace myvoice
{
// A character voice for the Retro Dialogue Studio. Layout on disk:
//   <root>/<folder>/profile.json
//   <root>/<folder>/samples/original.wav   untouched recording (or copied voicebank take)
//   <root>/<folder>/samples/processed.wav  cleaned sample used for blips
//   <root>/<folder>/presets/*.json         saved variations of the settings
struct DialogueProfile
{
    int formatVersion = 1;
    std::string id;
    std::string name; // character name
    std::string description;
    std::string createdAt;
    std::string modifiedAt;
    std::string sourceKind = "recording"; // "recording" or "voicebank"
    std::string sourceVoicebank;
    std::string sourcePhoneme;
    std::string originalFile = "samples/original.wav";
    std::string processedFile = "samples/processed.wav";
    DialogueVoiceSettings settings;
    std::string previewText = "Hello! Welcome to my world!";

    std::string directory; // runtime only
};

struct DialogueProfileSummary
{
    std::string directory;
    std::string name;
    std::string presetId;
    std::string modifiedAt;
};

class DialogueProfileStore final
{
  public:
    explicit DialogueProfileStore(std::string root_directory);
    [[nodiscard]] const std::string &Root() const
    {
        return root;
    }
    std::vector<DialogueProfileSummary> List() const;
    std::optional<DialogueProfile> Create(const std::string &name, const AudioBuffer &raw, const std::string &preset_id, std::string *error) const;
    std::optional<DialogueProfile> Load(const std::string &directory, std::string *error) const;
    bool Save(DialogueProfile &profile) const;
    bool ReplaceSample(DialogueProfile &profile, const AudioBuffer &raw) const;
    bool SavePreset(const DialogueProfile &profile, const std::string &preset_name) const;
    std::vector<std::string> ListPresets(const DialogueProfile &profile) const;
    std::optional<DialogueVoiceSettings> LoadPreset(const DialogueProfile &profile, const std::string &preset_name) const;
    std::optional<std::string> Duplicate(const std::string &directory, const std::string &new_name, std::string *error) const;
    bool Delete(const std::string &directory, std::string *error) const;

    // ZIP with the profile folder, rendered variations (WAV) and game_config.json.
    std::optional<std::vector<uint8_t>> Export(const DialogueProfile &profile, int variation_count, std::string *error) const;
    std::optional<std::string> Import(const std::vector<uint8_t> &zip_bytes, std::string *error) const;

    std::optional<AudioBuffer> LoadProcessedSample(const DialogueProfile &profile) const;
    std::optional<AudioBuffer> LoadOriginalSample(const DialogueProfile &profile) const;

  private:
    std::string UniqueDirectory(const std::string &name) const;
    std::string root;
};

// Engine-agnostic description of a dialogue voice for use in games.
std::string BuildGameDialogueConfig(const DialogueProfile &profile, const std::vector<std::string> &blip_files);
} // namespace myvoice
