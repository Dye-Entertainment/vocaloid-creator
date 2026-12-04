#pragma once
#include "app/app_state.h"

#include <imgui.h>

#include <string>
#include <vector>

// Theme and reusable widgets for the studio UI (Dear ImGui on top of EvoEngine's OpenGL window).
namespace myvoice::ui
{
void ApplyTheme(float accent_hue, float scale);

ImU32 AccentU32(float alpha = 1.0f, float value = 0.95f);
ImVec4 Accent(float alpha = 1.0f, float value = 0.95f);
ImVec4 KindColor(ToastKind kind);
ImVec4 TextMuted();

void PushFontSize(float size);
void PopFontSize();

bool PrimaryButton(const char *label, ImVec2 size = ImVec2(0, 0), bool enabled = true);
bool SecondaryButton(const char *label, ImVec2 size = ImVec2(0, 0), bool enabled = true);
bool DangerButton(const char *label, ImVec2 size = ImVec2(0, 0), bool enabled = true);
// Round record button; returns true on click. active draws it as a stop square.
bool RecordButton(const char *id, float radius, bool active, bool armed);

bool BeginCard(const char *id, ImVec2 size, bool highlighted = false);
void EndCard();

void Title(const char *text);
void Heading(const char *text);
void Muted(const char *text);
void MutedWrapped(const char *text);
void Pill(const char *text, ToastKind kind);
void HelpMarker(const char *text);

struct WaveformMarker
{
    float seconds = 0.0f;
    ImU32 color = 0;
    const char *label = nullptr;
};

struct WaveformRegion
{
    float startSeconds = 0.0f;
    float endSeconds = 0.0f;
    ImU32 color = 0;
};

// Min/max waveform of a mono buffer. Returns the index of a marker being dragged (or -1) when
// drag_markers is set; *dragged_seconds receives the new position.
int Waveform(
    const char *id, const AudioBuffer &audio, ImVec2 size, ImU32 color,
    const std::vector<WaveformMarker> &markers = {}, const std::vector<WaveformRegion> &regions = {},
    float playhead_seconds = -1.0f, bool drag_markers = false, float *dragged_seconds = nullptr
);
void Scope(const char *id, const std::vector<float> &mins, const std::vector<float> &maxs, ImVec2 size, ImU32 color);
void LevelMeter(const char *id, float peak_db, float rms_db, bool clipping, ImVec2 size);
void Progress(float fraction, ImVec2 size, const char *overlay = nullptr);
void ScoreBadge(int score, Verdict verdict);

// Modal confirmation. Call every frame while *open; returns true once when confirmed.
bool ConfirmModal(const char *title, const std::string &message, bool *open, const char *confirm_label = "Delete");

void DrawToasts(AppContext &app);
void BusyOverlay(AppContext &app);

const char *ScreenName(Screen screen);
} // namespace myvoice::ui
