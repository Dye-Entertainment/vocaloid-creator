#pragma once
#include "core/analysis.h"
#include "core/audio_buffer.h"

#include <nlohmann/json_fwd.hpp>

#include <string>
#include <vector>

namespace myvoice
{
// Every processing step of the recording pipeline. The raw recording is always the input:
// processing is non-destructive and repeatable, so changing a setting re-runs the whole chain
// from the original instead of stacking effects on already processed audio.
struct ProcessingSettings
{
    std::string preset = "automatic";
    bool adaptive = true; // let analysis decide strengths (noise, de-click, de-ess, compression)

    bool removeDc = true;
    bool highPass = true;
    float highPassHz = 70.0f;
    bool lowPass = false;
    float lowPassHz = 16000.0f;
    bool noiseReduction = true;
    float noiseReductionDb = 12.0f;
    float noiseSensitivity = 1.5f;
    bool declick = true;
    float declickSensitivity = 1.0f;
    bool trimSilence = true;
    float trimThresholdDb = -42.0f;
    float trimPaddingMs = 120.0f;
    bool loudnessNormalize = true;
    float targetLufs = -18.0f;
    bool peakLimit = true;
    float peakCeilingDb = -1.0f;
    bool compression = false;
    float compressorThresholdDb = -24.0f;
    float compressorRatio = 2.0f;
    bool deEss = false;
    float deEssHz = 6500.0f;
    float deEssThresholdDb = -30.0f;
    float deEssMaxReductionDb = 6.0f;
    bool fades = true;
    float fadeInMs = 8.0f;
    float fadeOutMs = 25.0f;
};

struct ProcessingPreset
{
    std::string id;
    std::string name;
    std::string description;
    ProcessingSettings settings;
};

std::vector<ProcessingPreset> ProcessingPresets();
ProcessingSettings PresetSettings(const std::string &id);

struct ProcessingResult
{
    AudioBuffer audio;
    QualityReport before;
    QualityReport after;
    SampleTiming timing;
    std::vector<std::string> steps; // human readable log of what was applied
    ProcessingSettings applied;     // settings after adaptive decisions
};

// Analyse -> decide -> process -> re-analyse. target_rate resamples the result (0 = keep).
ProcessingResult ProcessRecording(
    const AudioBuffer &raw, const ProcessingSettings &settings, const AnalysisOptions &analysis,
    int target_rate
);

void to_json(nlohmann::json &json, const ProcessingSettings &settings);
void from_json(const nlohmann::json &json, ProcessingSettings &settings);
} // namespace myvoice
