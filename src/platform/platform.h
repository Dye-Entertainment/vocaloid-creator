#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Thin platform adapter: everything that differs between the desktop and the browser build.
// Desktop: data lives in $XDG_DATA_HOME/MyVoice (or ~/.local/share/MyVoice, %APPDATA%\MyVoice);
// exports are written to ~/Downloads (or the data folder). Browser: data lives in IndexedDB
// (Emscripten IDBFS mounted at /persist), exports are offered as browser downloads and imports
// come from a file picker. Nothing ever leaves the user's machine.
namespace myvoice::platform
{
bool IsWeb();
std::string DataRoot();

// Browser: mounts IndexedDB and loads the saved files (asynchronous). Desktop: ready at once.
void InitPersistence();
bool PersistenceReady();
// True when the browser storage did not answer in time (e.g. private browsing) and the app
// started without saved data; work is kept in memory and synced if storage becomes available.
bool PersistenceDegraded();
// Schedules writing the virtual filesystem back to IndexedDB (debounced, browser only).
void Persist();
void Update(double delta_seconds);

struct SaveResult
{
    bool ok = false;
    std::string location; // path on desktop, file name in the browser
    std::string error;
};

// Desktop: writes to the user's Downloads folder (falls back to <data>/Exports). Browser:
// triggers a download of the bytes.
SaveResult OfferDownload(const std::string &file_name, const std::vector<uint8_t> &bytes);

using ImportCallback = std::function<void(const std::string &file_name, std::vector<uint8_t> bytes)>;
// Browser: opens a file picker; the callback runs when the user picked a file. Desktop:
// returns false (the UI shows its own file browser instead).
bool RequestImport(const std::string &accept, ImportCallback callback);
// Delivered by the browser glue (myvoice_on_file_imported).
void DeliverImportedFile(const std::string &file_name, std::vector<uint8_t> bytes);

void MarkPersistenceReady();
void OpenFolder(const std::string &path);
std::string HomeDirectory();
std::string DownloadsDirectory();
} // namespace myvoice::platform
