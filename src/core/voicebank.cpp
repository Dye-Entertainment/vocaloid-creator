#include "core/voicebank.h"
#include "core/file_utils.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

using nlohmann::json;

namespace myvoice
{
namespace
{
Verdict VerdictFromString(const std::string &text)
{
    if (text == "accepted")
    {
        return Verdict::Accepted;
    }
    if (text == "needs_review")
    {
        return Verdict::NeedsReview;
    }
    return Verdict::Rejected;
}

TakeApproval ApprovalFromString(const std::string &text)
{
    if (text == "auto")
    {
        return TakeApproval::AutoApproved;
    }
    if (text == "manual")
    {
        return TakeApproval::ManuallyApproved;
    }
    if (text == "rejected")
    {
        return TakeApproval::Rejected;
    }
    return TakeApproval::Pending;
}

json TimingToJson(const SampleTiming &t)
{
    return json{{"offsetMs", t.offsetMs}, {"consonantEndMs", t.consonantEndMs}, {"vowelStartMs", t.vowelStartMs}, {"sustainStartMs", t.sustainStartMs}, {"sustainEndMs", t.sustainEndMs}, {"endMs", t.endMs}, {"overlapMs", t.overlapMs}, {"manual", t.manual}};
}

SampleTiming TimingFromJson(const json &j)
{
    SampleTiming t;
    if (!j.is_object())
    {
        return t;
    }
    t.offsetMs = j.value("offsetMs", 0.0f);
    t.consonantEndMs = j.value("consonantEndMs", 0.0f);
    t.vowelStartMs = j.value("vowelStartMs", 0.0f);
    t.sustainStartMs = j.value("sustainStartMs", 0.0f);
    t.sustainEndMs = j.value("sustainEndMs", 0.0f);
    t.endMs = j.value("endMs", 0.0f);
    t.overlapMs = j.value("overlapMs", 0.0f);
    t.manual = j.value("manual", false);
    return t;
}

json ReportToJson(const QualityReport &r)
{
    json issues = json::array();
    for (const auto &i : r.issues)
    {
        issues.push_back({{"severity", i.severity == IssueSeverity::Error ? "error" : i.severity == IssueSeverity::Warning ? "warning" : "info"}, {"code", i.code}, {"message", i.message}});
    }
    return json{
        {"durationSeconds", r.durationSeconds},
        {"peakDb", r.peakDb},
        {"rmsDb", r.rmsDb},
        {"loudnessLufs", r.loudnessLufs},
        {"noiseFloorDb", r.noiseFloorDb},
        {"snrDb", r.snrDb},
        {"clippedSamples", r.clippedSamples},
        {"voiceDetected", r.voiceDetected},
        {"voiceStartSeconds", r.voiceStartSeconds},
        {"voiceEndSeconds", r.voiceEndSeconds},
        {"voicedSeconds", r.voicedSeconds},
        {"meanPitchHz", r.meanPitchHz},
        {"pitchStabilityCents", r.pitchStabilityCents},
        {"cutOffStart", r.cutOffStart},
        {"cutOffEnd", r.cutOffEnd},
        {"score", r.score},
        {"verdict", ToString(r.verdict)},
        {"pronunciation",
         {{"evaluated", r.pronunciation.evaluated},
          {"confidence", r.pronunciation.confidence},
          {"vowelConfidence", r.pronunciation.vowelConfidence},
          {"consonantConfidence", r.pronunciation.consonantConfidence},
          {"measuredF1", r.pronunciation.measuredF1},
          {"measuredF2", r.pronunciation.measuredF2},
          {"closestVowel", r.pronunciation.closestVowel},
          {"explanation", r.pronunciation.explanation}}},
        {"issues", issues},
    };
}
} // namespace

std::vector<QualityPreset> QualityPresets()
{
    return {
        {"standard", "Standard (44.1 kHz / 16-bit)", "CD quality, smallest files. Compatible with every tool.", 44100, 16},
        {"high", "High (48 kHz / 24-bit)", "Recommended. Extra headroom for processing and pitch shifting.", 48000, 24},
        {"studio", "Studio (48 kHz / 32-bit float)", "Maximum precision; larger files.", 48000, 32},
    };
}

const char *ToString(TakeApproval approval)
{
    switch (approval)
    {
    case TakeApproval::Pending:
        return "pending";
    case TakeApproval::AutoApproved:
        return "auto";
    case TakeApproval::ManuallyApproved:
        return "manual";
    case TakeApproval::Rejected:
        return "rejected";
    }
    return "pending";
}

const char *ToString(PhonemeStatus status)
{
    switch (status)
    {
    case PhonemeStatus::Missing:
        return "missing";
    case PhonemeStatus::NeedsReview:
        return "needs_review";
    case PhonemeStatus::Approved:
        return "approved";
    }
    return "missing";
}

const SampleTake *SelectedTake(const PhonemeRecord &record)
{
    for (const auto &take : record.takes)
    {
        if (take.id == record.selectedTake)
        {
            return &take;
        }
    }
    return record.takes.empty() ? nullptr : &record.takes.back();
}

SampleTake *SelectedTake(PhonemeRecord &record)
{
    return const_cast<SampleTake *>(SelectedTake(static_cast<const PhonemeRecord &>(record)));
}

const SampleTake *SelectedTake(const Voicebank &bank, const std::string &phoneme_id)
{
    const auto it = bank.phonemes.find(phoneme_id);
    return it == bank.phonemes.end() ? nullptr : SelectedTake(it->second);
}

SampleTake *FindTake(PhonemeRecord &record, const std::string &take_id)
{
    for (auto &take : record.takes)
    {
        if (take.id == take_id)
        {
            return &take;
        }
    }
    return nullptr;
}

PhonemeStatus StatusOf(const PhonemeRecord &record)
{
    const SampleTake *take = SelectedTake(record);
    if (!take)
    {
        return PhonemeStatus::Missing;
    }
    if (take->approval == TakeApproval::AutoApproved || take->approval == TakeApproval::ManuallyApproved)
    {
        return PhonemeStatus::Approved;
    }
    return take->approval == TakeApproval::Rejected ? PhonemeStatus::Missing : PhonemeStatus::NeedsReview;
}

PhonemeStatus StatusOf(const Voicebank &bank, const std::string &phoneme_id)
{
    const auto it = bank.phonemes.find(phoneme_id);
    return it == bank.phonemes.end() ? PhonemeStatus::Missing : StatusOf(it->second);
}

Completion ComputeCompletion(const Voicebank &bank)
{
    Completion completion;
    for (const auto &entry : bank.phonemeSet.entries)
    {
        ++completion.total;
        switch (StatusOf(bank, entry.id))
        {
        case PhonemeStatus::Approved:
            ++completion.approved;
            break;
        case PhonemeStatus::NeedsReview:
            ++completion.needsReview;
            break;
        case PhonemeStatus::Missing:
            ++completion.missing;
            break;
        }
    }
    return completion;
}

int NextIncompleteIndex(const Voicebank &bank, int start_index)
{
    const int count = static_cast<int>(bank.phonemeSet.entries.size());
    for (int step = 0; step < count; ++step)
    {
        const int index = (std::max(0, start_index) + step) % count;
        if (StatusOf(bank, bank.phonemeSet.entries[index].id) != PhonemeStatus::Approved)
        {
            return index;
        }
    }
    return -1;
}

PhonemeRecord &EnsureRecord(Voicebank &bank, const PhonemeEntry &entry)
{
    auto &record = bank.phonemes[entry.id];
    record.phonemeId = entry.id;
    record.display = entry.display;
    record.consonant = entry.consonant;
    record.vowel = entry.vowel;
    record.group = entry.group;
    record.kind = entry.kind;
    record.consonantClass = entry.consonantClass;
    return record;
}

void UpdateVoiceProfile(Voicebank &bank)
{
    std::vector<float> pitches;
    for (const auto &[id, record] : bank.phonemes)
    {
        const SampleTake *take = SelectedTake(record);
        if (take && take->meanPitchHz > 0.0f)
        {
            pitches.push_back(take->meanPitchHz);
        }
    }
    if (pitches.empty())
    {
        bank.voice = VoiceProfile{};
        return;
    }
    std::sort(pitches.begin(), pitches.end());
    bank.voice.medianPitchHz = pitches[pitches.size() / 2];
    bank.voice.minPitchHz = pitches.front();
    bank.voice.maxPitchHz = pitches.back();
}

std::string VoicebankToJson(const Voicebank &bank)
{
    json j;
    j["format"] = "myvoice-voicebank";
    j["formatVersion"] = bank.formatVersion;
    j["id"] = bank.id;
    j["name"] = bank.name;
    j["creator"] = bank.creator;
    j["description"] = bank.description;
    j["language"] = bank.language;
    j["createdAt"] = bank.createdAt;
    j["modifiedAt"] = bank.modifiedAt;
    j["recording"] = {{"inputDevice", bank.inputDevice}, {"qualityPreset", bank.qualityPreset}};
    j["audio"] = {{"sampleRate", bank.sampleRate}, {"bitDepth", bank.bitDepth}, {"channels", 1}};
    j["processing"] = bank.processing;
    j["voice"] = {{"medianPitchHz", bank.voice.medianPitchHz}, {"minPitchHz", bank.voice.minPitchHz}, {"maxPitchHz", bank.voice.maxPitchHz}};
    j["phonemeSet"] = json::parse(PhonemeSetToJson(bank.phonemeSet));
    json phonemes = json::object();
    for (const auto &[id, record] : bank.phonemes)
    {
        json takes = json::array();
        for (const auto &t : record.takes)
        {
            takes.push_back({
                {"id", t.id},
                {"variation", t.variation},
                {"expression", t.expression},
                {"rawFile", t.rawFile},
                {"processedFile", t.processedFile},
                {"metadataFile", t.metadataFile},
                {"rawSampleRate", t.rawSampleRate},
                {"sampleRate", t.sampleRate},
                {"durationSeconds", t.durationSeconds},
                {"peakDb", t.peakDb},
                {"rmsDb", t.rmsDb},
                {"loudnessLufs", t.loudnessLufs},
                {"noiseFloorDb", t.noiseFloorDb},
                {"snrDb", t.snrDb},
                {"qualityScore", t.qualityScore},
                {"verdict", ToString(t.verdict)},
                {"pronunciationConfidence", t.pronunciationConfidence},
                {"meanPitchHz", t.meanPitchHz},
                {"recordedAt", t.recordedAt},
                {"processedAt", t.processedAt},
                {"processing", t.processing},
                {"timing", TimingToJson(t.timing)},
                {"approval", ToString(t.approval)},
                {"issues", t.issues},
                {"notes", t.notes},
            });
        }
        phonemes[id] = {
            {"display", record.display},
            {"consonant", record.consonant},
            {"vowel", record.vowel},
            {"group", record.group},
            {"kind", ToString(record.kind)},
            {"consonantClass", ToString(record.consonantClass)},
            {"language", bank.language},
            {"status", ToString(StatusOf(record))},
            {"selectedTake", record.selectedTake},
            {"takes", takes},
        };
    }
    j["phonemes"] = phonemes;
    j["synthesis"] = {
        {"notes", "Timing follows UTAU oto.ini semantics (offset, consonant, preutterance, overlap, cutoff). Pitch contours live in metadata/<take>.json."},
        {"expressions", json::array({"normal"})},
    };
    return j.dump(2);
}

static std::optional<Voicebank> VoicebankFromJsonUnchecked(const std::string &text, std::string *error)
{
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object())
    {
        if (error)
        {
            *error = "voicebank.json is not valid JSON";
        }
        return std::nullopt;
    }
    if (j.value("format", "") != "myvoice-voicebank")
    {
        if (error)
        {
            *error = "not a MyVoice voicebank";
        }
        return std::nullopt;
    }
    Voicebank bank;
    bank.formatVersion = j.value("formatVersion", 1);
    if (bank.formatVersion > VOICEBANK_FORMAT_VERSION)
    {
        if (error)
        {
            *error = "voicebank was created by a newer MyVoice version (format " + std::to_string(bank.formatVersion) + ")";
        }
        return std::nullopt;
    }
    bank.id = j.value("id", "");
    bank.name = j.value("name", "Untitled");
    bank.creator = j.value("creator", "");
    bank.description = j.value("description", "");
    bank.language = j.value("language", "");
    bank.createdAt = j.value("createdAt", "");
    bank.modifiedAt = j.value("modifiedAt", "");
    if (j.contains("recording") && j["recording"].is_object())
    {
        bank.inputDevice = j["recording"].value("inputDevice", "");
        bank.qualityPreset = j["recording"].value("qualityPreset", "high");
    }
    if (j.contains("audio") && j["audio"].is_object())
    {
        bank.sampleRate = j["audio"].value("sampleRate", 48000);
        bank.bitDepth = j["audio"].value("bitDepth", 24);
    }
    if (j.contains("processing"))
    {
        bank.processing = j["processing"].get<ProcessingSettings>();
    }
    if (j.contains("voice") && j["voice"].is_object())
    {
        bank.voice.medianPitchHz = j["voice"].value("medianPitchHz", 0.0f);
        bank.voice.minPitchHz = j["voice"].value("minPitchHz", 0.0f);
        bank.voice.maxPitchHz = j["voice"].value("maxPitchHz", 0.0f);
    }
    if (j.contains("phonemeSet"))
    {
        auto set = ParsePhonemeSetJson(j["phonemeSet"].dump(), error);
        if (!set)
        {
            return std::nullopt;
        }
        bank.phonemeSet = *set;
    }
    if (j.contains("phonemes") && j["phonemes"].is_object())
    {
        for (const auto &[id, p] : j["phonemes"].items())
        {
            if (!p.is_object())
            {
                continue;
            }
            PhonemeRecord record;
            record.phonemeId = id;
            record.display = p.value("display", id);
            record.consonant = p.value("consonant", "");
            record.vowel = p.value("vowel", "");
            record.group = p.value("group", "");
            record.kind = PhonemeKindFromString(p.value("kind", "cv"));
            record.consonantClass = ConsonantClassFromString(p.value("consonantClass", "none"));
            record.selectedTake = p.value("selectedTake", "");
            if (p.contains("takes") && p["takes"].is_array())
            {
                for (const auto &t : p["takes"])
                {
                    SampleTake take;
                    take.id = t.value("id", "");
                    take.variation = t.value("variation", 1);
                    take.expression = t.value("expression", "normal");
                    take.rawFile = t.value("rawFile", "");
                    take.processedFile = t.value("processedFile", "");
                    take.metadataFile = t.value("metadataFile", "");
                    take.rawSampleRate = t.value("rawSampleRate", 0);
                    take.sampleRate = t.value("sampleRate", 0);
                    take.durationSeconds = t.value("durationSeconds", 0.0f);
                    take.peakDb = t.value("peakDb", -120.0f);
                    take.rmsDb = t.value("rmsDb", -120.0f);
                    take.loudnessLufs = t.value("loudnessLufs", -120.0f);
                    take.noiseFloorDb = t.value("noiseFloorDb", -120.0f);
                    take.snrDb = t.value("snrDb", 0.0f);
                    take.qualityScore = t.value("qualityScore", 0);
                    take.verdict = VerdictFromString(t.value("verdict", "rejected"));
                    take.pronunciationConfidence = t.value("pronunciationConfidence", 0.0f);
                    take.meanPitchHz = t.value("meanPitchHz", 0.0f);
                    take.recordedAt = t.value("recordedAt", "");
                    take.processedAt = t.value("processedAt", "");
                    if (t.contains("processing"))
                    {
                        take.processing = t["processing"].get<ProcessingSettings>();
                    }
                    if (t.contains("timing"))
                    {
                        take.timing = TimingFromJson(t["timing"]);
                    }
                    take.approval = ApprovalFromString(t.value("approval", "pending"));
                    if (t.contains("issues") && t["issues"].is_array())
                    {
                        for (const auto &issue : t["issues"])
                        {
                            if (issue.is_string())
                            {
                                take.issues.push_back(issue.get<std::string>());
                            }
                        }
                    }
                    take.notes = t.value("notes", "");
                    if (!take.id.empty() && !take.rawFile.empty())
                    {
                        record.takes.push_back(take);
                    }
                }
            }
            bank.phonemes[id] = record;
        }
    }
    return bank;
}

std::optional<Voicebank> VoicebankFromJson(const std::string &text, std::string *error)
{
    return GuardJsonRead(
        [&] { return VoicebankFromJsonUnchecked(text, error); },
        [&]
        {
            if (error)
            {
                *error = "voicebank.json contains a value of the wrong type";
            }
            return std::optional<Voicebank>{};
        });
}

std::string TakeMetadataJson(const Voicebank &bank, const PhonemeRecord &record, const SampleTake &take, const QualityReport &raw_report, const QualityReport &processed_report, const std::vector<std::string> &processing_steps, const std::vector<PitchFrame> &pitch)
{
    json contour = json::array();
    for (const auto &frame : pitch)
    {
        contour.push_back({std::round(frame.timeSeconds * 1000.0f) / 1000.0f, std::round(frame.frequencyHz * 10.0f) / 10.0f, std::round(frame.confidence * 100.0f) / 100.0f});
    }
    json j{
        {"voicebank", bank.id},
        {"phoneme", record.phonemeId},
        {"take", take.id},
        {"language", bank.language},
        {"rawFile", take.rawFile},
        {"processedFile", take.processedFile},
        {"recordedAt", take.recordedAt},
        {"processedAt", take.processedAt},
        {"rawAnalysis", ReportToJson(raw_report)},
        {"processedAnalysis", ReportToJson(processed_report)},
        {"processingSteps", processing_steps},
        {"processing", take.processing},
        {"timing", TimingToJson(take.timing)},
        {"pitchContour", {{"columns", json::array({"timeSeconds", "frequencyHz", "confidence"})}, {"frames", contour}}},
    };
    return j.dump(1);
}

std::string BuildOtoIni(const Voicebank &bank)
{
    std::string out;
    for (const auto &entry : bank.phonemeSet.entries)
    {
        const SampleTake *take = SelectedTake(bank, entry.id);
        if (!take || take->processedFile.empty())
        {
            continue;
        }
        const std::string file = std::filesystem::path(take->processedFile).filename().string();
        const SampleTiming &t = take->timing;
        char line[512];
        std::snprintf(line, sizeof(line), "%s=%s,%.1f,%.1f,%.1f,%.1f,%.1f\r\n", file.c_str(), entry.id.c_str(), t.offsetMs, std::max(0.0f, t.sustainStartMs - t.offsetMs), -std::max(1.0f, t.endMs - t.offsetMs), std::max(0.0f, t.vowelStartMs - t.offsetMs), std::max(0.0f, t.overlapMs));
        out += line;
    }
    return out;
}
} // namespace myvoice
