#pragma once
#include "core/audio_buffer.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Live audio I/O for MyVoice, built on miniaudio (the library behind EvoEngine's audio backend).
// The same code drives ALSA/PulseAudio/PipeWire/WASAPI/CoreAudio on the desktop and the Web Audio
// API (getUserMedia + ScriptProcessor) in the browser build.
//
// Threading: miniaudio calls the device callbacks on its own audio thread (main thread on the
// web). The capture callback only writes into a lock-free ring buffer; Update(), called once per
// UI frame, drains it into the meters, the scope history and the active recording.
namespace myvoice
{
struct AudioDeviceInfo
{
    std::string name;
    bool isDefault = false;
};

using PlaybackId = uint32_t;

class AudioEngine final
{
  public:
    static constexpr int ENGINE_RATE = 48000;

    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine &) = delete;
    AudioEngine &operator=(const AudioEngine &) = delete;

    bool Initialize();
    void Shutdown();

    void RefreshDevices();
    [[nodiscard]] const std::vector<AudioDeviceInfo> &CaptureDevices() const
    {
        return captureDevices;
    }
    [[nodiscard]] const std::vector<AudioDeviceInfo> &PlaybackDevices() const
    {
        return playbackDevices;
    }

    // name empty = system default. Starts streaming immediately (meters work without recording).
    bool OpenInput(const std::string &name);
    void CloseInput();
    [[nodiscard]] bool InputOpen() const;
    [[nodiscard]] const std::string &InputName() const
    {
        return inputName;
    }
    bool OpenOutput(const std::string &name);
    [[nodiscard]] const std::string &OutputName() const
    {
        return outputName;
    }

    // Call once per frame on the UI thread.
    void Update(double delta_seconds);

    // Meters (dBFS) with a short peak hold; clip indicator latches for 1.5 s.
    [[nodiscard]] float InputPeakDb() const
    {
        return peakDb;
    }
    [[nodiscard]] float InputRmsDb() const
    {
        return rmsDb;
    }
    [[nodiscard]] bool InputClipping() const
    {
        return clipHold > 0.0;
    }
    // True when the input device stopped unexpectedly or disappeared from the device list.
    [[nodiscard]] bool InputLost() const
    {
        return inputLost;
    }
    // True when an input is open but no samples arrived for a while (e.g. browser permission
    // pending or denied).
    [[nodiscard]] bool InputStalled() const
    {
        return InputOpen() && secondsWithoutInput > 2.5;
    }
    [[nodiscard]] bool InputEverReceived() const
    {
        return inputReceived;
    }
    [[nodiscard]] const std::string &LastError() const
    {
        return lastError;
    }

    // Rolling history of the input for the live waveform: one min/max pair per 5 ms.
    [[nodiscard]] const std::vector<float> &ScopeMin() const
    {
        return scopeMin;
    }
    [[nodiscard]] const std::vector<float> &ScopeMax() const
    {
        return scopeMax;
    }

    void StartRecording(bool keep_preroll);
    void StopRecording();
    [[nodiscard]] bool IsRecording() const
    {
        return recording;
    }
    [[nodiscard]] const AudioBuffer &Recorded() const
    {
        return recorded;
    }
    // Every block drained from the input (UI thread), used for voice-activity detection.
    std::function<void(const float *samples, size_t count, int sample_rate)> inputListener;

    PlaybackId Play(const AudioBuffer &audio, float gain = 1.0f);
    PlaybackId Play(const StereoBuffer &audio, float gain = 1.0f);
    void Stop(PlaybackId id);
    void StopAll();
    [[nodiscard]] bool IsPlaying(PlaybackId id) const;
    [[nodiscard]] double PlaybackSeconds(PlaybackId id) const;
    [[nodiscard]] bool AnyPlaying() const;

    void SetMonitoring(bool enabled)
    {
        monitoring = enabled;
    }
    void SetMasterVolume(float volume)
    {
        masterVolume = volume;
    }

    struct Impl;

  private:
    void HandleCapture(const float *input, uint32_t frames);
    void HandlePlayback(float *output, uint32_t frames);

    std::unique_ptr<Impl> impl;
    std::vector<AudioDeviceInfo> captureDevices;
    std::vector<AudioDeviceInfo> playbackDevices;
    std::string inputName;
    std::string outputName;
    std::string lastError;
    float peakDb = -120.0f;
    float rmsDb = -120.0f;
    double clipHold = 0.0;
    double secondsWithoutInput = 0.0;
    double deviceCheckTimer = 0.0;
    bool inputReceived = false;
    bool inputLost = false;
    bool recording = false;
    AudioBuffer recorded;
    std::vector<float> preroll;
    std::vector<float> scopeMin;
    std::vector<float> scopeMax;
    float scopeAccMin = 0.0f;
    float scopeAccMax = 0.0f;
    int scopeAccCount = 0;
    std::atomic<bool> monitoring{false};
    std::atomic<float> masterVolume{1.0f};
    std::atomic<bool> captureStoppedFlag{false};
    std::atomic<uint64_t> capturedFrames{0};

    struct Voice
    {
        PlaybackId id = 0;
        std::shared_ptr<const std::vector<float>> stereo;
        size_t position = 0;
        float gain = 1.0f;
    };
    mutable std::mutex voiceMutex;
    std::vector<Voice> voices;
    PlaybackId nextId = 1;

    friend struct AudioCallbacks;
};
} // namespace myvoice
