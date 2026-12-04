#include "core/analysis.h"
#include "core/dsp.h"
#include "core/fft.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numeric>

namespace myvoice
{
namespace
{
constexpr int PITCH_RATE = 16000;

float Median(std::vector<float> values)
{
    if (values.empty())
    {
        return 0.0f;
    }
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values[values.size() / 2];
}

AudioBuffer Slice(const AudioBuffer &buffer, size_t begin, size_t end)
{
    AudioBuffer out;
    out.sampleRate = buffer.sampleRate;
    end = std::min(end, buffer.samples.size());
    if (begin < end)
    {
        out.samples.assign(buffer.samples.begin() + begin, buffer.samples.begin() + end);
    }
    return out;
}

// Ratio (dB) of energy above split_hz versus total energy in a segment.
float HighBandRatioDb(const AudioBuffer &segment, float split_hz)
{
    if (segment.samples.size() < 32)
    {
        return -60.0f;
    }
    std::vector<float> high = segment.samples;
    dsp::ProcessBuffer(dsp::MakeHighPass(static_cast<float>(segment.sampleRate), split_hz, 0.5412f), high);
    dsp::ProcessBuffer(dsp::MakeHighPass(static_cast<float>(segment.sampleRate), split_hz, 1.3066f), high);
    return dsp::RmsDb(high) - dsp::RmsDb(segment.samples);
}

float SpectralCentroid(const AudioBuffer &segment)
{
    if (segment.samples.size() < 64)
    {
        return 0.0f;
    }
    const size_t n = std::min<size_t>(4096, NextPowerOfTwo(segment.samples.size()));
    std::vector<std::complex<float>> data(n);
    const auto window = HannWindow(std::min(n, segment.samples.size()));
    for (size_t i = 0; i < window.size(); ++i)
    {
        data[i] = segment.samples[i] * window[i];
    }
    Fft(data, false);
    double weighted = 0.0;
    double total = 0.0;
    for (size_t b = 1; b < n / 2; ++b)
    {
        const double magnitude = std::abs(data[b]);
        const double frequency = static_cast<double>(b) * segment.sampleRate / n;
        weighted += magnitude * frequency;
        total += magnitude;
    }
    return total > 0 ? static_cast<float>(weighted / total) : 0.0f;
}

struct VoicedSpan
{
    bool found = false;
    float start = 0.0f;
    float end = 0.0f;
};

VoicedSpan FindVoicedSpan(const std::vector<PitchFrame> &frames)
{
    VoicedSpan span;
    if (frames.empty())
    {
        return span;
    }
    float max_level = -120.0f;
    for (const auto &f : frames)
    {
        max_level = std::max(max_level, f.levelDb);
    }
    auto voiced = [&](const PitchFrame &f) { return f.frequencyHz > 0.0f && f.confidence > 0.55f && f.levelDb > max_level - 30.0f; };
    for (size_t i = 0; i + 2 < frames.size(); ++i)
    {
        if (voiced(frames[i]) && voiced(frames[i + 1]) && voiced(frames[i + 2]))
        {
            span.found = true;
            span.start = frames[i].timeSeconds;
            break;
        }
    }
    if (!span.found)
    {
        return span;
    }
    for (size_t i = frames.size(); i-- > 2;)
    {
        if (voiced(frames[i]) && voiced(frames[i - 1]) && voiced(frames[i - 2]))
        {
            span.end = frames[i].timeSeconds;
            break;
        }
    }
    if (span.end <= span.start)
    {
        span.end = span.start + 0.03f;
    }
    return span;
}
} // namespace

std::vector<PitchFrame> TrackPitch(const AudioBuffer &buffer, float hop_seconds)
{
    std::vector<PitchFrame> frames;
    if (buffer.samples.empty())
    {
        return frames;
    }
    const AudioBuffer low = dsp::Resample(buffer, PITCH_RATE);
    const auto &x = low.samples;
    const int window = 512;
    const int tau_min = PITCH_RATE / 1100;
    const int tau_max = PITCH_RATE / 60;
    const size_t hop = std::max<size_t>(1, static_cast<size_t>(hop_seconds * PITCH_RATE));
    std::vector<float> diff(tau_max + 1);
    std::vector<float> cmnd(tau_max + 1);
    for (size_t start = 0; start + window + tau_max < x.size() + 1; start += hop)
    {
        PitchFrame frame;
        frame.timeSeconds = static_cast<float>(start + window / 2) / PITCH_RATE;
        frame.levelDb = dsp::RmsDb(x, start, start + window);
        if (frame.levelDb < -75.0f)
        {
            frames.push_back(frame);
            continue;
        }
        for (int tau = 1; tau <= tau_max; ++tau)
        {
            float sum = 0.0f;
            const float *a = &x[start];
            const float *b = &x[start + tau];
            for (int j = 0; j < window; ++j)
            {
                const float d = a[j] - b[j];
                sum += d * d;
            }
            diff[tau] = sum;
        }
        cmnd[0] = 1.0f;
        float running = 0.0f;
        for (int tau = 1; tau <= tau_max; ++tau)
        {
            running += diff[tau];
            cmnd[tau] = running > 0 ? diff[tau] * tau / running : 1.0f;
        }
        int best = -1;
        for (int tau = tau_min; tau < tau_max; ++tau)
        {
            if (cmnd[tau] < 0.15f)
            {
                while (tau + 1 < tau_max && cmnd[tau + 1] < cmnd[tau])
                {
                    ++tau;
                }
                best = tau;
                break;
            }
        }
        if (best < 0)
        {
            best = static_cast<int>(std::min_element(cmnd.begin() + tau_min, cmnd.begin() + tau_max) - cmnd.begin());
        }
        const float aperiodicity = cmnd[best];
        if (aperiodicity < 0.4f)
        {
            float refined = static_cast<float>(best);
            if (best > 1 && best < tau_max)
            {
                const float s0 = cmnd[best - 1];
                const float s1 = cmnd[best];
                const float s2 = cmnd[best + 1];
                const float denom = s0 - 2.0f * s1 + s2;
                if (std::fabs(denom) > 1e-9f)
                {
                    refined += 0.5f * (s0 - s2) / denom;
                }
            }
            frame.frequencyHz = PITCH_RATE / refined;
            frame.confidence = std::clamp(1.0f - aperiodicity, 0.0f, 1.0f);
        }
        frames.push_back(frame);
    }
    return frames;
}

float MedianPitch(const std::vector<PitchFrame> &frames, float min_confidence)
{
    std::vector<float> values;
    for (const auto &f : frames)
    {
        if (f.frequencyHz > 0.0f && f.confidence >= min_confidence)
        {
            values.push_back(f.frequencyHz);
        }
    }
    return Median(values);
}

void VoiceActivityDetector::Reset()
{
    noiseFloorDb = -70.0f;
    levelDb = -120.0f;
    active = false;
    initialized = false;
    hangoverSeconds = 0.0f;
}

bool VoiceActivityDetector::Process(const float *samples, size_t count, int sample_rate)
{
    if (count == 0 || sample_rate <= 0)
    {
        return active;
    }
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        sum += static_cast<double>(samples[i]) * samples[i];
    }
    const float block_db = sum > 0 ? static_cast<float>(10.0 * std::log10(sum / count + 1e-20)) : -120.0f;
    const float dt = static_cast<float>(count) / sample_rate;
    if (!initialized)
    {
        noiseFloorDb = std::max(block_db, -90.0f);
        levelDb = block_db;
        initialized = true;
    }
    const float attack = std::min(1.0f, dt / 0.01f);
    const float release = std::min(1.0f, dt / 0.08f);
    levelDb += (block_db - levelDb) * (block_db > levelDb ? attack : release);
    if (levelDb < noiseFloorDb)
    {
        noiseFloorDb += (levelDb - noiseFloorDb) * std::min(1.0f, dt / 0.05f);
    }
    else if (!active)
    {
        noiseFloorDb += std::min(levelDb - noiseFloorDb, 3.0f * dt);
    }
    noiseFloorDb = std::clamp(noiseFloorDb, -100.0f, -10.0f);
    const float on_threshold = std::max(noiseFloorDb + onsetMarginDb, minimumSpeechDb);
    const float off_threshold = std::max(noiseFloorDb + releaseMarginDb, minimumSpeechDb - 4.0f);
    if (!active)
    {
        if (levelDb > on_threshold)
        {
            active = true;
            hangoverSeconds = 0.0f;
        }
    }
    else if (levelDb < off_threshold)
    {
        hangoverSeconds += dt;
        if (hangoverSeconds > 0.2f)
        {
            active = false;
        }
    }
    else
    {
        hangoverSeconds = 0.0f;
    }
    return active;
}

Formants EstimateFormants(const AudioBuffer &buffer, size_t begin, size_t end)
{
    Formants result;
    const AudioBuffer segment = dsp::Resample(Slice(buffer, begin, end), 11025);
    const auto &x = segment.samples;
    const size_t frame = 330; // 30 ms
    if (x.size() < frame)
    {
        return result;
    }
    const int order = 12;
    std::vector<float> f1s;
    std::vector<float> f2s;
    for (size_t start = 0; start + frame <= x.size(); start += frame / 2)
    {
        std::vector<double> w(frame);
        for (size_t i = 0; i < frame; ++i)
        {
            const double prev = (start + i > 0) ? x[start + i - 1] : 0.0;
            const double emphasized = x[start + i] - 0.97 * prev;
            w[i] = emphasized * (0.54 - 0.46 * std::cos(2.0 * M_PI * i / (frame - 1)));
        }
        std::vector<double> r(order + 1, 0.0);
        for (int k = 0; k <= order; ++k)
        {
            for (size_t i = k; i < frame; ++i)
            {
                r[k] += w[i] * w[i - k];
            }
        }
        if (r[0] <= 1e-10)
        {
            continue;
        }
        r[0] *= 1.0001;
        std::vector<double> a(order + 1, 0.0);
        std::vector<double> tmp(order + 1, 0.0);
        a[0] = 1.0;
        double error = r[0];
        bool stable = true;
        for (int i = 1; i <= order; ++i)
        {
            double acc = r[i];
            for (int j = 1; j < i; ++j)
            {
                acc += a[j] * r[i - j];
            }
            const double k = -acc / error;
            if (std::fabs(k) >= 1.0)
            {
                stable = false;
                break;
            }
            tmp = a;
            for (int j = 1; j < i; ++j)
            {
                a[j] = tmp[j] + k * tmp[i - j];
            }
            a[i] = k;
            error *= (1.0 - k * k);
        }
        if (!stable)
        {
            continue;
        }
        std::vector<double> envelope;
        const double step = 10.0;
        for (double f = 0.0; f <= 4000.0; f += step)
        {
            const double omega = 2.0 * M_PI * f / segment.sampleRate;
            std::complex<double> sum(1.0, 0.0);
            for (int k = 1; k <= order; ++k)
            {
                sum += a[k] * std::polar(1.0, -omega * k);
            }
            envelope.push_back(1.0 / std::max(1e-9, std::abs(sum)));
        }
        std::vector<float> peaks;
        for (size_t i = 1; i + 1 < envelope.size(); ++i)
        {
            if (envelope[i] > envelope[i - 1] && envelope[i] >= envelope[i + 1])
            {
                peaks.push_back(static_cast<float>(i * step));
            }
        }
        float f1 = 0.0f;
        float f2 = 0.0f;
        for (const float p : peaks)
        {
            if (f1 == 0.0f && p >= 200.0f && p <= 1100.0f)
            {
                f1 = p;
            }
            else if (f1 > 0.0f && f2 == 0.0f && p >= f1 + 150.0f && p >= 550.0f && p <= 3200.0f)
            {
                f2 = p;
            }
        }
        if (f1 > 0.0f && f2 > 0.0f)
        {
            f1s.push_back(f1);
            f2s.push_back(f2);
        }
    }
    if (f1s.size() >= 2)
    {
        result.f1 = Median(f1s);
        result.f2 = Median(f2s);
        result.valid = true;
    }
    return result;
}

PronunciationCheck CheckPronunciation(const AudioBuffer &buffer, const PhonemeEntry &entry, const PhonemeSet &set)
{
    PronunciationCheck check;
    const auto frames = TrackPitch(buffer);
    const VoicedSpan voiced = FindVoicedSpan(frames);
    const dsp::TrimRange sound = dsp::FindSoundRange(buffer, -40.0f);
    if (!voiced.found || sound.end <= sound.begin)
    {
        check.evaluated = true;
        check.explanation = "No clear voiced sound was found, so the pronunciation could not be checked.";
        return check;
    }
    check.evaluated = true;
    const float sr = static_cast<float>(buffer.sampleRate);
    const float sound_start = sound.begin / sr;
    const float voiced_length = voiced.end - voiced.start;
    std::string notes;

    // Vowel identity from formants in the middle of the voiced region.
    const VowelTarget *target = FindVowelTarget(set, entry.vowel);
    if (target && entry.kind != PhonemeKind::Consonant && set.vowels.size() >= 2)
    {
        const size_t begin = static_cast<size_t>((voiced.start + voiced_length * 0.3f) * sr);
        const size_t end = static_cast<size_t>((voiced.start + voiced_length * 0.8f) * sr);
        const Formants formants = EstimateFormants(buffer, begin, end);
        if (formants.valid)
        {
            check.measuredF1 = formants.f1;
            check.measuredF2 = formants.f2;
            auto distance = [&](const VowelTarget &t, float scale)
            {
                const float d1 = std::log(formants.f1 / (scale * t.f1)) / 0.25f;
                const float d2 = std::log(formants.f2 / (scale * t.f2)) / 0.2f;
                return d1 * d1 + d2 * d2;
            };
            float best_scale = 1.0f;
            float best_fit = 1e9f;
            for (float scale = 0.85f; scale <= 1.31f; scale += 0.05f)
            {
                for (const auto &t : set.vowels)
                {
                    const float d = distance(t, scale);
                    if (d < best_fit)
                    {
                        best_fit = d;
                        best_scale = scale;
                    }
                }
            }
            double total = 0.0;
            double target_weight = 0.0;
            float closest = 1e9f;
            for (const auto &t : set.vowels)
            {
                const float d = distance(t, best_scale);
                const double weight = std::exp(-0.5 * d);
                total += weight;
                if (t.vowel == target->vowel)
                {
                    target_weight += weight;
                }
                if (d < closest)
                {
                    closest = d;
                    check.closestVowel = t.vowel;
                }
            }
            const float posterior = total > 0 ? static_cast<float>(target_weight / total) : 0.0f;
            const float fit = std::exp(-distance(*target, best_scale) / 4.0f);
            check.vowelConfidence = std::clamp(0.7f * posterior + 0.3f * fit, 0.0f, 1.0f);
            char text[160];
            std::snprintf(text, sizeof(text), "Vowel formants F1 %.0f Hz / F2 %.0f Hz sound closest to '%s'. ", formants.f1, formants.f2, check.closestVowel.c_str());
            notes += text;
        }
        else
        {
            check.vowelConfidence = 0.5f;
            notes += "Vowel formants could not be measured reliably. ";
        }
    }
    else
    {
        check.vowelConfidence = 0.6f;
    }

    // Consonant onset heuristics based on the region before voicing starts.
    const float pre = std::max(0.0f, voiced.start - sound_start);
    const AudioBuffer pre_segment = Slice(buffer, sound.begin, static_cast<size_t>(voiced.start * sr));
    const float hf = HighBandRatioDb(pre_segment, 3000.0f);
    const AudioBuffer onset = Slice(buffer, static_cast<size_t>(voiced.start * sr), static_cast<size_t>((voiced.start + 0.04f) * sr));
    const AudioBuffer middle = Slice(buffer, static_cast<size_t>((voiced.start + voiced_length * 0.4f) * sr), static_cast<size_t>((voiced.start + voiced_length * 0.4f + 0.04f) * sr));
    switch (entry.consonantClass)
    {
    case ConsonantClass::None:
        if (pre > 0.08f && hf > -8.0f)
        {
            check.consonantConfidence = 0.35f;
            notes += "There is a hissy sound before the vowel; a pure vowel should start cleanly. ";
        }
        else
        {
            check.consonantConfidence = 0.9f;
        }
        break;
    case ConsonantClass::Fricative:
        if (pre >= 0.035f && hf > -14.0f)
        {
            check.consonantConfidence = 0.85f;
            notes += "Clear frication before the vowel. ";
        }
        else if (pre >= 0.02f)
        {
            check.consonantConfidence = 0.6f;
            notes += "A short noisy onset was found (fricative is weak). ";
        }
        else
        {
            check.consonantConfidence = 0.3f;
            notes += "No hiss/breath heard before the vowel. ";
        }
        break;
    case ConsonantClass::Affricate:
        check.consonantConfidence = (pre >= 0.02f && hf > -16.0f) ? 0.8f : (pre >= 0.01f ? 0.55f : 0.3f);
        notes += check.consonantConfidence >= 0.8f ? "Burst + frication found before the vowel. " : "The 'ch/ts' onset is weak or missing. ";
        break;
    case ConsonantClass::Plosive:
        check.consonantConfidence = (pre >= 0.004f && pre <= 0.2f) ? 0.75f : 0.5f;
        notes += "Plosive onsets are hard to verify automatically; listen back to confirm. ";
        break;
    case ConsonantClass::Nasal:
    {
        const float onset_centroid = SpectralCentroid(onset);
        const float middle_centroid = SpectralCentroid(middle);
        if (entry.kind == PhonemeKind::Consonant)
        {
            check.consonantConfidence = (middle_centroid > 0 && middle_centroid < 1100.0f) ? 0.8f : 0.45f;
            notes += check.consonantConfidence > 0.6f ? "Hummed nasal sound detected. " : "The sound is brighter than a hummed 'n'. ";
        }
        else if (middle_centroid > 0 && onset_centroid < middle_centroid * 0.85f)
        {
            check.consonantConfidence = 0.8f;
            notes += "Nasal hum found before the vowel. ";
        }
        else
        {
            check.consonantConfidence = 0.5f;
            notes += "The nasal onset is not obvious. ";
        }
        break;
    }
    case ConsonantClass::Approximant:
        check.consonantConfidence = 0.65f;
        notes += "Glides (y/w/r/l) are only checked loosely. ";
        break;
    }

    if (entry.kind == PhonemeKind::Vowel)
    {
        check.confidence = 0.75f * check.vowelConfidence + 0.25f * check.consonantConfidence;
    }
    else if (entry.kind == PhonemeKind::Consonant)
    {
        check.confidence = check.consonantConfidence;
    }
    else
    {
        check.confidence = 0.6f * check.vowelConfidence + 0.4f * check.consonantConfidence;
    }
    check.explanation = notes + "(Automatic check: heuristic, not speech recognition.)";
    return check;
}

QualityReport AnalyzeRecording(const AudioBuffer &input, const AnalysisOptions &options)
{
    QualityReport report;
    // Measure on a DC-free copy: a constant offset is not noise and is removed by processing.
    AudioBuffer buffer = input;
    dsp::RemoveDcOffset(buffer);
    report.durationSeconds = static_cast<float>(DurationSeconds(buffer));
    if (buffer.samples.empty())
    {
        report.issues.push_back({IssueSeverity::Error, "empty", "The recording is empty."});
        return report;
    }
    const float sr = static_cast<float>(buffer.sampleRate);
    report.peakDb = dsp::PeakDb(buffer.samples);
    for (const float s : buffer.samples)
    {
        if (std::fabs(s) >= 0.999f)
        {
            ++report.clippedSamples;
        }
    }
    const size_t frame = std::max<size_t>(1, static_cast<size_t>(sr * 0.02f));
    const auto levels = dsp::FrameRmsDb(buffer.samples, frame, frame / 2);
    std::vector<float> sorted = levels;
    std::sort(sorted.begin(), sorted.end());
    report.noiseFloorDb = sorted.empty() ? -120.0f : sorted[sorted.size() / 10];
    const float loudest_frame = sorted.empty() ? -120.0f : sorted.back();
    const dsp::TrimRange range = dsp::FindSoundRange(buffer, -40.0f);
    if (range.end > range.begin)
    {
        report.rmsDb = dsp::RmsDb(buffer.samples, range.begin, range.end);
        report.voiceStartSeconds = range.begin / sr;
        report.voiceEndSeconds = range.end / sr;
    }
    report.snrDb = report.rmsDb - report.noiseFloorDb;
    report.loudnessLufs = dsp::MeasureLoudness(buffer);
    report.voiceDetected = range.end > range.begin && report.peakDb > -55.0f && report.snrDb > 8.0f;

    if (!report.voiceDetected)
    {
        report.issues.push_back({IssueSeverity::Error, "no_voice", "No voice detected. Check that the microphone is connected, unmuted and selected."});
        report.score = 0;
        report.verdict = Verdict::Rejected;
        return report;
    }

    if (!levels.empty())
    {
        const size_t edge_frames = std::max<size_t>(1, static_cast<size_t>(0.03f / 0.01f));
        float start_level = -120.0f;
        float end_level = -120.0f;
        for (size_t i = 0; i < std::min(edge_frames, levels.size()); ++i)
        {
            start_level = std::max(start_level, levels[i]);
            end_level = std::max(end_level, levels[levels.size() - 1 - i]);
        }
        report.cutOffStart = start_level > loudest_frame - 15.0f && start_level > report.noiseFloorDb + 20.0f;
        report.cutOffEnd = end_level > loudest_frame - 15.0f && end_level > report.noiseFloorDb + 20.0f;
    }

    const auto pitch = TrackPitch(buffer);
    report.meanPitchHz = MedianPitch(pitch);
    const VoicedSpan voiced = FindVoicedSpan(pitch);
    report.voicedSeconds = voiced.found ? voiced.end - voiced.start : 0.0f;
    if (report.meanPitchHz > 0.0f && voiced.found)
    {
        std::vector<float> cents;
        const float a = voiced.start + (voiced.end - voiced.start) * 0.2f;
        const float b = voiced.start + (voiced.end - voiced.start) * 0.8f;
        for (const auto &f : pitch)
        {
            if (f.timeSeconds >= a && f.timeSeconds <= b && f.frequencyHz > 0.0f && f.confidence > 0.6f)
            {
                cents.push_back(1200.0f * std::log2(f.frequencyHz / report.meanPitchHz));
            }
        }
        if (cents.size() > 2)
        {
            const float mean = std::accumulate(cents.begin(), cents.end(), 0.0f) / cents.size();
            float variance = 0.0f;
            for (const float c : cents)
            {
                variance += (c - mean) * (c - mean);
            }
            report.pitchStabilityCents = std::sqrt(variance / cents.size());
        }
    }

    int score = 100;
    const float clip_ratio = static_cast<float>(report.clippedSamples) / buffer.samples.size();
    if (report.clippedSamples > 20 || clip_ratio > 0.0005f)
    {
        report.issues.push_back({IssueSeverity::Error, "clipping", "Recording contains clipping (distortion). Move back from the microphone or lower the input gain."});
        score -= 40;
    }
    else if (report.clippedSamples > 0)
    {
        report.issues.push_back({IssueSeverity::Warning, "clipping_light", "A few samples touched 0 dBFS; consider recording slightly quieter."});
        score -= 8;
    }
    if (report.peakDb < -30.0f || report.rmsDb < -42.0f)
    {
        report.issues.push_back({IssueSeverity::Warning, "too_quiet", "Recording too quiet. Move closer to the microphone or raise the input gain."});
        score -= 15;
    }
    if (report.snrDb < 15.0f)
    {
        report.issues.push_back({IssueSeverity::Error, "noisy", "Strong background noise detected. Find a quieter spot or move closer to the microphone."});
        score -= 30;
    }
    else if (report.snrDb < 28.0f || report.noiseFloorDb > -45.0f)
    {
        report.issues.push_back({IssueSeverity::Warning, "noise", "Background noise detected; noise reduction will be applied."});
        score -= 10;
    }
    if (report.cutOffStart)
    {
        report.issues.push_back({IssueSeverity::Warning, "cut_start", "Sound was cut off at the start. Wait a moment after starting before you speak."});
        score -= 20;
    }
    if (report.cutOffEnd)
    {
        report.issues.push_back({IssueSeverity::Warning, "cut_end", "Sound was cut off at the end. Let the sound finish before stopping."});
        score -= 20;
    }
    if (report.voicedSeconds < options.minimumVoicedSeconds)
    {
        report.issues.push_back({IssueSeverity::Warning, "too_short", "The vowel is very short. Hold it for about one second so it can be sustained when singing."});
        score -= 15;
    }
    if (report.durationSeconds > options.maximumSeconds)
    {
        report.issues.push_back({IssueSeverity::Info, "long", "Long recording; the silence around the sound will be trimmed."});
    }
    if (report.pitchStabilityCents > 80.0f)
    {
        report.issues.push_back({IssueSeverity::Info, "unsteady_pitch", "The pitch wobbles noticeably. Try to hold one steady, comfortable note."});
        score -= 5;
    }
    bool pronunciation_doubt = false;
    if (options.checkPronunciation && options.entry && options.phonemeSet)
    {
        report.pronunciation = CheckPronunciation(buffer, *options.entry, *options.phonemeSet);
        const int percent = static_cast<int>(std::lround(report.pronunciation.confidence * 100.0f));
        if (report.pronunciation.confidence < 0.4f)
        {
            std::string message = "Pronunciation may be incorrect (confidence " + std::to_string(percent) + "%).";
            if (!report.pronunciation.closestVowel.empty() && report.pronunciation.closestVowel != options.entry->vowel)
            {
                message += " The vowel sounded closer to '" + report.pronunciation.closestVowel + "'.";
            }
            message += " Listen back and approve manually if it sounds right.";
            report.issues.push_back({IssueSeverity::Warning, "pronunciation", message});
            score -= 15;
            pronunciation_doubt = true;
        }
        else if (report.pronunciation.confidence < 0.6f)
        {
            report.issues.push_back({IssueSeverity::Info, "pronunciation_uncertain", "Pronunciation check is uncertain (confidence " + std::to_string(percent) + "%); give it a listen."});
            score -= 5;
        }
    }
    report.score = std::clamp(score, 0, 100);
    bool has_error = false;
    for (const auto &issue : report.issues)
    {
        has_error |= issue.severity == IssueSeverity::Error;
    }
    if (has_error || report.score < 40)
    {
        report.verdict = Verdict::Rejected;
    }
    else if (report.score < 70 || pronunciation_doubt)
    {
        report.verdict = Verdict::NeedsReview;
    }
    else
    {
        report.verdict = Verdict::Accepted;
    }
    return report;
}

const char *ToString(Verdict verdict)
{
    switch (verdict)
    {
    case Verdict::Accepted:
        return "accepted";
    case Verdict::NeedsReview:
        return "needs_review";
    case Verdict::Rejected:
        return "rejected";
    }
    return "rejected";
}

std::string SummarizeReport(const QualityReport &report)
{
    if (report.verdict == Verdict::Accepted && report.issues.empty())
    {
        return "Recording accepted.";
    }
    if (report.issues.empty())
    {
        return report.verdict == Verdict::Accepted ? "Recording accepted." : "Please review this recording.";
    }
    const QualityIssue *worst = &report.issues.front();
    for (const auto &issue : report.issues)
    {
        if (static_cast<int>(issue.severity) > static_cast<int>(worst->severity))
        {
            worst = &issue;
        }
    }
    if (report.verdict == Verdict::Accepted)
    {
        return "Recording accepted. " + worst->message;
    }
    return worst->message;
}

AutoSaveDecision DecideAutoSave(const QualityReport &report, const AutoSavePolicy &policy)
{
    AutoSaveDecision decision;
    const int quality = report.score;
    const int pronunciation = static_cast<int>(std::lround(report.pronunciation.confidence * 100.0f));
    const std::string scores = "quality " + std::to_string(quality) + "%" +
                               (report.pronunciation.evaluated ? ", pronunciation " + std::to_string(pronunciation) + "%" : std::string());
    if (!report.voiceDetected)
    {
        decision.reason = "No voice was detected, so the take was not saved.";
        return decision;
    }
    if (report.verdict == Verdict::Rejected)
    {
        decision.reason = "The quality check failed (" + scores + "), so the take was not saved.";
        return decision;
    }
    for (const auto &issue : report.issues)
    {
        if (issue.severity == IssueSeverity::Error)
        {
            decision.reason = "Not saved: " + issue.message;
            return decision;
        }
    }
    if (report.cutOffStart || report.cutOffEnd)
    {
        decision.reason = "Not saved automatically: the sound was cut off (" + scores + ").";
        return decision;
    }
    if (quality < policy.minQualityPercent)
    {
        decision.reason = "Not saved automatically: quality " + std::to_string(quality) + "% is below the " +
                          std::to_string(policy.minQualityPercent) + "% auto-save threshold.";
        return decision;
    }
    if (report.pronunciation.evaluated && pronunciation < policy.minPronunciationPercent)
    {
        decision.reason = "Not saved automatically: pronunciation " + std::to_string(pronunciation) + "% is below the " +
                          std::to_string(policy.minPronunciationPercent) + "% auto-save threshold.";
        return decision;
    }
    decision.save = true;
    decision.reason = "Saved automatically (" + scores + ").";
    return decision;
}

SampleTiming EstimateTiming(const AudioBuffer &buffer, const PhonemeEntry *entry)
{
    SampleTiming timing;
    const float sr = static_cast<float>(buffer.sampleRate);
    const float total_ms = static_cast<float>(DurationSeconds(buffer) * 1000.0);
    const dsp::TrimRange sound = dsp::FindSoundRange(buffer, -40.0f);
    timing.offsetMs = sound.end > sound.begin ? sound.begin / sr * 1000.0f : 0.0f;
    timing.endMs = sound.end > sound.begin ? sound.end / sr * 1000.0f : total_ms;
    const auto pitch = TrackPitch(buffer);
    const VoicedSpan voiced = FindVoicedSpan(pitch);
    float voiced_start = timing.offsetMs;
    float voiced_end = timing.endMs;
    if (voiced.found)
    {
        voiced_start = std::max(timing.offsetMs, voiced.start * 1000.0f - 10.0f);
        voiced_end = std::min(timing.endMs, voiced.end * 1000.0f + 10.0f);
    }
    const bool is_vowel = !entry || entry->kind == PhonemeKind::Vowel || entry->consonantClass == ConsonantClass::None;
    if (is_vowel)
    {
        voiced_start = timing.offsetMs;
    }
    timing.vowelStartMs = voiced_start;
    timing.consonantEndMs = std::min(voiced_end, voiced_start + (is_vowel ? 20.0f : 40.0f));
    const float voiced_length = std::max(1.0f, voiced_end - voiced_start);
    timing.sustainStartMs = std::min(voiced_end, voiced_start + std::max(60.0f, voiced_length * 0.2f));
    timing.sustainEndMs = std::max(timing.sustainStartMs, voiced_end - std::max(60.0f, voiced_length * 0.15f));
    if (timing.sustainEndMs - timing.sustainStartMs < 20.0f)
    {
        const float mid = voiced_start + voiced_length * 0.5f;
        timing.sustainStartMs = std::max(voiced_start, mid - 10.0f);
        timing.sustainEndMs = std::min(voiced_end, mid + 10.0f);
    }
    const float consonant_length = voiced_start - timing.offsetMs;
    timing.overlapMs = is_vowel ? 10.0f : std::clamp(consonant_length / 3.0f, 5.0f, 40.0f);
    return timing;
}
} // namespace myvoice
