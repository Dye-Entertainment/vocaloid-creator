#pragma once
#include "core/analysis.h"
#include "core/phoneme_set.h"
#include "core/processing.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// Voicebank data model. The on-disk format is documented in docs/voicebank_format.md.
namespace myvoice
{
constexpr int VOICEBANK_FORMAT_VERSION = 1;

enum class TakeApproval
{
    Pending,
    AutoApproved,
    ManuallyApproved,
    Rejected
};

struct SampleTake
{
    std::string id;
    int variation = 1;             // 1-based take number for this phoneme
    std::string expression = "normal"; // future: soft, power, whisper...
    std::string rawFile;           // relative to the voicebank directory
    std::string processedFile;
    std::string metadataFile;      // full analysis, processing log and pitch contour
    int rawSampleRate = 0;
    int sampleRate = 0;
    float durationSeconds = 0.0f;
    float peakDb = -120.0f;
    float rmsDb = -120.0f;
    float loudnessLufs = -120.0f;
    float noiseFloorDb = -120.0f;
    float snrDb = 0.0f;
    int qualityScore = 0;
    Verdict verdict = Verdict::Rejected;
    float pronunciationConfidence = 0.0f;
    float meanPitchHz = 0.0f;
    std::string recordedAt;
    std::string processedAt;
    ProcessingSettings processing;   // settings actually applied
    SampleTiming timing;
    TakeApproval approval = TakeApproval::Pending;
    std::vector<std::string> issues; // short messages from the last analysis
    std::string notes;
};

enum class PhonemeStatus
{
    Missing,
    NeedsReview,
    Approved
};

struct PhonemeRecord
{
    std::string phonemeId;
    std::string display;
    std::string consonant;
    std::string vowel;
    std::string group;
    PhonemeKind kind = PhonemeKind::ConsonantVowel;
    ConsonantClass consonantClass = ConsonantClass::None;
    std::string selectedTake; // id of the take used for synthesis
    std::vector<SampleTake> takes;
};

struct VoiceProfile
{
    float medianPitchHz = 0.0f;
    float minPitchHz = 0.0f;
    float maxPitchHz = 0.0f;
};

struct Voicebank
{
    int formatVersion = VOICEBANK_FORMAT_VERSION;
    std::string id;
    std::string name;
    std::string creator;
    std::string description;
    std::string language;
    std::string createdAt;
    std::string modifiedAt;
    std::string inputDevice;
    std::string qualityPreset = "high";
    int sampleRate = 48000;
    int bitDepth = 24;
    ProcessingSettings processing;
    PhonemeSet phonemeSet; // embedded copy so the bank is self-contained
    std::map<std::string, PhonemeRecord> phonemes;
    VoiceProfile voice;

    std::string directory; // runtime only, not serialised
};

struct QualityPreset
{
    std::string id;
    std::string name;
    std::string description;
    int sampleRate;
    int bitDepth;
};

std::vector<QualityPreset> QualityPresets();

const char *ToString(TakeApproval approval);
const char *ToString(PhonemeStatus status);

PhonemeStatus StatusOf(const PhonemeRecord &record);
PhonemeStatus StatusOf(const Voicebank &bank, const std::string &phoneme_id);
const SampleTake *SelectedTake(const PhonemeRecord &record);
SampleTake *SelectedTake(PhonemeRecord &record);
const SampleTake *SelectedTake(const Voicebank &bank, const std::string &phoneme_id);
SampleTake *FindTake(PhonemeRecord &record, const std::string &take_id);

struct Completion
{
    int total = 0;
    int approved = 0;
    int needsReview = 0;
    int missing = 0;
    [[nodiscard]] float Fraction() const
    {
        return total > 0 ? static_cast<float>(approved) / total : 0.0f;
    }
};

Completion ComputeCompletion(const Voicebank &bank);
// Index of the first phoneme in recording order that is not approved, or -1.
int NextIncompleteIndex(const Voicebank &bank, int start_index = 0);

PhonemeRecord &EnsureRecord(Voicebank &bank, const PhonemeEntry &entry);
void UpdateVoiceProfile(Voicebank &bank);

std::string VoicebankToJson(const Voicebank &bank);
std::optional<Voicebank> VoicebankFromJson(const std::string &text, std::string *error);

// Per-take sidecar written to metadata/<take>.json.
std::string TakeMetadataJson(
    const Voicebank &bank, const PhonemeRecord &record, const SampleTake &take,
    const QualityReport &raw_report, const QualityReport &processed_report,
    const std::vector<std::string> &processing_steps, const std::vector<PitchFrame> &pitch
);

// UTAU-compatible oto.ini text for the selected takes (processed files).
std::string BuildOtoIni(const Voicebank &bank);
} // namespace myvoice
