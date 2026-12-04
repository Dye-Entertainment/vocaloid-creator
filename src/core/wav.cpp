#include "core/wav.h"
#include "core/file_utils.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace myvoice
{
namespace
{
void PutU16(std::vector<uint8_t> &out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

void PutU32(std::vector<uint8_t> &out, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
    {
        out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
    }
}

void PutTag(std::vector<uint8_t> &out, const char *tag)
{
    out.insert(out.end(), tag, tag + 4);
}

uint16_t GetU16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t GetU32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

std::vector<uint8_t> Encode(
    const float *samples, size_t frames, int channels, int sample_rate, WavSampleFormat format
)
{
    const int bits = BitsPerSample(format);
    const int bytes_per_sample = bits / 8;
    const uint32_t data_size = static_cast<uint32_t>(frames * channels * bytes_per_sample);
    std::vector<uint8_t> out;
    out.reserve(44 + data_size);
    PutTag(out, "RIFF");
    PutU32(out, 36 + data_size);
    PutTag(out, "WAVE");
    PutTag(out, "fmt ");
    PutU32(out, 16);
    PutU16(out, format == WavSampleFormat::Float32 ? 3 : 1);
    PutU16(out, static_cast<uint16_t>(channels));
    PutU32(out, static_cast<uint32_t>(sample_rate));
    PutU32(out, static_cast<uint32_t>(sample_rate * channels * bytes_per_sample));
    PutU16(out, static_cast<uint16_t>(channels * bytes_per_sample));
    PutU16(out, static_cast<uint16_t>(bits));
    PutTag(out, "data");
    PutU32(out, data_size);
    const size_t count = frames * channels;
    for (size_t i = 0; i < count; ++i)
    {
        const float s = std::clamp(std::isfinite(samples[i]) ? samples[i] : 0.0f, -1.0f, 1.0f);
        switch (format)
        {
        case WavSampleFormat::Pcm16:
        {
            const auto v = static_cast<int16_t>(std::lround(s * 32767.0f));
            PutU16(out, static_cast<uint16_t>(v));
            break;
        }
        case WavSampleFormat::Pcm24:
        {
            const auto v = static_cast<int32_t>(std::lround(s * 8388607.0f));
            out.push_back(static_cast<uint8_t>(v & 0xff));
            out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
            out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
            break;
        }
        case WavSampleFormat::Float32:
        {
            uint32_t bits_value = 0;
            std::memcpy(&bits_value, &s, 4);
            PutU32(out, bits_value);
            break;
        }
        }
    }
    return out;
}

struct DecodedWav
{
    std::vector<float> interleaved;
    int channels = 0;
    int sampleRate = 0;
};

std::optional<DecodedWav> Decode(const std::vector<uint8_t> &bytes, std::string *error)
{
    auto fail = [error](const char *message) -> std::optional<DecodedWav>
    {
        if (error)
        {
            *error = message;
        }
        return std::nullopt;
    };
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
    {
        return fail("not a RIFF/WAVE file");
    }
    int audio_format = 0;
    int channels = 0;
    int sample_rate = 0;
    int bits = 0;
    const uint8_t *data = nullptr;
    size_t data_size = 0;
    size_t pos = 12;
    while (pos + 8 <= bytes.size())
    {
        const uint8_t *chunk = bytes.data() + pos;
        const uint32_t chunk_size = GetU32(chunk + 4);
        const size_t body = pos + 8;
        const size_t available = bytes.size() - body;
        const size_t size = std::min<size_t>(chunk_size, available);
        if (std::memcmp(chunk, "fmt ", 4) == 0)
        {
            if (size < 16)
            {
                return fail("fmt chunk too small");
            }
            audio_format = GetU16(bytes.data() + body);
            channels = GetU16(bytes.data() + body + 2);
            sample_rate = static_cast<int>(GetU32(bytes.data() + body + 4));
            bits = GetU16(bytes.data() + body + 14);
            if (audio_format == 0xFFFE && size >= 26)
            {
                audio_format = GetU16(bytes.data() + body + 24);
            }
        }
        else if (std::memcmp(chunk, "data", 4) == 0)
        {
            data = bytes.data() + body;
            data_size = size;
        }
        pos = body + chunk_size + (chunk_size & 1u);
    }
    if (channels <= 0 || channels > 32 || sample_rate <= 0 || sample_rate > 768000)
    {
        return fail("unsupported or missing fmt chunk");
    }
    if (!data)
    {
        return fail("missing data chunk");
    }
    const bool is_float = audio_format == 3;
    if (!(audio_format == 1 || is_float))
    {
        return fail("unsupported WAV encoding (only PCM and IEEE float)");
    }
    if (is_float ? (bits != 32 && bits != 64) : (bits != 8 && bits != 16 && bits != 24 && bits != 32))
    {
        return fail("unsupported bit depth");
    }
    const int bytes_per_sample = bits / 8;
    const size_t count = data_size / bytes_per_sample;
    DecodedWav out;
    out.channels = channels;
    out.sampleRate = sample_rate;
    out.interleaved.resize(count - count % channels);
    for (size_t i = 0; i < out.interleaved.size(); ++i)
    {
        const uint8_t *p = data + i * bytes_per_sample;
        float v = 0.0f;
        if (is_float)
        {
            if (bits == 32)
            {
                std::memcpy(&v, p, 4);
            }
            else
            {
                double d = 0.0;
                std::memcpy(&d, p, 8);
                v = static_cast<float>(d);
            }
        }
        else
        {
            switch (bits)
            {
            case 8:
                v = (static_cast<int>(p[0]) - 128) / 128.0f;
                break;
            case 16:
                v = static_cast<int16_t>(GetU16(p)) / 32768.0f;
                break;
            case 24:
            {
                int32_t x = p[0] | (p[1] << 8) | (p[2] << 16);
                if (x & 0x800000)
                {
                    x |= ~0xffffff;
                }
                v = x / 8388608.0f;
                break;
            }
            case 32:
                v = static_cast<float>(static_cast<int32_t>(GetU32(p)) / 2147483648.0);
                break;
            }
        }
        out.interleaved[i] = std::isfinite(v) ? v : 0.0f;
    }
    return out;
}
} // namespace

int BitsPerSample(WavSampleFormat format)
{
    switch (format)
    {
    case WavSampleFormat::Pcm16:
        return 16;
    case WavSampleFormat::Pcm24:
        return 24;
    case WavSampleFormat::Float32:
        return 32;
    }
    return 16;
}

WavSampleFormat WavFormatFromBits(int bits)
{
    if (bits >= 32)
    {
        return WavSampleFormat::Float32;
    }
    if (bits >= 24)
    {
        return WavSampleFormat::Pcm24;
    }
    return WavSampleFormat::Pcm16;
}

std::vector<uint8_t> EncodeWav(const AudioBuffer &buffer, WavSampleFormat format)
{
    return Encode(buffer.samples.data(), buffer.samples.size(), 1, buffer.sampleRate, format);
}

std::vector<uint8_t> EncodeWav(const StereoBuffer &buffer, WavSampleFormat format)
{
    return Encode(buffer.samples.data(), buffer.samples.size() / 2, 2, buffer.sampleRate, format);
}

std::optional<AudioBuffer> DecodeWav(const std::vector<uint8_t> &bytes, std::string *error)
{
    auto decoded = Decode(bytes, error);
    if (!decoded)
    {
        return std::nullopt;
    }
    AudioBuffer out;
    out.sampleRate = decoded->sampleRate;
    const size_t frames = decoded->interleaved.size() / decoded->channels;
    out.samples.resize(frames);
    for (size_t f = 0; f < frames; ++f)
    {
        float sum = 0.0f;
        for (int c = 0; c < decoded->channels; ++c)
        {
            sum += decoded->interleaved[f * decoded->channels + c];
        }
        out.samples[f] = sum / decoded->channels;
    }
    return out;
}

std::optional<StereoBuffer> DecodeWavStereo(const std::vector<uint8_t> &bytes, std::string *error)
{
    auto decoded = Decode(bytes, error);
    if (!decoded)
    {
        return std::nullopt;
    }
    StereoBuffer out;
    out.sampleRate = decoded->sampleRate;
    const size_t frames = decoded->interleaved.size() / decoded->channels;
    out.samples.resize(frames * 2);
    for (size_t f = 0; f < frames; ++f)
    {
        const float l = decoded->interleaved[f * decoded->channels];
        const float r = decoded->channels > 1 ? decoded->interleaved[f * decoded->channels + 1] : l;
        out.samples[f * 2] = l;
        out.samples[f * 2 + 1] = r;
    }
    return out;
}

bool WriteWavFile(const std::string &path, const AudioBuffer &buffer, WavSampleFormat format)
{
    return WriteFileAtomic(path, EncodeWav(buffer, format), false);
}

bool WriteWavFile(const std::string &path, const StereoBuffer &buffer, WavSampleFormat format)
{
    return WriteFileAtomic(path, EncodeWav(buffer, format), false);
}

std::optional<AudioBuffer> ReadWavFile(const std::string &path, std::string *error)
{
    auto bytes = ReadBinaryFile(path);
    if (!bytes)
    {
        if (error)
        {
            *error = "cannot read " + path;
        }
        return std::nullopt;
    }
    return DecodeWav(*bytes, error);
}
} // namespace myvoice
