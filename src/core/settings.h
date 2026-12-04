#pragma once
#include "core/processing.h"

#include <string>
#include <vector>

namespace myvoice
{
struct AppSettings
{
    int formatVersion = 1;
    std::string inputDevice;      // empty = system default
    std::string outputDevice;
    std::string defaultQuality = "high";
    std::string defaultPhonemeSet = "ja-cv-basic";
    std::string processingPreset = "automatic";
    bool autoRecordMode = false;  // voice-activated start/stop
    bool autoAdvance = true;      // jump to the next sound after an accepted take
    bool autoSaveTakes = true;    // save takes that pass the thresholds without pressing Accept
    int autoSaveMinQuality = 80;  // percent (quality score) a take needs to be saved automatically
    int autoSaveMinPronunciation = 60; // percent (pronunciation confidence)
    bool monitorInput = false;    // hear the microphone through the speakers
    bool showPronunciationTips = true;
    float uiScale = 1.0f;
    float accentHue = 0.78f;      // 0..1 hue of the accent color
    float maxRecordSeconds = 6.0f;
    float countdownSeconds = 0.0f;
    std::vector<std::string> recentVoicebanks; // directories, most recent first
    std::string lastVoicebank;
    std::string lastDialogueProfile;
    bool firstRun = true;
};

std::string SettingsToJson(const AppSettings &settings);
AppSettings SettingsFromJson(const std::string &text);
void PushRecent(AppSettings &settings, const std::string &directory);
} // namespace myvoice
