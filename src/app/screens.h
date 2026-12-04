#pragma once
#include "app/app_state.h"

namespace myvoice
{
void DrawHome(AppContext &app);
void DrawWizard(AppContext &app);
void DrawManager(AppContext &app);
void DrawRecording(AppContext &app);
void DrawProcessing(AppContext &app);
void DrawEditor(AppContext &app);
void DrawSinging(AppContext &app);
void DrawDialogue(AppContext &app);
void DrawExport(AppContext &app);
void DrawSettings(AppContext &app);
void DrawAbout(AppContext &app);

// Per-frame logic that must run even when its screen is not drawn.
void UpdateRecording(AppContext &app, double delta_seconds);
void UpdateDialogue(AppContext &app, double delta_seconds);

// Shared helpers.
void ExportVoicebank(AppContext &app);
void StartImportVoicebank(AppContext &app, const char *desktop_path);
void DrawNoVoicebank(AppContext &app, const char *what);
void DrawMicrophoneSelector(AppContext &app, float width);
// Desktop file browser for imports; returns true when a file was chosen into path.
bool DrawFileBrowser(const char *id, std::string &directory, char *path, size_t path_size, const char *extension);
} // namespace myvoice
