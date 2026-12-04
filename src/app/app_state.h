#pragma once
#include "app/jobs.h"
#include "audio/audio_engine.h"
#include "core/analysis.h"
#include "core/dialogue_profile.h"
#include "core/settings.h"
#include "core/singing.h"
#include "core/speech.h"
#include "core/voicebank_store.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Shared application state passed to every screen. Only the UI thread touches it; background
// jobs receive copies of what they need and hand results back through JobQueue completions.
namespace myvoice
{
enum class Screen
{
    Home,
    Wizard,
    Manager,
    Recording,
    Processing,
    Editor,
    Singing,
    Dialogue,
    Export,
    Settings,
    About
};

enum class ToastKind
{
    Info,
    Success,
    Warning,
    Error
};

struct Toast
{
    std::string text;
    ToastKind kind = ToastKind::Info;
    double createdAt = 0.0;
};

struct WizardState
{
    int step = 0;
    char name[96] = "";
    char creator[96] = "";
    char description[512] = "";
    int phonemeSetIndex = 0;
    int qualityIndex = 1;
    int inputIndex = -1; // -1 = default
    bool micTested = false;
    bool initialized = false;
    std::string error;
};

enum class RecordPhase
{
    Idle,
    Countdown,
    WaitingForVoice,
    Recording,
    Processing,
    Review
};

struct RecordingState
{
    int entryIndex = 0;
    RecordPhase phase = RecordPhase::Idle;
    double phaseTime = 0.0;
    double voiceSeenAt = -1.0;
    double silenceSince = -1.0;
    VoiceActivityDetector vad;
    bool vadActive = false;
    std::optional<PreparedTake> prepared;
    bool showProcessed = true;
    PlaybackId playback = 0;
    bool playbackProcessed = true;
    std::string message;
    ToastKind messageKind = ToastKind::Info;
    double rearmAt = -1.0;
    std::string groupFilter;
};

struct ProcessingScreenState
{
    std::string phonemeId;
    std::string takeId;
    ProcessingSettings settings;
    bool settingsLoaded = false;
    std::optional<PreparedTake> preview;
    std::string previewKey;
    PlaybackId playback = 0;
    bool applyToAll = false;
};

struct EditorState
{
    std::string phonemeId;
    std::string takeId;
    char search[64] = "";
    int dragMarker = -1;
    PlaybackId playback = 0;
    bool confirmDeleteTake = false;
};

struct ManagerState
{
    std::vector<VoicebankSummary> banks;
    bool dirty = true;
    std::string renameTarget;
    char renameBuffer[96] = "";
    std::string deleteTarget;
    std::string duplicateTarget;
    char duplicateBuffer[96] = "";
    char importPath[512] = "";
    std::string browseDirectory;
};

struct DialogueState
{
    std::vector<DialogueProfileSummary> profiles;
    bool profilesDirty = true;
    std::optional<DialogueProfile> profile;
    std::optional<AudioBuffer> sample;
    char newName[96] = "Hero";
    int newPresetIndex = 0;
    char text[512] = "Hello! Welcome to my world!";
    std::optional<DialogueRender> render;
    PlaybackId playback = 0;
    double playStarted = -1.0;
    bool recording = false;
    std::string sourceMode = "record";
    std::string pickPhoneme;
    char presetName[64] = "My variation";
    std::string deleteTarget;
    bool settingsDirty = false;
    double lastEdit = 0.0;
    int compareIndex = -1;
    int variationCount = 8;
    char importPath[512] = "";
};

enum class PreviewMode
{
    Sing,
    Speak
};

struct SingingState
{
    PreviewMode mode = PreviewMode::Sing;
    char sentence[1024] = "";
    std::string sentenceSeededFor; // voicebank the example sentence was picked for
    std::string lyricsSeededFor;   // voicebank the example lyrics were picked for
    SpeechSettings speech;
    char lyrics[512] = "sa ku ra sa ku ra";
    char score[4096] = "";
    bool scoreSeeded = false;
    int baseNote = 60;
    SingingSettings settings;
    std::optional<SingingRender> render;
    PlaybackId playback = 0;
    std::vector<std::string> messages;
    std::map<std::string, SingingSample> cache;
    std::string cacheBank;
};

struct ExportState
{
    std::string lastPath;
    char importPath[512] = "";
};

struct WaveformCacheEntry
{
    AudioBuffer audio;
    double lastUsed = 0.0;
};

struct AppContext
{
    AppSettings settings;
    std::unique_ptr<VoicebankStore> banks;
    std::unique_ptr<DialogueProfileStore> profiles;
    std::vector<PhonemeSet> phonemeSets;
    std::optional<Voicebank> bank;
    AudioEngine audio;
    JobQueue jobs;
    Screen screen = Screen::Home;
    std::vector<Toast> toasts;
    double time = 0.0;
    float dpiScale = 1.0f;
    bool storageReady = false;
    std::string dataRoot;
    bool inputWanted = false;

    WizardState wizard;
    RecordingState recording;
    ProcessingScreenState processing;
    EditorState editor;
    ManagerState manager;
    DialogueState dialogue;
    SingingState singing;
    ExportState exportState;

    std::map<std::string, WaveformCacheEntry> waveformCache;

    void Notify(const std::string &text, ToastKind kind = ToastKind::Info);
    void SaveSettings();
    bool SaveBank();
    bool OpenBank(const std::string &directory);
    void CloseBank();
    void Navigate(Screen target);
    // Opens the microphone (lazily: browsers ask for permission on first use).
    void EnsureInput();
    const AudioBuffer *LoadAudio(const std::string &path);
    void InvalidateAudio(const std::string &path);
    const PhonemeSet *FindPhonemeSet(const std::string &id) const;
};

std::string SettingsPath(const AppContext &app);
} // namespace myvoice
