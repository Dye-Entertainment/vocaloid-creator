#pragma once
#include "core/voicebank.h"

#include <optional>
#include <string>
#include <vector>

namespace myvoice
{
struct VoicebankSummary
{
    std::string directory;
    std::string name;
    std::string creator;
    std::string language;
    std::string phonemeSetName;
    std::string modifiedAt;
    Completion completion;
    bool recovered = false; // loaded from voicebank.json.bak
};

struct NewVoicebankInfo
{
    std::string name;
    std::string creator;
    std::string description;
    std::string inputDevice;
    std::string qualityPreset = "high";
    PhonemeSet phonemeSet;
    ProcessingSettings processing;
};

// File layout of one voicebank:
//   <root>/<folder>/voicebank.json            bank metadata (atomic save, .bak kept)
//   <root>/<folder>/recordings/raw/*.wav       untouched microphone takes
//   <root>/<folder>/recordings/processed/*.wav cleaned takes used for synthesis
//   <root>/<folder>/metadata/*.json            per-take analysis, processing log, pitch contour
//   <root>/<folder>/previews/                  rendered previews (dialogue, singing)
class VoicebankStore final
{
  public:
    explicit VoicebankStore(std::string root_directory);

    [[nodiscard]] const std::string &Root() const
    {
        return root;
    }

    std::vector<VoicebankSummary> List() const;
    std::optional<Voicebank> Create(const NewVoicebankInfo &info, std::string *error);
    // Loads voicebank.json, falling back to the .bak copy and re-attaching orphaned raw takes.
    std::optional<Voicebank> Load(const std::string &directory, std::string *error, bool *recovered = nullptr) const;
    bool Save(Voicebank &bank) const;
    std::optional<std::string> Rename(Voicebank &bank, const std::string &new_name, std::string *error) const;
    std::optional<std::string> RenameDirectory(const std::string &directory, const std::string &new_name, std::string *error) const;
    std::optional<std::string> Duplicate(const std::string &directory, const std::string &new_name, std::string *error) const;
    bool Delete(const std::string &directory, std::string *error) const;

    // Writes a ZIP containing the whole bank plus UTAU-compatible oto.ini/character.txt.
    std::optional<std::vector<uint8_t>> Export(const Voicebank &bank, std::string *error) const;
    std::optional<std::string> Import(const std::vector<uint8_t> &zip_bytes, std::string *error) const;

    std::string UniqueDirectory(const std::string &name) const;

  private:
    std::string root;
};

std::string AbsolutePath(const Voicebank &bank, const std::string &relative);

// Taking a recording is split in two so the expensive part can run on a worker thread:
// PrepareTake only reads its inputs and returns the processed audio; CommitTake writes the
// raw/processed WAVs and metadata and updates the bank (it does not save voicebank.json).
struct PreparedTake
{
    AudioBuffer raw;
    ProcessingResult processing;
    std::vector<PitchFrame> pitch;
    std::string phonemeId;
    std::string takeId; // set when reprocessing an existing take
};

PreparedTake PrepareTake(
    const AudioBuffer &raw, const PhonemeEntry &entry, const PhonemeSet &set,
    const ProcessingSettings &settings, int target_rate
);
// Re-runs processing from the raw file of an existing take (never from processed audio).
std::optional<PreparedTake> PrepareReprocess(
    const Voicebank &bank, const std::string &phoneme_id, const std::string &take_id,
    const ProcessingSettings &settings, std::string *error
);

struct CommitResult
{
    bool ok = false;
    std::string takeId;
    std::string error;
};

CommitResult CommitTake(Voicebank &bank, const PreparedTake &prepared, const std::string &input_device);
CommitResult CommitReprocess(Voicebank &bank, const PreparedTake &prepared);
bool DeleteTake(Voicebank &bank, const std::string &phoneme_id, const std::string &take_id);
void ApproveTake(Voicebank &bank, const std::string &phoneme_id, const std::string &take_id, bool approved);
} // namespace myvoice
