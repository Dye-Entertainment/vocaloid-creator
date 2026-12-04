#include "core/processing.h"
#include "core/dsp.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace myvoice
{
namespace
{
std::string Format(const char *format, double value)
{
    char text[128];
    std::snprintf(text, sizeof(text), format, value);
    return text;
}

float SibilanceRatioDb(const AudioBuffer &buffer)
{
    if (buffer.sampleRate < 16000 || buffer.samples.size() < 256)
    {
        return -60.0f;
    }
    std::vector<float> high = buffer.samples;
    dsp::ProcessBuffer(dsp::MakeHighPass(static_cast<float>(buffer.sampleRate), 5000.0f, 0.7071f), high);
    dsp::ProcessBuffer(dsp::MakeHighPass(static_cast<float>(buffer.sampleRate), 5000.0f, 0.7071f), high);
    return dsp::PeakDb(high) - dsp::PeakDb(buffer.samples);
}
} // namespace

std::vector<ProcessingPreset> ProcessingPresets()
{
    std::vector<ProcessingPreset> presets;
    {
        ProcessingPreset p{"automatic", "Automatic (recommended)", "Analyses every take and only applies what it needs. Works well for most microphones.", {}};
        presets.push_back(p);
    }
    {
        ProcessingPreset p{"gentle", "Gentle", "Light cleanup for good microphones in quiet rooms. Keeps the most natural sound.", {}};
        p.settings.preset = p.id;
        p.settings.adaptive = false;
        p.settings.noiseReductionDb = 6.0f;
        p.settings.noiseSensitivity = 1.2f;
        p.settings.highPassHz = 50.0f;
        p.settings.declickSensitivity = 0.7f;
        presets.push_back(p);
    }
    {
        ProcessingPreset p{"noisy_room", "Noisy room / laptop mic", "Stronger noise reduction and a higher rumble filter for built-in or headset microphones.", {}};
        p.settings.preset = p.id;
        p.settings.adaptive = false;
        p.settings.noiseReductionDb = 20.0f;
        p.settings.noiseSensitivity = 2.0f;
        p.settings.highPassHz = 100.0f;
        p.settings.lowPass = true;
        p.settings.lowPassHz = 14000.0f;
        p.settings.deEss = true;
        presets.push_back(p);
    }
    {
        ProcessingPreset p{"studio", "Studio (minimal)", "For treated rooms and good interfaces: DC/rumble removal, trimming and level matching only.", {}};
        p.settings.preset = p.id;
        p.settings.adaptive = false;
        p.settings.noiseReduction = false;
        p.settings.declick = false;
        p.settings.highPassHz = 40.0f;
        presets.push_back(p);
    }
    {
        ProcessingPreset p{"broadcast", "Broadcast / even", "Adds gentle compression and de-essing for a consistent, forward sound.", {}};
        p.settings.preset = p.id;
        p.settings.adaptive = false;
        p.settings.compression = true;
        p.settings.deEss = true;
        p.settings.noiseReductionDb = 10.0f;
        presets.push_back(p);
    }
    return presets;
}

ProcessingSettings PresetSettings(const std::string &id)
{
    for (const auto &preset : ProcessingPresets())
    {
        if (preset.id == id)
        {
            return preset.settings;
        }
    }
    return ProcessingSettings{};
}

ProcessingResult ProcessRecording(const AudioBuffer &raw, const ProcessingSettings &settings, const AnalysisOptions &analysis, int target_rate)
{
    ProcessingResult result;
    result.before = AnalyzeRecording(raw, analysis);
    ProcessingSettings s = settings;
    AudioBuffer audio = raw;

    if (s.adaptive)
    {
        if (result.before.noiseFloorDb < -72.0f)
        {
            s.noiseReduction = false;
            result.steps.push_back("Noise reduction skipped: the background is already very quiet.");
        }
        else
        {
            const float t = std::clamp((result.before.noiseFloorDb + 72.0f) / 32.0f, 0.0f, 1.0f);
            s.noiseReductionDb = 6.0f + 12.0f * t;
            s.noiseSensitivity = 1.3f + 0.6f * t;
        }
        const float sibilance = SibilanceRatioDb(raw);
        s.deEss = sibilance > -9.0f;
        const float crest = result.before.peakDb - result.before.rmsDb;
        s.compression = crest > 22.0f;
    }

    if (s.removeDc)
    {
        const float offset = dsp::RemoveDcOffset(audio);
        if (std::fabs(offset) > 0.0005f)
        {
            result.steps.push_back(Format("Removed DC offset (%.4f).", offset));
        }
    }
    if (s.highPass)
    {
        dsp::HighPass(audio, s.highPassHz, 2);
        result.steps.push_back(Format("High-pass filter at %.0f Hz (rumble and handling noise).", s.highPassHz));
    }
    if (target_rate > 0 && target_rate != audio.sampleRate)
    {
        const int from = audio.sampleRate;
        audio = dsp::Resample(audio, target_rate);
        result.steps.push_back("Resampled " + std::to_string(from) + " Hz -> " + std::to_string(target_rate) + " Hz.");
    }
    if (s.declick)
    {
        const int clicks = dsp::ReduceClicks(audio, s.declickSensitivity);
        if (clicks > 0)
        {
            result.steps.push_back("Repaired " + std::to_string(clicks) + " click(s)/pop(s).");
        }
    }
    if (s.noiseReduction)
    {
        const auto nr = dsp::ReduceNoise(audio, s.noiseReductionDb, s.noiseSensitivity);
        if (nr.applied)
        {
            result.steps.push_back(Format("Noise reduction up to %.0f dB", s.noiseReductionDb) + Format(" (noise floor %.0f dBFS).", nr.estimatedNoiseDb));
        }
        else
        {
            result.steps.push_back("Noise reduction skipped: no reliable noise-only section was found.");
        }
    }
    if (s.lowPass && s.lowPassHz < audio.sampleRate * 0.45f)
    {
        dsp::LowPass(audio, s.lowPassHz, 2);
        result.steps.push_back(Format("Low-pass filter at %.0f Hz.", s.lowPassHz));
    }
    if (s.deEss)
    {
        const float reduction = dsp::DeEss(audio, s.deEssHz, s.deEssThresholdDb, s.deEssMaxReductionDb);
        result.steps.push_back(Format("De-esser (max %.1f dB reduction).", reduction));
    }
    if (s.compression)
    {
        dsp::CompressorSettings compressor;
        compressor.thresholdDb = s.compressorThresholdDb + (dsp::PeakDb(audio.samples) < -12.0f ? dsp::PeakDb(audio.samples) + 6.0f : 0.0f);
        compressor.ratio = s.compressorRatio;
        const float reduction = dsp::Compress(audio, compressor);
        result.steps.push_back(Format("Gentle compression (max %.1f dB gain reduction).", reduction));
    }
    if (s.trimSilence)
    {
        const size_t before = audio.samples.size();
        dsp::TrimSilence(audio, s.trimThresholdDb, s.trimPaddingMs);
        const double removed = static_cast<double>(before - audio.samples.size()) / audio.sampleRate;
        result.steps.push_back(Format("Trimmed %.2f s of silence.", removed));
    }
    if (s.loudnessNormalize)
    {
        const float gain = dsp::NormalizeLoudness(audio, s.targetLufs, s.peakLimit ? s.peakCeilingDb : 0.0f);
        result.steps.push_back(Format("Loudness normalised to %.0f LUFS", s.targetLufs) + Format(" (%+.1f dB).", gain));
    }
    if (s.peakLimit && dsp::PeakDb(audio.samples) > s.peakCeilingDb)
    {
        dsp::NormalizePeak(audio, s.peakCeilingDb);
        result.steps.push_back(Format("Peak limited to %.1f dBFS.", s.peakCeilingDb));
    }
    if (s.fades)
    {
        dsp::ApplyFades(audio, s.fadeInMs, s.fadeOutMs);
        result.steps.push_back("Applied short fade-in/out.");
    }

    AnalysisOptions after_options = analysis;
    result.after = AnalyzeRecording(audio, after_options);
    // Problems that processing cannot repair are carried over from the raw analysis.
    for (const auto &issue : result.before.issues)
    {
        if (issue.code == "clipping" || issue.code == "cut_start" || issue.code == "cut_end")
        {
            const bool present = std::any_of(result.after.issues.begin(), result.after.issues.end(), [&](const QualityIssue &i) { return i.code == issue.code; });
            if (!present)
            {
                result.after.issues.push_back(issue);
                result.after.score = std::max(0, result.after.score - 20);
                if (issue.severity == IssueSeverity::Error)
                {
                    result.after.verdict = Verdict::Rejected;
                }
                else if (result.after.verdict == Verdict::Accepted)
                {
                    result.after.verdict = Verdict::NeedsReview;
                }
            }
        }
    }
    result.timing = EstimateTiming(audio, analysis.entry);
    result.audio = std::move(audio);
    result.applied = s;
    return result;
}

void to_json(nlohmann::json &j, const ProcessingSettings &s)
{
    j = nlohmann::json{
        {"preset", s.preset},
        {"adaptive", s.adaptive},
        {"removeDc", s.removeDc},
        {"highPass", s.highPass},
        {"highPassHz", s.highPassHz},
        {"lowPass", s.lowPass},
        {"lowPassHz", s.lowPassHz},
        {"noiseReduction", s.noiseReduction},
        {"noiseReductionDb", s.noiseReductionDb},
        {"noiseSensitivity", s.noiseSensitivity},
        {"declick", s.declick},
        {"declickSensitivity", s.declickSensitivity},
        {"trimSilence", s.trimSilence},
        {"trimThresholdDb", s.trimThresholdDb},
        {"trimPaddingMs", s.trimPaddingMs},
        {"loudnessNormalize", s.loudnessNormalize},
        {"targetLufs", s.targetLufs},
        {"peakLimit", s.peakLimit},
        {"peakCeilingDb", s.peakCeilingDb},
        {"compression", s.compression},
        {"compressorThresholdDb", s.compressorThresholdDb},
        {"compressorRatio", s.compressorRatio},
        {"deEss", s.deEss},
        {"deEssHz", s.deEssHz},
        {"deEssThresholdDb", s.deEssThresholdDb},
        {"deEssMaxReductionDb", s.deEssMaxReductionDb},
        {"fades", s.fades},
        {"fadeInMs", s.fadeInMs},
        {"fadeOutMs", s.fadeOutMs},
    };
}

void from_json(const nlohmann::json &j, ProcessingSettings &s)
{
    const ProcessingSettings d;
    if (!j.is_object())
    {
        s = d;
        return;
    }
    s.preset = j.value("preset", d.preset);
    s.adaptive = j.value("adaptive", d.adaptive);
    s.removeDc = j.value("removeDc", d.removeDc);
    s.highPass = j.value("highPass", d.highPass);
    s.highPassHz = j.value("highPassHz", d.highPassHz);
    s.lowPass = j.value("lowPass", d.lowPass);
    s.lowPassHz = j.value("lowPassHz", d.lowPassHz);
    s.noiseReduction = j.value("noiseReduction", d.noiseReduction);
    s.noiseReductionDb = j.value("noiseReductionDb", d.noiseReductionDb);
    s.noiseSensitivity = j.value("noiseSensitivity", d.noiseSensitivity);
    s.declick = j.value("declick", d.declick);
    s.declickSensitivity = j.value("declickSensitivity", d.declickSensitivity);
    s.trimSilence = j.value("trimSilence", d.trimSilence);
    s.trimThresholdDb = j.value("trimThresholdDb", d.trimThresholdDb);
    s.trimPaddingMs = j.value("trimPaddingMs", d.trimPaddingMs);
    s.loudnessNormalize = j.value("loudnessNormalize", d.loudnessNormalize);
    s.targetLufs = j.value("targetLufs", d.targetLufs);
    s.peakLimit = j.value("peakLimit", d.peakLimit);
    s.peakCeilingDb = j.value("peakCeilingDb", d.peakCeilingDb);
    s.compression = j.value("compression", d.compression);
    s.compressorThresholdDb = j.value("compressorThresholdDb", d.compressorThresholdDb);
    s.compressorRatio = j.value("compressorRatio", d.compressorRatio);
    s.deEss = j.value("deEss", d.deEss);
    s.deEssHz = j.value("deEssHz", d.deEssHz);
    s.deEssThresholdDb = j.value("deEssThresholdDb", d.deEssThresholdDb);
    s.deEssMaxReductionDb = j.value("deEssMaxReductionDb", d.deEssMaxReductionDb);
    s.fades = j.value("fades", d.fades);
    s.fadeInMs = j.value("fadeInMs", d.fadeInMs);
    s.fadeOutMs = j.value("fadeOutMs", d.fadeOutMs);
}
} // namespace myvoice
