#include "core/dsp.h"
#include "core/fft.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace myvoice::dsp
{
float LinearToDb(float linear)
{
    return linear > 1e-6f ? 20.0f * std::log10(linear) : SILENCE_DB;
}

float DbToLinear(float db)
{
    return std::pow(10.0f, db / 20.0f);
}

float PeakLinear(const std::vector<float> &samples)
{
    float peak = 0.0f;
    for (const float s : samples)
    {
        peak = std::max(peak, std::fabs(s));
    }
    return peak;
}

float PeakDb(const std::vector<float> &samples)
{
    return LinearToDb(PeakLinear(samples));
}

float RmsDb(const std::vector<float> &samples, size_t begin, size_t end)
{
    end = std::min(end, samples.size());
    if (begin >= end)
    {
        return SILENCE_DB;
    }
    double sum = 0.0;
    for (size_t i = begin; i < end; ++i)
    {
        sum += static_cast<double>(samples[i]) * samples[i];
    }
    const double mean = sum / static_cast<double>(end - begin);
    return mean > 1e-12 ? static_cast<float>(10.0 * std::log10(mean)) : SILENCE_DB;
}

namespace
{
Biquad Normalize(double b0, double b1, double b2, double a0, double a1, double a2)
{
    Biquad f;
    f.b0 = static_cast<float>(b0 / a0);
    f.b1 = static_cast<float>(b1 / a0);
    f.b2 = static_cast<float>(b2 / a0);
    f.a1 = static_cast<float>(a1 / a0);
    f.a2 = static_cast<float>(a2 / a0);
    return f;
}

double ClampFrequency(float sample_rate, float frequency)
{
    return std::clamp(static_cast<double>(frequency), 1.0, sample_rate * 0.49);
}
} // namespace

Biquad MakeHighPass(float sample_rate, float frequency, float q)
{
    const double w0 = 2.0 * M_PI * ClampFrequency(sample_rate, frequency) / sample_rate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return Normalize((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

Biquad MakeLowPass(float sample_rate, float frequency, float q)
{
    const double w0 = 2.0 * M_PI * ClampFrequency(sample_rate, frequency) / sample_rate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return Normalize((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

Biquad MakeBandPass(float sample_rate, float frequency, float q)
{
    const double w0 = 2.0 * M_PI * ClampFrequency(sample_rate, frequency) / sample_rate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return Normalize(alpha, 0, -alpha, 1 + alpha, -2 * c, 1 - alpha);
}

Biquad MakeHighShelf(float sample_rate, float frequency, float gain_db, float q)
{
    const double a = std::pow(10.0, gain_db / 40.0);
    const double w0 = 2.0 * M_PI * ClampFrequency(sample_rate, frequency) / sample_rate;
    const double c = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double s = 2.0 * std::sqrt(a) * alpha;
    return Normalize(
        a * ((a + 1) + (a - 1) * c + s), -2 * a * ((a - 1) + (a + 1) * c),
        a * ((a + 1) + (a - 1) * c - s), (a + 1) - (a - 1) * c + s, 2 * ((a - 1) - (a + 1) * c),
        (a + 1) - (a - 1) * c - s
    );
}

Biquad MakePeaking(float sample_rate, float frequency, float gain_db, float q)
{
    const double a = std::pow(10.0, gain_db / 40.0);
    const double w0 = 2.0 * M_PI * ClampFrequency(sample_rate, frequency) / sample_rate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return Normalize(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a);
}

float ProcessSample(Biquad &f, float x)
{
    const float y = f.b0 * x + f.z1;
    f.z1 = f.b1 * x - f.a1 * y + f.z2;
    f.z2 = f.b2 * x - f.a2 * y;
    if (!std::isfinite(f.z1) || !std::isfinite(f.z2))
    {
        f.z1 = 0.0f;
        f.z2 = 0.0f;
    }
    return y;
}

void ProcessBuffer(Biquad filter, std::vector<float> &samples)
{
    for (auto &s : samples)
    {
        s = ProcessSample(filter, s);
    }
}

float RemoveDcOffset(AudioBuffer &buffer)
{
    if (buffer.samples.empty())
    {
        return 0.0f;
    }
    const double mean = std::accumulate(buffer.samples.begin(), buffer.samples.end(), 0.0) /
                        static_cast<double>(buffer.samples.size());
    for (auto &s : buffer.samples)
    {
        s -= static_cast<float>(mean);
    }
    return static_cast<float>(mean);
}

void HighPass(AudioBuffer &buffer, float frequency, int stages)
{
    // Q values of a 4th order Butterworth split in two biquads.
    static const float q4[2] = {0.5412f, 1.3066f};
    for (int i = 0; i < stages; ++i)
    {
        const float q = stages == 2 ? q4[i] : 0.7071f;
        ProcessBuffer(MakeHighPass(static_cast<float>(buffer.sampleRate), frequency, q), buffer.samples);
    }
}

void LowPass(AudioBuffer &buffer, float frequency, int stages)
{
    static const float q4[2] = {0.5412f, 1.3066f};
    for (int i = 0; i < stages; ++i)
    {
        const float q = stages == 2 ? q4[i] : 0.7071f;
        ProcessBuffer(MakeLowPass(static_cast<float>(buffer.sampleRate), frequency, q), buffer.samples);
    }
}

NoiseReductionResult ReduceNoise(AudioBuffer &buffer, float reduction_db, float sensitivity)
{
    NoiseReductionResult result;
    const size_t n = NextPowerOfTwo(static_cast<size_t>(std::max(256.0, buffer.sampleRate * 0.032)));
    const size_t hop = n / 4;
    if (buffer.samples.size() < n * 2 || reduction_db <= 0.0f)
    {
        return result;
    }
    const size_t bins = n / 2 + 1;
    std::vector<float> padded(buffer.samples.size() + 2 * n, 0.0f);
    std::copy(buffer.samples.begin(), buffer.samples.end(), padded.begin() + n);
    const size_t frames = (padded.size() - n) / hop + 1;

    std::vector<float> window = HannWindow(n);
    for (auto &w : window)
    {
        w = std::sqrt(w);
    }

    std::vector<std::vector<std::complex<float>>> spectra(frames);
    std::vector<float> frame_energy(frames, 0.0f);
    std::vector<std::complex<float>> work(n);
    for (size_t f = 0; f < frames; ++f)
    {
        const size_t offset = f * hop;
        double energy = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            const float v = padded[offset + i];
            energy += static_cast<double>(v) * v;
            work[i] = std::complex<float>(v * window[i], 0.0f);
        }
        frame_energy[f] = static_cast<float>(energy / n);
        Fft(work, false);
        spectra[f].assign(work.begin(), work.begin() + bins);
    }

    // Noise profile: average magnitude of the quietest 15% of the frames that contain signal
    // (frames fully inside the zero padding are skipped).
    std::vector<size_t> order;
    for (size_t f = 0; f < frames; ++f)
    {
        const size_t offset = f * hop;
        if (offset + n > n && offset < buffer.samples.size())
        {
            order.push_back(f);
        }
    }
    if (order.size() < 4)
    {
        return result;
    }
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return frame_energy[a] < frame_energy[b]; });
    const size_t quiet_count = std::max<size_t>(3, order.size() * 15 / 100);
    std::vector<float> noise(bins, 0.0f);
    double noise_energy = 0.0;
    for (size_t i = 0; i < quiet_count; ++i)
    {
        const auto &spectrum = spectra[order[i]];
        for (size_t b = 0; b < bins; ++b)
        {
            noise[b] += std::abs(spectrum[b]);
        }
        noise_energy += frame_energy[order[i]];
    }
    for (auto &v : noise)
    {
        v /= static_cast<float>(quiet_count);
    }
    const float noise_db =
        noise_energy > 0 ? static_cast<float>(10.0 * std::log10(noise_energy / quiet_count + 1e-12)) : SILENCE_DB;
    const float loud_db = 10.0f * std::log10(frame_energy[order[order.size() * 95 / 100]] + 1e-12f);
    result.estimatedNoiseDb = noise_db;

    // When the quiet frames are hardly quieter than the voice, the "noise" profile is actually
    // voice; scale the reduction down instead of carving holes into the recording.
    const float snr = loud_db - noise_db;
    const float strength = std::clamp((snr - 10.0f) / 15.0f, 0.0f, 1.0f);
    if (strength <= 0.0f)
    {
        return result;
    }
    const float floor_gain = DbToLinear(-reduction_db * strength);

    std::vector<float> output(padded.size(), 0.0f);
    std::vector<float> norm(padded.size(), 0.0f);
    std::vector<float> previous_gain(bins, 1.0f);
    std::vector<float> gain(bins);
    for (size_t f = 0; f < frames; ++f)
    {
        auto &spectrum = spectra[f];
        for (size_t b = 0; b < bins; ++b)
        {
            const float magnitude = std::abs(spectrum[b]) + 1e-9f;
            float g = 1.0f - sensitivity * noise[b] / magnitude;
            g = std::clamp(g, floor_gain, 1.0f);
            const float prev = previous_gain[b];
            g = g > prev ? prev + 0.7f * (g - prev) : prev + 0.35f * (g - prev);
            gain[b] = g;
        }
        for (size_t b = 0; b < bins; ++b)
        {
            const float left = gain[b > 0 ? b - 1 : b];
            const float right = gain[b + 1 < bins ? b + 1 : b];
            const float smoothed = 0.25f * left + 0.5f * gain[b] + 0.25f * right;
            previous_gain[b] = gain[b];
            spectrum[b] *= smoothed;
        }
        for (size_t b = 0; b < bins; ++b)
        {
            work[b] = spectrum[b];
        }
        for (size_t b = bins; b < n; ++b)
        {
            work[b] = std::conj(spectrum[n - b]);
        }
        Fft(work, true);
        const size_t offset = f * hop;
        for (size_t i = 0; i < n; ++i)
        {
            output[offset + i] += work[i].real() * window[i];
            norm[offset + i] += window[i] * window[i];
        }
    }
    for (size_t i = 0; i < buffer.samples.size(); ++i)
    {
        const float w = norm[i + n];
        buffer.samples[i] = w > 1e-4f ? output[i + n] / w : buffer.samples[i];
    }
    result.applied = true;
    return result;
}

int ReduceClicks(AudioBuffer &buffer, float sensitivity)
{
    auto &x = buffer.samples;
    const size_t count = x.size();
    if (count < 64)
    {
        return 0;
    }
    std::vector<float> d2(count, 0.0f);
    for (size_t i = 1; i + 1 < count; ++i)
    {
        d2[i] = std::fabs(x[i + 1] - 2.0f * x[i] + x[i - 1]);
    }
    std::vector<double> prefix(count + 1, 0.0);
    for (size_t i = 0; i < count; ++i)
    {
        prefix[i + 1] = prefix[i] + d2[i];
    }
    const size_t context = std::max<size_t>(16, static_cast<size_t>(buffer.sampleRate * 0.005));
    const size_t max_span = std::max<size_t>(4, static_cast<size_t>(buffer.sampleRate * 0.0015));
    const float factor = 10.0f / std::max(0.1f, sensitivity);
    int repaired = 0;
    size_t i = 2;
    while (i + 2 < count)
    {
        const size_t lo = i > context ? i - context : 0;
        const size_t hi = std::min(count, i + context);
        const double local = (prefix[hi] - prefix[lo]) / static_cast<double>(hi - lo);
        if (d2[i] > factor * local && d2[i] > 0.05f)
        {
            size_t end = i;
            size_t look = i;
            while (look + 1 < count && look - i < max_span * 2)
            {
                ++look;
                if (d2[look] > factor * local * 0.5)
                {
                    end = look;
                }
                else if (look - end > 8)
                {
                    break;
                }
            }
            const size_t span = end - i + 1;
            if (span <= max_span && i >= 3 && end + 3 < count)
            {
                const size_t a = i - 2;
                const size_t b = end + 2;
                const float pa = x[a];
                const float pb = x[b];
                const float ma = x[a] - x[a - 1];
                const float mb = x[b + 1] - x[b];
                const float len = static_cast<float>(b - a);
                for (size_t k = a + 1; k < b; ++k)
                {
                    const float t = static_cast<float>(k - a) / len;
                    const float t2 = t * t;
                    const float t3 = t2 * t;
                    x[k] = (2 * t3 - 3 * t2 + 1) * pa + (t3 - 2 * t2 + t) * ma * len +
                           (-2 * t3 + 3 * t2) * pb + (t3 - t2) * mb * len;
                }
                ++repaired;
            }
            i = end + context / 2;
            continue;
        }
        ++i;
    }
    return repaired;
}

std::vector<float> FrameRmsDb(const std::vector<float> &samples, size_t frame_size, size_t hop)
{
    std::vector<float> result;
    if (frame_size == 0 || hop == 0)
    {
        return result;
    }
    for (size_t offset = 0; offset < samples.size(); offset += hop)
    {
        result.push_back(RmsDb(samples, offset, std::min(samples.size(), offset + frame_size)));
    }
    return result;
}

TrimRange FindSoundRange(const AudioBuffer &buffer, float threshold_db)
{
    TrimRange range{0, buffer.samples.size()};
    const size_t frame = std::max<size_t>(1, static_cast<size_t>(buffer.sampleRate * 0.02));
    const size_t hop = frame / 2 > 0 ? frame / 2 : 1;
    const auto levels = FrameRmsDb(buffer.samples, frame, hop);
    if (levels.empty())
    {
        return range;
    }
    const float loudest = *std::max_element(levels.begin(), levels.end());
    if (loudest <= SILENCE_DB + 1.0f)
    {
        return TrimRange{0, 0};
    }
    std::vector<float> sorted = levels;
    std::sort(sorted.begin(), sorted.end());
    const float floor_db = sorted[sorted.size() / 10];
    const float threshold = std::max(loudest + threshold_db, floor_db + 6.0f);
    size_t first = levels.size();
    size_t last = 0;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        if (levels[i] >= threshold)
        {
            first = std::min(first, i);
            last = i;
        }
    }
    if (first == levels.size())
    {
        return TrimRange{0, 0};
    }
    range.begin = first * hop;
    range.end = std::min(buffer.samples.size(), last * hop + frame);
    return range;
}

TrimRange TrimSilence(AudioBuffer &buffer, float threshold_db, float pad_ms)
{
    TrimRange range = FindSoundRange(buffer, threshold_db);
    if (range.end <= range.begin)
    {
        return TrimRange{0, buffer.samples.size()};
    }
    const size_t pad = static_cast<size_t>(buffer.sampleRate * pad_ms / 1000.0f);
    range.begin = range.begin > pad ? range.begin - pad : 0;
    range.end = std::min(buffer.samples.size(), range.end + pad);
    buffer.samples = std::vector<float>(buffer.samples.begin() + range.begin, buffer.samples.begin() + range.end);
    return range;
}

float MeasureLoudness(const AudioBuffer &buffer)
{
    if (buffer.samples.empty())
    {
        return SILENCE_DB;
    }
    const float fs = static_cast<float>(buffer.sampleRate);
    std::vector<float> weighted = buffer.samples;
    ProcessBuffer(MakeHighShelf(fs, 1681.97f, 3.99984f, 0.7071752f), weighted);
    ProcessBuffer(MakeHighPass(fs, 38.13547f, 0.5003270f), weighted);
    const size_t block = static_cast<size_t>(fs * 0.4f);
    const size_t step = std::max<size_t>(1, block / 4);
    std::vector<double> powers;
    if (weighted.size() <= block)
    {
        double sum = 0.0;
        for (const float s : weighted)
        {
            sum += static_cast<double>(s) * s;
        }
        powers.push_back(sum / weighted.size());
    }
    else
    {
        for (size_t offset = 0; offset + block <= weighted.size(); offset += step)
        {
            double sum = 0.0;
            for (size_t i = offset; i < offset + block; ++i)
            {
                sum += static_cast<double>(weighted[i]) * weighted[i];
            }
            powers.push_back(sum / block);
        }
    }
    auto loudness = [](double power) { return -0.691 + 10.0 * std::log10(power + 1e-20); };
    double sum = 0.0;
    size_t count = 0;
    for (const double p : powers)
    {
        if (loudness(p) > -70.0)
        {
            sum += p;
            ++count;
        }
    }
    if (count == 0)
    {
        return SILENCE_DB;
    }
    const double relative_gate = loudness(sum / count) - 10.0;
    double gated_sum = 0.0;
    size_t gated_count = 0;
    for (const double p : powers)
    {
        if (loudness(p) > -70.0 && loudness(p) > relative_gate)
        {
            gated_sum += p;
            ++gated_count;
        }
    }
    if (gated_count == 0)
    {
        return SILENCE_DB;
    }
    return static_cast<float>(loudness(gated_sum / gated_count));
}

void ApplyGain(std::vector<float> &samples, float gain_db)
{
    const float g = DbToLinear(gain_db);
    for (auto &s : samples)
    {
        s *= g;
    }
}

float NormalizeLoudness(AudioBuffer &buffer, float target_lufs, float max_peak_db)
{
    const float loudness = MeasureLoudness(buffer);
    if (loudness <= SILENCE_DB + 1.0f)
    {
        return 0.0f;
    }
    float gain = target_lufs - loudness;
    const float peak = PeakDb(buffer.samples);
    if (peak + gain > max_peak_db)
    {
        gain = max_peak_db - peak;
    }
    gain = std::clamp(gain, -40.0f, 40.0f);
    ApplyGain(buffer.samples, gain);
    return gain;
}

float NormalizePeak(AudioBuffer &buffer, float peak_db)
{
    const float peak = PeakDb(buffer.samples);
    if (peak <= SILENCE_DB + 1.0f)
    {
        return 0.0f;
    }
    const float gain = std::clamp(peak_db - peak, -40.0f, 40.0f);
    ApplyGain(buffer.samples, gain);
    return gain;
}

float Compress(AudioBuffer &buffer, const CompressorSettings &settings)
{
    const float fs = static_cast<float>(buffer.sampleRate);
    const float attack = std::exp(-1.0f / (std::max(0.1f, settings.attackMs) * 0.001f * fs));
    const float release = std::exp(-1.0f / (std::max(1.0f, settings.releaseMs) * 0.001f * fs));
    const float ratio = std::max(1.0f, settings.ratio);
    const float knee = std::max(0.0f, settings.kneeDb);
    float reduction = 0.0f;
    float max_reduction = 0.0f;
    for (auto &s : buffer.samples)
    {
        const float level = LinearToDb(std::fabs(s));
        const float over = level - settings.thresholdDb;
        float target = 0.0f;
        if (2.0f * over > knee)
        {
            target = over * (1.0f - 1.0f / ratio);
        }
        else if (knee > 0.0f && 2.0f * std::fabs(over) <= knee)
        {
            const float x = over + knee / 2.0f;
            target = (1.0f - 1.0f / ratio) * x * x / (2.0f * knee);
        }
        const float coefficient = target > reduction ? attack : release;
        reduction = coefficient * reduction + (1.0f - coefficient) * target;
        max_reduction = std::max(max_reduction, reduction);
        s *= DbToLinear(settings.makeupDb - reduction);
    }
    return max_reduction;
}

float DeEss(AudioBuffer &buffer, float frequency, float threshold_db, float max_reduction_db)
{
    const float fs = static_cast<float>(buffer.sampleRate);
    if (frequency >= fs * 0.45f)
    {
        return 0.0f;
    }
    // Complementary split (low + high == input) so attenuating the high band never causes
    // phase cancellation in the untouched part of the spectrum.
    std::vector<float> high = buffer.samples;
    ProcessBuffer(MakeLowPass(fs, frequency, 0.7071f), high);
    for (size_t i = 0; i < high.size(); ++i)
    {
        high[i] = buffer.samples[i] - high[i];
    }
    const float attack = std::exp(-1.0f / (0.002f * fs));
    const float release = std::exp(-1.0f / (0.06f * fs));
    float envelope = 0.0f;
    float max_reduction = 0.0f;
    for (size_t i = 0; i < buffer.samples.size(); ++i)
    {
        const float level = std::fabs(high[i]);
        const float coefficient = level > envelope ? attack : release;
        envelope = coefficient * envelope + (1.0f - coefficient) * level;
        const float over = LinearToDb(envelope) - threshold_db;
        const float reduction = std::clamp(over * 0.6f, 0.0f, max_reduction_db);
        max_reduction = std::max(max_reduction, reduction);
        const float g = DbToLinear(-reduction);
        buffer.samples[i] -= high[i] * (1.0f - g);
    }
    return max_reduction;
}

void ApplyFades(AudioBuffer &buffer, float fade_in_ms, float fade_out_ms)
{
    const size_t count = buffer.samples.size();
    const size_t fade_in = std::min(count, static_cast<size_t>(buffer.sampleRate * fade_in_ms / 1000.0f));
    const size_t fade_out = std::min(count, static_cast<size_t>(buffer.sampleRate * fade_out_ms / 1000.0f));
    for (size_t i = 0; i < fade_in; ++i)
    {
        const float t = static_cast<float>(i) / fade_in;
        buffer.samples[i] *= 0.5f - 0.5f * std::cos(static_cast<float>(M_PI) * t);
    }
    for (size_t i = 0; i < fade_out; ++i)
    {
        const float t = static_cast<float>(i) / fade_out;
        buffer.samples[count - 1 - i] *= 0.5f - 0.5f * std::cos(static_cast<float>(M_PI) * t);
    }
}

AudioBuffer Resample(const AudioBuffer &buffer, int target_rate)
{
    if (target_rate <= 0 || buffer.sampleRate == target_rate || buffer.samples.empty())
    {
        AudioBuffer copy = buffer;
        if (target_rate > 0)
        {
            copy.sampleRate = target_rate;
        }
        return copy;
    }
    const double ratio = static_cast<double>(target_rate) / buffer.sampleRate;
    const double cutoff = std::min(1.0, ratio) * 0.97;
    const int half_width = static_cast<int>(std::ceil(12.0 / cutoff));
    AudioBuffer out;
    out.sampleRate = target_rate;
    const size_t out_count = static_cast<size_t>(std::floor(buffer.samples.size() * ratio));
    out.samples.resize(out_count);
    const int input_count = static_cast<int>(buffer.samples.size());
    for (size_t n = 0; n < out_count; ++n)
    {
        const double t = n / ratio;
        const int center = static_cast<int>(std::floor(t));
        double sum = 0.0;
        double weight_sum = 0.0;
        for (int k = center - half_width + 1; k <= center + half_width; ++k)
        {
            if (k < 0 || k >= input_count)
            {
                continue;
            }
            const double x = t - k;
            const double arg = M_PI * cutoff * x;
            const double sinc = std::fabs(arg) < 1e-9 ? 1.0 : std::sin(arg) / arg;
            const double wpos = x / half_width;
            if (std::fabs(wpos) >= 1.0)
            {
                continue;
            }
            const double window = 0.42 + 0.5 * std::cos(M_PI * wpos) + 0.08 * std::cos(2.0 * M_PI * wpos);
            const double w = cutoff * sinc * window;
            sum += buffer.samples[k] * w;
            weight_sum += w;
        }
        out.samples[n] = static_cast<float>(weight_sum > 1e-9 ? sum / weight_sum : 0.0);
    }
    return out;
}
} // namespace myvoice::dsp
