#include "core/voicebank_store.h"
#include "core/archive.h"
#include "core/file_utils.h"
#include "core/wav.h"

#include <algorithm>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace myvoice
{
namespace
{
const char *BANK_FILE = "voicebank.json";

void SetError(std::string *error, const std::string &message)
{
    if (error)
    {
        *error = message;
    }
}

bool CreateLayout(const std::string &directory)
{
    return EnsureDirectory(JoinPath(directory, "recordings/raw")) && EnsureDirectory(JoinPath(directory, "recordings/processed")) &&
           EnsureDirectory(JoinPath(directory, "metadata")) && EnsureDirectory(JoinPath(directory, "previews"));
}

// Re-attaches raw takes that exist on disk but are missing from voicebank.json (for example
// after a crash between writing the WAV and saving the bank). File names are <phoneme>__<take>.wav.
int RecoverOrphanTakes(Voicebank &bank)
{
    std::set<std::string> known;
    for (const auto &[id, record] : bank.phonemes)
    {
        for (const auto &take : record.takes)
        {
            known.insert(fs::path(take.rawFile).filename().string());
        }
    }
    int recovered = 0;
    std::error_code ec;
    const fs::path raw_dir = fs::path(bank.directory) / "recordings" / "raw";
    if (!fs::is_directory(raw_dir, ec))
    {
        return 0;
    }
    for (const auto &file : fs::directory_iterator(raw_dir, ec))
    {
        const std::string name = file.path().filename().string();
        if (file.path().extension() != ".wav" || known.count(name))
        {
            continue;
        }
        const std::string stem = file.path().stem().string();
        const size_t split = stem.find("__");
        if (split == std::string::npos)
        {
            continue;
        }
        const std::string phoneme = stem.substr(0, split);
        const PhonemeEntry *entry = FindEntry(bank.phonemeSet, phoneme);
        if (!entry)
        {
            continue;
        }
        auto audio = ReadWavFile(file.path().string());
        if (!audio)
        {
            continue;
        }
        PhonemeRecord &record = EnsureRecord(bank, *entry);
        SampleTake take;
        take.id = stem.substr(split + 2);
        take.variation = static_cast<int>(record.takes.size()) + 1;
        take.rawFile = "recordings/raw/" + name;
        take.rawSampleRate = audio->sampleRate;
        take.durationSeconds = static_cast<float>(DurationSeconds(*audio));
        take.approval = TakeApproval::Pending;
        take.notes = "Recovered after an unexpected shutdown; reprocess and review it.";
        record.takes.push_back(take);
        ++recovered;
    }
    return recovered;
}
} // namespace

VoicebankStore::VoicebankStore(std::string root_directory) : root(std::move(root_directory))
{
    EnsureDirectory(root);
}

std::string VoicebankStore::UniqueDirectory(const std::string &name) const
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

std::vector<VoicebankSummary> VoicebankStore::List() const
{
    std::vector<VoicebankSummary> result;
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
        const std::string directory = item.path().string();
        if (!FileExists(JoinPath(directory, BANK_FILE)) && !FileExists(JoinPath(directory, std::string(BANK_FILE) + ".bak")))
        {
            continue;
        }
        bool recovered = false;
        auto bank = Load(directory, nullptr, &recovered);
        if (!bank)
        {
            continue;
        }
        VoicebankSummary summary;
        summary.directory = directory;
        summary.name = bank->name;
        summary.creator = bank->creator;
        summary.language = bank->phonemeSet.languageName.empty() ? bank->language : bank->phonemeSet.languageName;
        summary.phonemeSetName = bank->phonemeSet.name;
        summary.modifiedAt = bank->modifiedAt;
        summary.completion = ComputeCompletion(*bank);
        summary.recovered = recovered;
        result.push_back(summary);
    }
    std::sort(result.begin(), result.end(), [](const VoicebankSummary &a, const VoicebankSummary &b) { return a.modifiedAt > b.modifiedAt; });
    return result;
}

std::optional<Voicebank> VoicebankStore::Create(const NewVoicebankInfo &info, std::string *error)
{
    if (info.name.empty())
    {
        SetError(error, "Please give the voicebank a name.");
        return std::nullopt;
    }
    if (info.phonemeSet.entries.empty())
    {
        SetError(error, "The selected recording list is empty.");
        return std::nullopt;
    }
    Voicebank bank;
    bank.id = MakeUniqueId("vb_");
    bank.name = info.name;
    bank.creator = info.creator;
    bank.description = info.description;
    bank.language = info.phonemeSet.language;
    bank.phonemeSet = info.phonemeSet;
    bank.inputDevice = info.inputDevice;
    bank.qualityPreset = info.qualityPreset;
    for (const auto &preset : QualityPresets())
    {
        if (preset.id == info.qualityPreset)
        {
            bank.sampleRate = preset.sampleRate;
            bank.bitDepth = preset.bitDepth;
        }
    }
    bank.processing = info.processing;
    bank.createdAt = CurrentIsoTimestamp();
    bank.directory = UniqueDirectory(info.name);
    if (!CreateLayout(bank.directory))
    {
        SetError(error, "Cannot create folder " + bank.directory);
        return std::nullopt;
    }
    if (!Save(bank))
    {
        SetError(error, "Cannot write voicebank.json in " + bank.directory);
        return std::nullopt;
    }
    return bank;
}

std::optional<Voicebank> VoicebankStore::Load(const std::string &directory, std::string *error, bool *recovered) const
{
    const std::string path = JoinPath(directory, BANK_FILE);
    std::string parse_error;
    std::optional<Voicebank> bank;
    if (auto text = ReadTextFile(path))
    {
        bank = VoicebankFromJson(*text, &parse_error);
    }
    bool from_backup = false;
    if (!bank)
    {
        if (auto text = ReadTextFile(path + ".bak"))
        {
            bank = VoicebankFromJson(*text, nullptr);
            from_backup = bank.has_value();
        }
    }
    if (!bank)
    {
        SetError(error, parse_error.empty() ? "Cannot read " + path : parse_error);
        return std::nullopt;
    }
    bank->directory = directory;
    CreateLayout(directory);
    const int orphans = RecoverOrphanTakes(*bank);
    if (recovered)
    {
        *recovered = from_backup || orphans > 0;
    }
    return bank;
}

bool VoicebankStore::Save(Voicebank &bank) const
{
    bank.modifiedAt = CurrentIsoTimestamp();
    UpdateVoiceProfile(bank);
    return WriteFileAtomic(JoinPath(bank.directory, BANK_FILE), VoicebankToJson(bank));
}

std::optional<std::string> VoicebankStore::RenameDirectory(const std::string &directory, const std::string &new_name, std::string *error) const
{
    auto bank = Load(directory, error);
    if (!bank)
    {
        return std::nullopt;
    }
    return Rename(*bank, new_name, error);
}

std::optional<std::string> VoicebankStore::Rename(Voicebank &bank, const std::string &new_name, std::string *error) const
{
    if (new_name.empty())
    {
        SetError(error, "The name cannot be empty.");
        return std::nullopt;
    }
    bank.name = new_name;
    std::error_code ec;
    const std::string wanted = JoinPath(root, SanitizeFileName(new_name));
    if (fs::path(wanted) != fs::path(bank.directory) && !fs::exists(wanted, ec))
    {
        fs::rename(bank.directory, wanted, ec);
        if (!ec)
        {
            bank.directory = wanted;
        }
    }
    if (!Save(bank))
    {
        SetError(error, "Cannot save the renamed voicebank.");
        return std::nullopt;
    }
    return bank.directory;
}

std::optional<std::string> VoicebankStore::Duplicate(const std::string &directory, const std::string &new_name, std::string *error) const
{
    const std::string target = UniqueDirectory(new_name);
    std::error_code ec;
    fs::copy(directory, target, fs::copy_options::recursive, ec);
    if (ec)
    {
        SetError(error, "Copy failed: " + ec.message());
        return std::nullopt;
    }
    auto bank = Load(target, error);
    if (!bank)
    {
        return std::nullopt;
    }
    bank->id = MakeUniqueId("vb_");
    bank->name = new_name;
    if (!Save(*bank))
    {
        SetError(error, "Cannot save the copy.");
        return std::nullopt;
    }
    return target;
}

bool VoicebankStore::Delete(const std::string &directory, std::string *error) const
{
    std::error_code ec;
    const fs::path canonical_root = fs::weakly_canonical(root, ec);
    const fs::path canonical_dir = fs::weakly_canonical(directory, ec);
    if (canonical_dir.parent_path() != canonical_root || !FileExists(JoinPath(directory, BANK_FILE)))
    {
        SetError(error, "Refusing to delete a folder that is not a voicebank inside the library.");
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

std::optional<std::vector<uint8_t>> VoicebankStore::Export(const Voicebank &bank, std::string *error) const
{
    std::vector<ArchiveEntry> entries;
    const std::string prefix = SanitizeFileName(bank.name);
    if (!AddDirectoryToArchive(bank.directory, prefix, entries))
    {
        SetError(error, "Cannot read the voicebank folder.");
        return std::nullopt;
    }
    const std::string oto = BuildOtoIni(bank);
    entries.push_back({prefix + "/recordings/processed/oto.ini", std::vector<uint8_t>(oto.begin(), oto.end())});
    const std::string character = "name=" + bank.name + "\r\nauthor=" + bank.creator + "\r\n";
    entries.push_back({prefix + "/recordings/processed/character.txt", std::vector<uint8_t>(character.begin(), character.end())});
    const std::string readme = "MyVoice voicebank \"" + bank.name + "\"\n\n"
                               "voicebank.json        metadata (format: myvoice-voicebank v" + std::to_string(bank.formatVersion) + ")\n"
                               "recordings/raw/       original microphone takes\n"
                               "recordings/processed/ cleaned samples + UTAU-style oto.ini\n"
                               "metadata/             per-take analysis and pitch contours\n\n"
                               "Import this ZIP in MyVoice (Voicebank Manager > Import).\n";
    entries.push_back({prefix + "/README.txt", std::vector<uint8_t>(readme.begin(), readme.end())});
    return WriteZip(entries);
}

std::optional<std::string> VoicebankStore::Import(const std::vector<uint8_t> &zip_bytes, std::string *error) const
{
    auto entries = ReadZip(zip_bytes, error);
    if (!entries)
    {
        return std::nullopt;
    }
    std::string bank_prefix;
    bool found = false;
    for (const auto &entry : *entries)
    {
        const fs::path path(entry.path);
        if (path.filename() == BANK_FILE)
        {
            bank_prefix = path.parent_path().generic_string();
            found = true;
            break;
        }
    }
    if (!found)
    {
        SetError(error, "The archive does not contain a voicebank.json.");
        return std::nullopt;
    }
    std::string bank_json;
    std::vector<ArchiveEntry> contents;
    for (auto &entry : *entries)
    {
        std::string relative = entry.path;
        if (!bank_prefix.empty())
        {
            if (relative.rfind(bank_prefix + "/", 0) != 0)
            {
                continue;
            }
            relative = relative.substr(bank_prefix.size() + 1);
        }
        if (relative == BANK_FILE)
        {
            bank_json.assign(entry.data.begin(), entry.data.end());
        }
        contents.push_back({relative, std::move(entry.data)});
    }
    auto bank = VoicebankFromJson(bank_json, error);
    if (!bank)
    {
        return std::nullopt;
    }
    const std::string target = UniqueDirectory(bank->name);
    if (!ExtractArchive(contents, target, error))
    {
        std::error_code ec;
        fs::remove_all(target, ec);
        return std::nullopt;
    }
    return target;
}

std::string AbsolutePath(const Voicebank &bank, const std::string &relative)
{
    return JoinPath(bank.directory, relative);
}

PreparedTake PrepareTake(const AudioBuffer &raw, const PhonemeEntry &entry, const PhonemeSet &set, const ProcessingSettings &settings, int target_rate)
{
    PreparedTake prepared;
    prepared.raw = raw;
    prepared.phonemeId = entry.id;
    AnalysisOptions options;
    options.entry = &entry;
    options.phonemeSet = &set;
    prepared.processing = ProcessRecording(raw, settings, options, target_rate);
    prepared.pitch = TrackPitch(prepared.processing.audio);
    return prepared;
}

std::optional<PreparedTake> PrepareReprocess(const Voicebank &bank, const std::string &phoneme_id, const std::string &take_id, const ProcessingSettings &settings, std::string *error)
{
    const PhonemeEntry *entry = FindEntry(bank.phonemeSet, phoneme_id);
    const auto it = bank.phonemes.find(phoneme_id);
    if (!entry || it == bank.phonemes.end())
    {
        SetError(error, "Unknown phoneme " + phoneme_id);
        return std::nullopt;
    }
    const SampleTake *take = nullptr;
    for (const auto &t : it->second.takes)
    {
        if (t.id == take_id)
        {
            take = &t;
        }
    }
    if (!take)
    {
        SetError(error, "Unknown take " + take_id);
        return std::nullopt;
    }
    auto raw = ReadWavFile(AbsolutePath(bank, take->rawFile), error);
    if (!raw)
    {
        return std::nullopt;
    }
    PreparedTake prepared = PrepareTake(*raw, *entry, bank.phonemeSet, settings, bank.sampleRate);
    prepared.takeId = take_id;
    return prepared;
}

namespace
{
void ApplyPrepared(Voicebank &bank, PhonemeRecord &record, SampleTake &take, const PreparedTake &prepared)
{
    const auto &result = prepared.processing;
    take.sampleRate = result.audio.sampleRate;
    take.durationSeconds = static_cast<float>(DurationSeconds(result.audio));
    take.peakDb = result.after.peakDb;
    take.rmsDb = result.after.rmsDb;
    take.loudnessLufs = result.after.loudnessLufs;
    take.noiseFloorDb = result.after.noiseFloorDb;
    take.snrDb = result.before.snrDb;
    take.qualityScore = result.after.score;
    take.verdict = result.after.verdict;
    take.pronunciationConfidence = result.after.pronunciation.confidence;
    take.meanPitchHz = result.after.meanPitchHz;
    take.processedAt = CurrentIsoTimestamp();
    take.processing = result.applied;
    if (!take.timing.manual)
    {
        take.timing = result.timing;
    }
    take.issues.clear();
    for (const auto &issue : result.after.issues)
    {
        take.issues.push_back(issue.message);
    }
    WriteFileAtomic(AbsolutePath(bank, take.metadataFile), TakeMetadataJson(bank, record, take, result.before, result.after, result.steps, prepared.pitch));
}
} // namespace

CommitResult CommitTake(Voicebank &bank, const PreparedTake &prepared, const std::string &input_device)
{
    CommitResult commit;
    const PhonemeEntry *entry = FindEntry(bank.phonemeSet, prepared.phonemeId);
    if (!entry)
    {
        commit.error = "Unknown phoneme " + prepared.phonemeId;
        return commit;
    }
    PhonemeRecord &record = EnsureRecord(bank, *entry);
    SampleTake take;
    take.id = MakeUniqueId("t");
    int variation = 1;
    for (const auto &t : record.takes)
    {
        variation = std::max(variation, t.variation + 1);
    }
    take.variation = variation;
    const std::string base = SanitizeFileName(entry->id) + "__" + take.id;
    take.rawFile = "recordings/raw/" + base + ".wav";
    take.processedFile = "recordings/processed/" + base + ".wav";
    take.metadataFile = "metadata/" + base + ".json";
    take.rawSampleRate = prepared.raw.sampleRate;
    take.recordedAt = CurrentIsoTimestamp();
    (void)input_device;
    // Raw recordings are stored as 32-bit float at the device rate so nothing is lost.
    if (!WriteWavFile(AbsolutePath(bank, take.rawFile), prepared.raw, WavSampleFormat::Float32))
    {
        commit.error = "Cannot write " + take.rawFile;
        return commit;
    }
    if (!WriteWavFile(AbsolutePath(bank, take.processedFile), prepared.processing.audio, WavFormatFromBits(bank.bitDepth)))
    {
        commit.error = "Cannot write " + take.processedFile;
        return commit;
    }
    ApplyPrepared(bank, record, take, prepared);
    take.approval = take.verdict == Verdict::Accepted ? TakeApproval::AutoApproved : TakeApproval::Pending;
    const SampleTake *current = SelectedTake(record);
    const bool current_approved = current && (current->approval == TakeApproval::AutoApproved || current->approval == TakeApproval::ManuallyApproved);
    record.takes.push_back(take);
    if (!current_approved || take.approval == TakeApproval::AutoApproved)
    {
        record.selectedTake = take.id;
    }
    commit.ok = true;
    commit.takeId = take.id;
    return commit;
}

CommitResult CommitReprocess(Voicebank &bank, const PreparedTake &prepared)
{
    CommitResult commit;
    auto it = bank.phonemes.find(prepared.phonemeId);
    if (it == bank.phonemes.end())
    {
        commit.error = "Unknown phoneme";
        return commit;
    }
    SampleTake *take = FindTake(it->second, prepared.takeId);
    if (!take)
    {
        commit.error = "Unknown take";
        return commit;
    }
    if (take->processedFile.empty())
    {
        const std::string base = SanitizeFileName(prepared.phonemeId) + "__" + take->id;
        take->processedFile = "recordings/processed/" + base + ".wav";
        take->metadataFile = "metadata/" + base + ".json";
    }
    if (!WriteWavFile(AbsolutePath(bank, take->processedFile), prepared.processing.audio, WavFormatFromBits(bank.bitDepth)))
    {
        commit.error = "Cannot write " + take->processedFile;
        return commit;
    }
    ApplyPrepared(bank, it->second, *take, prepared);
    if (take->approval == TakeApproval::Pending && take->verdict == Verdict::Accepted)
    {
        take->approval = TakeApproval::AutoApproved;
    }
    commit.ok = true;
    commit.takeId = take->id;
    return commit;
}

bool DeleteTake(Voicebank &bank, const std::string &phoneme_id, const std::string &take_id)
{
    auto it = bank.phonemes.find(phoneme_id);
    if (it == bank.phonemes.end())
    {
        return false;
    }
    auto &takes = it->second.takes;
    const auto found = std::find_if(takes.begin(), takes.end(), [&](const SampleTake &t) { return t.id == take_id; });
    if (found == takes.end())
    {
        return false;
    }
    std::error_code ec;
    for (const auto &file : {found->rawFile, found->processedFile, found->metadataFile})
    {
        if (!file.empty())
        {
            fs::remove(AbsolutePath(bank, file), ec);
        }
    }
    takes.erase(found);
    if (it->second.selectedTake == take_id)
    {
        it->second.selectedTake.clear();
        for (const auto &t : takes)
        {
            if (t.approval == TakeApproval::AutoApproved || t.approval == TakeApproval::ManuallyApproved)
            {
                it->second.selectedTake = t.id;
            }
        }
        if (it->second.selectedTake.empty() && !takes.empty())
        {
            it->second.selectedTake = takes.back().id;
        }
    }
    return true;
}

void ApproveTake(Voicebank &bank, const std::string &phoneme_id, const std::string &take_id, bool approved)
{
    auto it = bank.phonemes.find(phoneme_id);
    if (it == bank.phonemes.end())
    {
        return;
    }
    SampleTake *take = FindTake(it->second, take_id);
    if (!take)
    {
        return;
    }
    take->approval = approved ? TakeApproval::ManuallyApproved : TakeApproval::Rejected;
    if (approved)
    {
        it->second.selectedTake = take_id;
    }
}
} // namespace myvoice
