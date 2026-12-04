#include "app/app_state.h"
#include "core/file_utils.h"
#include "core/wav.h"
#include "platform/platform.h"

#include <algorithm>

namespace myvoice
{
std::string SettingsPath(const AppContext &app)
{
    return JoinPath(app.dataRoot, "settings.json");
}

void AppContext::Notify(const std::string &text, ToastKind kind)
{
    toasts.push_back({text, kind, time});
    if (toasts.size() > 5)
    {
        toasts.erase(toasts.begin());
    }
}

void AppContext::SaveSettings()
{
    if (!storageReady)
    {
        return;
    }
    WriteFileAtomic(SettingsPath(*this), SettingsToJson(settings));
    platform::Persist();
}

bool AppContext::SaveBank()
{
    if (!bank || !banks)
    {
        return false;
    }
    const bool ok = banks->Save(*bank);
    platform::Persist();
    if (!ok)
    {
        Notify("Could not save the voicebank. Check free disk space.", ToastKind::Error);
    }
    return ok;
}

bool AppContext::OpenBank(const std::string &directory)
{
    std::string error;
    bool recovered = false;
    auto loaded = banks->Load(directory, &error, &recovered);
    if (!loaded)
    {
        Notify("Cannot open voicebank: " + error, ToastKind::Error);
        settings.recentVoicebanks.erase(std::remove(settings.recentVoicebanks.begin(), settings.recentVoicebanks.end(), directory), settings.recentVoicebanks.end());
        SaveSettings();
        return false;
    }
    audio.StopAll();
    bank = std::move(*loaded);
    if (recovered)
    {
        Notify("Recovered unsaved recordings after an unexpected shutdown. Please review them.", ToastKind::Warning);
        SaveBank();
    }
    PushRecent(settings, bank->directory);
    SaveSettings();
    recording = RecordingState{};
    const int next = NextIncompleteIndex(*bank, 0);
    recording.entryIndex = next >= 0 ? next : 0;
    editor = EditorState{};
    processing = ProcessingScreenState{};
    singing.cache.clear();
    singing.render.reset();
    return true;
}

void AppContext::CloseBank()
{
    audio.StopAll();
    bank.reset();
    recording = RecordingState{};
    editor = EditorState{};
    processing = ProcessingScreenState{};
}

void AppContext::Navigate(Screen target)
{
    if (screen == Screen::Recording && target != Screen::Recording && audio.IsRecording())
    {
        audio.StopRecording();
        recording.phase = RecordPhase::Idle;
    }
    screen = target;
}

void AppContext::EnsureInput()
{
    inputWanted = true;
    if (audio.InputOpen() && !audio.InputLost())
    {
        return;
    }
    if (!audio.OpenInput(settings.inputDevice))
    {
        if (!settings.inputDevice.empty() && audio.OpenInput(""))
        {
            Notify("Selected microphone not found; using the default microphone.", ToastKind::Warning);
        }
    }
}

const AudioBuffer *AppContext::LoadAudio(const std::string &path)
{
    auto it = waveformCache.find(path);
    if (it != waveformCache.end())
    {
        it->second.lastUsed = time;
        return &it->second.audio;
    }
    auto audio_buffer = ReadWavFile(path);
    if (!audio_buffer)
    {
        return nullptr;
    }
    if (waveformCache.size() > 48)
    {
        auto oldest = std::min_element(waveformCache.begin(), waveformCache.end(), [](const auto &a, const auto &b) { return a.second.lastUsed < b.second.lastUsed; });
        waveformCache.erase(oldest);
    }
    auto &entry = waveformCache[path];
    entry.audio = std::move(*audio_buffer);
    entry.lastUsed = time;
    return &entry.audio;
}

void AppContext::InvalidateAudio(const std::string &path)
{
    waveformCache.erase(path);
}

const PhonemeSet *AppContext::FindPhonemeSet(const std::string &id) const
{
    for (const auto &set : phonemeSets)
    {
        if (set.id == id)
        {
            return &set;
        }
    }
    return nullptr;
}
} // namespace myvoice
