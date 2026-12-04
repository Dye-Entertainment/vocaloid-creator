#include "audio/audio_engine.h"
#include "core/dsp.h"

#include "miniaudio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace myvoice
{
namespace
{
constexpr uint32_t RING_FRAMES = AudioEngine::ENGINE_RATE * 2;
constexpr size_t SCOPE_BINS = 600; // 3 s at 5 ms per bin
constexpr size_t PREROLL_FRAMES = AudioEngine::ENGINE_RATE * 3 / 10;
} // namespace

struct AudioEngine::Impl
{
    ma_context context{};
    bool contextReady = false;
    ma_device captureDevice{};
    bool captureReady = false;
    ma_device playbackDevice{};
    bool playbackReady = false;
    ma_pcm_rb captureRing{};
    ma_pcm_rb monitorRing{};
    bool ringsReady = false;
    std::vector<ma_device_id> captureIds;
    std::vector<ma_device_id> playbackIds;
};

struct AudioCallbacks
{
    static void Capture(ma_device *device, void *output, const void *input, ma_uint32 frames)
    {
        (void)output;
        auto *engine = static_cast<AudioEngine *>(device->pUserData);
        if (engine && input)
        {
            engine->HandleCapture(static_cast<const float *>(input), frames);
        }
    }

    static void Playback(ma_device *device, void *output, const void *input, ma_uint32 frames)
    {
        (void)input;
        auto *engine = static_cast<AudioEngine *>(device->pUserData);
        if (engine && output)
        {
            engine->HandlePlayback(static_cast<float *>(output), frames);
        }
    }

    static void Notification(const ma_device_notification *notification)
    {
        auto *engine = static_cast<AudioEngine *>(notification->pDevice->pUserData);
        if (engine && notification->type == ma_device_notification_type_stopped)
        {
            engine->captureStoppedFlag = true;
        }
    }
};

AudioEngine::AudioEngine() : impl(std::make_unique<Impl>())
{
    scopeMin.assign(SCOPE_BINS, 0.0f);
    scopeMax.assign(SCOPE_BINS, 0.0f);
}

AudioEngine::~AudioEngine()
{
    Shutdown();
}

bool AudioEngine::Initialize()
{
    if (impl->contextReady)
    {
        return true;
    }
    if (ma_context_init(nullptr, 0, nullptr, &impl->context) != MA_SUCCESS)
    {
        lastError = "No audio backend is available on this system.";
        return false;
    }
    impl->contextReady = true;
    if (ma_pcm_rb_init(ma_format_f32, 1, RING_FRAMES, nullptr, nullptr, &impl->captureRing) != MA_SUCCESS ||
        ma_pcm_rb_init(ma_format_f32, 1, RING_FRAMES / 4, nullptr, nullptr, &impl->monitorRing) != MA_SUCCESS)
    {
        lastError = "Cannot allocate audio buffers.";
        return false;
    }
    impl->ringsReady = true;
    RefreshDevices();
    return true;
}

void AudioEngine::Shutdown()
{
    if (!impl)
    {
        return;
    }
    CloseInput();
    if (impl->playbackReady)
    {
        ma_device_uninit(&impl->playbackDevice);
        impl->playbackReady = false;
    }
    if (impl->ringsReady)
    {
        ma_pcm_rb_uninit(&impl->captureRing);
        ma_pcm_rb_uninit(&impl->monitorRing);
        impl->ringsReady = false;
    }
    if (impl->contextReady)
    {
        ma_context_uninit(&impl->context);
        impl->contextReady = false;
    }
}

void AudioEngine::RefreshDevices()
{
    if (!impl->contextReady)
    {
        return;
    }
    ma_device_info *playback_infos = nullptr;
    ma_device_info *capture_infos = nullptr;
    ma_uint32 playback_count = 0;
    ma_uint32 capture_count = 0;
    if (ma_context_get_devices(&impl->context, &playback_infos, &playback_count, &capture_infos, &capture_count) != MA_SUCCESS)
    {
        return;
    }
    captureDevices.clear();
    playbackDevices.clear();
    impl->captureIds.clear();
    impl->playbackIds.clear();
    for (ma_uint32 i = 0; i < capture_count; ++i)
    {
        captureDevices.push_back({capture_infos[i].name, capture_infos[i].isDefault != 0});
        impl->captureIds.push_back(capture_infos[i].id);
    }
    for (ma_uint32 i = 0; i < playback_count; ++i)
    {
        playbackDevices.push_back({playback_infos[i].name, playback_infos[i].isDefault != 0});
        impl->playbackIds.push_back(playback_infos[i].id);
    }
}

bool AudioEngine::OpenInput(const std::string &name)
{
    if (!Initialize())
    {
        return false;
    }
    CloseInput();
    ma_device_config config = ma_device_config_init(ma_device_type_capture);
    config.capture.format = ma_format_f32;
    config.capture.channels = 1;
    config.sampleRate = ENGINE_RATE;
    config.dataCallback = &AudioCallbacks::Capture;
    config.notificationCallback = &AudioCallbacks::Notification;
    config.pUserData = this;
    config.periodSizeInMilliseconds = 10;
    for (size_t i = 0; i < captureDevices.size(); ++i)
    {
        if (!name.empty() && captureDevices[i].name == name)
        {
            config.capture.pDeviceID = &impl->captureIds[i];
        }
    }
    if (ma_device_init(&impl->context, &config, &impl->captureDevice) != MA_SUCCESS)
    {
        lastError = "Cannot open the microphone" + (name.empty() ? std::string() : " \"" + name + "\"") + ".";
        return false;
    }
    impl->captureReady = true;
    captureStoppedFlag = false;
    if (ma_device_start(&impl->captureDevice) != MA_SUCCESS)
    {
        lastError = "The microphone could not be started.";
        ma_device_uninit(&impl->captureDevice);
        impl->captureReady = false;
        return false;
    }
    char device_name[256] = {};
    ma_device_get_name(&impl->captureDevice, ma_device_type_capture, device_name, sizeof(device_name), nullptr);
    inputName = name.empty() ? std::string(device_name) : name;
    inputLost = false;
    inputReceived = false;
    secondsWithoutInput = 0.0;
    lastError.clear();
    return true;
}

void AudioEngine::CloseInput()
{
    if (impl && impl->captureReady)
    {
        ma_device_uninit(&impl->captureDevice);
        impl->captureReady = false;
    }
    recording = false;
    peakDb = -120.0f;
    rmsDb = -120.0f;
}

bool AudioEngine::InputOpen() const
{
    return impl && impl->captureReady;
}

bool AudioEngine::OpenOutput(const std::string &name)
{
    if (!Initialize())
    {
        return false;
    }
    if (impl->playbackReady)
    {
        ma_device_uninit(&impl->playbackDevice);
        impl->playbackReady = false;
    }
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = ENGINE_RATE;
    config.dataCallback = &AudioCallbacks::Playback;
    config.pUserData = this;
    config.periodSizeInMilliseconds = 10;
    for (size_t i = 0; i < playbackDevices.size(); ++i)
    {
        if (!name.empty() && playbackDevices[i].name == name)
        {
            config.playback.pDeviceID = &impl->playbackIds[i];
        }
    }
    if (ma_device_init(&impl->context, &config, &impl->playbackDevice) != MA_SUCCESS)
    {
        lastError = "Cannot open the audio output.";
        return false;
    }
    impl->playbackReady = true;
    if (ma_device_start(&impl->playbackDevice) != MA_SUCCESS)
    {
        lastError = "Cannot start the audio output.";
        return false;
    }
    outputName = name;
    return true;
}

void AudioEngine::HandleCapture(const float *input, uint32_t frames)
{
    capturedFrames += frames;
    ma_uint32 remaining = frames;
    const float *source = input;
    while (remaining > 0)
    {
        ma_uint32 chunk = remaining;
        void *write = nullptr;
        if (ma_pcm_rb_acquire_write(&impl->captureRing, &chunk, &write) != MA_SUCCESS || chunk == 0)
        {
            break; // UI thread is not draining (overrun); drop the rest of this block.
        }
        std::memcpy(write, source, chunk * sizeof(float));
        ma_pcm_rb_commit_write(&impl->captureRing, chunk);
        source += chunk;
        remaining -= chunk;
    }
    if (monitoring)
    {
        ma_uint32 chunk = frames;
        void *write = nullptr;
        if (ma_pcm_rb_acquire_write(&impl->monitorRing, &chunk, &write) == MA_SUCCESS && chunk > 0)
        {
            std::memcpy(write, input, chunk * sizeof(float));
            ma_pcm_rb_commit_write(&impl->monitorRing, chunk);
        }
    }
}

void AudioEngine::HandlePlayback(float *output, uint32_t frames)
{
    std::memset(output, 0, frames * 2 * sizeof(float));
    {
        std::lock_guard<std::mutex> lock(voiceMutex);
        for (auto &voice : voices)
        {
            const auto &data = *voice.stereo;
            const size_t total = data.size() / 2;
            for (uint32_t f = 0; f < frames && voice.position < total; ++f, ++voice.position)
            {
                output[f * 2] += data[voice.position * 2] * voice.gain;
                output[f * 2 + 1] += data[voice.position * 2 + 1] * voice.gain;
            }
        }
        voices.erase(std::remove_if(voices.begin(), voices.end(), [](const Voice &v) { return v.position >= v.stereo->size() / 2; }), voices.end());
    }
    if (monitoring)
    {
        ma_uint32 chunk = frames;
        void *read = nullptr;
        if (ma_pcm_rb_acquire_read(&impl->monitorRing, &chunk, &read) == MA_SUCCESS && chunk > 0)
        {
            const float *mono = static_cast<const float *>(read);
            for (ma_uint32 f = 0; f < chunk; ++f)
            {
                output[f * 2] += mono[f] * 0.8f;
                output[f * 2 + 1] += mono[f] * 0.8f;
            }
            ma_pcm_rb_commit_read(&impl->monitorRing, chunk);
        }
    }
    const float volume = masterVolume;
    for (uint32_t i = 0; i < frames * 2; ++i)
    {
        output[i] = std::clamp(output[i] * volume, -1.0f, 1.0f);
    }
}

void AudioEngine::Update(double delta_seconds)
{
    clipHold = std::max(0.0, clipHold - delta_seconds);
    if (!InputOpen())
    {
        return;
    }
    const uint64_t before = capturedFrames;
    std::vector<float> block;
    while (true)
    {
        ma_uint32 chunk = 4096;
        void *read = nullptr;
        if (ma_pcm_rb_acquire_read(&impl->captureRing, &chunk, &read) != MA_SUCCESS || chunk == 0)
        {
            break;
        }
        const float *data = static_cast<const float *>(read);
        block.insert(block.end(), data, data + chunk);
        ma_pcm_rb_commit_read(&impl->captureRing, chunk);
    }
    (void)before;
    if (block.empty())
    {
        secondsWithoutInput += delta_seconds;
        peakDb = std::max(-120.0f, peakDb - static_cast<float>(delta_seconds * 30.0));
        rmsDb = std::max(-120.0f, rmsDb - static_cast<float>(delta_seconds * 30.0));
    }
    else
    {
        secondsWithoutInput = 0.0;
        inputReceived = true;
        float peak = 0.0f;
        double sum = 0.0;
        for (const float v : block)
        {
            peak = std::max(peak, std::fabs(v));
            sum += static_cast<double>(v) * v;
            if (std::fabs(v) >= 0.999f)
            {
                clipHold = 1.5;
            }
        }
        const float block_peak = dsp::LinearToDb(peak);
        const float block_rms = static_cast<float>(10.0 * std::log10(sum / block.size() + 1e-12));
        peakDb = std::max(block_peak, peakDb - static_cast<float>(delta_seconds * 20.0));
        rmsDb = rmsDb + (block_rms - rmsDb) * 0.4f;

        const int per_bin = ENGINE_RATE / 200;
        for (const float v : block)
        {
            if (scopeAccCount == 0)
            {
                scopeAccMin = v;
                scopeAccMax = v;
            }
            scopeAccMin = std::min(scopeAccMin, v);
            scopeAccMax = std::max(scopeAccMax, v);
            if (++scopeAccCount >= per_bin)
            {
                scopeMin.erase(scopeMin.begin());
                scopeMax.erase(scopeMax.begin());
                scopeMin.push_back(scopeAccMin);
                scopeMax.push_back(scopeAccMax);
                scopeAccCount = 0;
            }
        }
        if (recording)
        {
            recorded.samples.insert(recorded.samples.end(), block.begin(), block.end());
        }
        else
        {
            preroll.insert(preroll.end(), block.begin(), block.end());
            if (preroll.size() > PREROLL_FRAMES)
            {
                preroll.erase(preroll.begin(), preroll.begin() + static_cast<long>(preroll.size() - PREROLL_FRAMES));
            }
        }
        if (inputListener)
        {
            inputListener(block.data(), block.size(), ENGINE_RATE);
        }
    }

    if (captureStoppedFlag.exchange(false) && InputOpen())
    {
        inputLost = true;
        lastError = "The microphone stopped. It may have been unplugged.";
    }
#ifndef __EMSCRIPTEN__
    deviceCheckTimer += delta_seconds;
    if (deviceCheckTimer > 2.0)
    {
        deviceCheckTimer = 0.0;
        RefreshDevices();
        if (!inputName.empty() && !captureDevices.empty())
        {
            const bool present = std::any_of(captureDevices.begin(), captureDevices.end(), [&](const AudioDeviceInfo &d) { return d.name == inputName; });
            if (!present && !inputLost)
            {
                inputLost = true;
                lastError = "The microphone \"" + inputName + "\" was disconnected.";
            }
        }
    }
#endif
}

void AudioEngine::StartRecording(bool keep_preroll)
{
    recorded = AudioBuffer{};
    recorded.sampleRate = ENGINE_RATE;
    if (keep_preroll)
    {
        recorded.samples = preroll;
    }
    preroll.clear();
    recording = true;
}

void AudioEngine::StopRecording()
{
    recording = false;
}

PlaybackId AudioEngine::Play(const AudioBuffer &audio, float gain)
{
    const AudioBuffer converted = audio.sampleRate == ENGINE_RATE ? audio : dsp::Resample(audio, ENGINE_RATE);
    StereoBuffer stereo;
    stereo.sampleRate = ENGINE_RATE;
    stereo.samples.resize(converted.samples.size() * 2);
    for (size_t i = 0; i < converted.samples.size(); ++i)
    {
        stereo.samples[i * 2] = converted.samples[i];
        stereo.samples[i * 2 + 1] = converted.samples[i];
    }
    return Play(stereo, gain);
}

PlaybackId AudioEngine::Play(const StereoBuffer &audio, float gain)
{
    if (!impl->playbackReady && !OpenOutput(outputName))
    {
        return 0;
    }
    auto data = std::make_shared<std::vector<float>>();
    if (audio.sampleRate == ENGINE_RATE)
    {
        *data = audio.samples;
    }
    else
    {
        AudioBuffer left;
        AudioBuffer right;
        left.sampleRate = right.sampleRate = audio.sampleRate;
        for (size_t i = 0; i + 1 < audio.samples.size(); i += 2)
        {
            left.samples.push_back(audio.samples[i]);
            right.samples.push_back(audio.samples[i + 1]);
        }
        left = dsp::Resample(left, ENGINE_RATE);
        right = dsp::Resample(right, ENGINE_RATE);
        data->resize(left.samples.size() * 2);
        for (size_t i = 0; i < left.samples.size(); ++i)
        {
            (*data)[i * 2] = left.samples[i];
            (*data)[i * 2 + 1] = right.samples[i];
        }
    }
    std::lock_guard<std::mutex> lock(voiceMutex);
    Voice voice;
    voice.id = nextId++;
    voice.stereo = std::move(data);
    voice.gain = gain;
    voices.push_back(std::move(voice));
    return voices.back().id;
}

void AudioEngine::Stop(PlaybackId id)
{
    std::lock_guard<std::mutex> lock(voiceMutex);
    voices.erase(std::remove_if(voices.begin(), voices.end(), [id](const Voice &v) { return v.id == id; }), voices.end());
}

void AudioEngine::StopAll()
{
    std::lock_guard<std::mutex> lock(voiceMutex);
    voices.clear();
}

bool AudioEngine::IsPlaying(PlaybackId id) const
{
    std::lock_guard<std::mutex> lock(voiceMutex);
    return std::any_of(voices.begin(), voices.end(), [id](const Voice &v) { return v.id == id; });
}

double AudioEngine::PlaybackSeconds(PlaybackId id) const
{
    std::lock_guard<std::mutex> lock(voiceMutex);
    for (const auto &v : voices)
    {
        if (v.id == id)
        {
            return static_cast<double>(v.position) / ENGINE_RATE;
        }
    }
    return -1.0;
}

bool AudioEngine::AnyPlaying() const
{
    std::lock_guard<std::mutex> lock(voiceMutex);
    return !voices.empty();
}
} // namespace myvoice
