#include "core/settings.h"
#include "core/file_utils.h"

#include <nlohmann/json.hpp>

#include <algorithm>

using nlohmann::json;

namespace myvoice
{
std::string SettingsToJson(const AppSettings &s)
{
    json j{
        {"formatVersion", s.formatVersion},
        {"inputDevice", s.inputDevice},
        {"outputDevice", s.outputDevice},
        {"defaultQuality", s.defaultQuality},
        {"defaultPhonemeSet", s.defaultPhonemeSet},
        {"processingPreset", s.processingPreset},
        {"autoRecordMode", s.autoRecordMode},
        {"autoAdvance", s.autoAdvance},
        {"autoSaveTakes", s.autoSaveTakes},
        {"autoSaveMinQuality", s.autoSaveMinQuality},
        {"autoSaveMinPronunciation", s.autoSaveMinPronunciation},
        {"monitorInput", s.monitorInput},
        {"showPronunciationTips", s.showPronunciationTips},
        {"uiScale", s.uiScale},
        {"accentHue", s.accentHue},
        {"maxRecordSeconds", s.maxRecordSeconds},
        {"countdownSeconds", s.countdownSeconds},
        {"recentVoicebanks", s.recentVoicebanks},
        {"lastVoicebank", s.lastVoicebank},
        {"lastDialogueProfile", s.lastDialogueProfile},
        {"firstRun", s.firstRun},
    };
    return j.dump(2);
}

static AppSettings SettingsFromJsonUnchecked(const std::string &text)
{
    AppSettings s;
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object())
    {
        return s;
    }
    const AppSettings d;
    s.inputDevice = j.value("inputDevice", d.inputDevice);
    s.outputDevice = j.value("outputDevice", d.outputDevice);
    s.defaultQuality = j.value("defaultQuality", d.defaultQuality);
    s.defaultPhonemeSet = j.value("defaultPhonemeSet", d.defaultPhonemeSet);
    s.processingPreset = j.value("processingPreset", d.processingPreset);
    s.autoRecordMode = j.value("autoRecordMode", d.autoRecordMode);
    s.autoAdvance = j.value("autoAdvance", d.autoAdvance);
    s.autoSaveTakes = j.value("autoSaveTakes", d.autoSaveTakes);
    s.autoSaveMinQuality = std::clamp(j.value("autoSaveMinQuality", d.autoSaveMinQuality), 50, 100);
    s.autoSaveMinPronunciation = std::clamp(j.value("autoSaveMinPronunciation", d.autoSaveMinPronunciation), 0, 100);
    s.monitorInput = j.value("monitorInput", d.monitorInput);
    s.showPronunciationTips = j.value("showPronunciationTips", d.showPronunciationTips);
    s.uiScale = std::clamp(j.value("uiScale", d.uiScale), 0.75f, 2.0f);
    s.accentHue = std::clamp(j.value("accentHue", d.accentHue), 0.0f, 1.0f);
    s.maxRecordSeconds = std::clamp(j.value("maxRecordSeconds", d.maxRecordSeconds), 2.0f, 30.0f);
    s.countdownSeconds = std::clamp(j.value("countdownSeconds", d.countdownSeconds), 0.0f, 5.0f);
    if (j.contains("recentVoicebanks") && j["recentVoicebanks"].is_array())
    {
        for (const auto &item : j["recentVoicebanks"])
        {
            if (item.is_string())
            {
                s.recentVoicebanks.push_back(item.get<std::string>());
            }
        }
    }
    s.lastVoicebank = j.value("lastVoicebank", d.lastVoicebank);
    s.lastDialogueProfile = j.value("lastDialogueProfile", d.lastDialogueProfile);
    s.firstRun = j.value("firstRun", d.firstRun);
    return s;
}

AppSettings SettingsFromJson(const std::string &text)
{
    return GuardJsonRead(
        [&] { return SettingsFromJsonUnchecked(text); },
        [&]
        {
            return AppSettings{};
        });
}

void PushRecent(AppSettings &settings, const std::string &directory)
{
    auto &recent = settings.recentVoicebanks;
    recent.erase(std::remove(recent.begin(), recent.end(), directory), recent.end());
    recent.insert(recent.begin(), directory);
    if (recent.size() > 8)
    {
        recent.resize(8);
    }
    settings.lastVoicebank = directory;
}
} // namespace myvoice
