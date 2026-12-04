#include "platform/platform.h"
#include "core/file_utils.h"

#include <cstdlib>
#include <filesystem>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace fs = std::filesystem;

namespace myvoice::platform
{
namespace
{
bool persistenceReady = false;
bool persistPending = false;
bool persistenceDegraded = false;
double persistenceWait = 0.0;
double persistTimer = 0.0;
ImportCallback pendingImport;
} // namespace

#ifdef __EMSCRIPTEN__
EM_JS(void, JsMountPersistence, (), {
    try
    {
        FS.mkdir('/persist');
    }
    catch (e)
    {
    }
    FS.mount(IDBFS, {}, '/persist');
    FS.syncfs(true, function(err) {
        if (err)
        {
            console.warn('MyVoice: could not load saved data from IndexedDB', err);
        }
        Module.ccall('myvoice_on_persistence_ready', null, [], []);
    });
});

EM_JS(void, JsSyncPersistence, (), {
    if (Module.myvoiceSyncing)
    {
        Module.myvoiceSyncAgain = true;
        return;
    }
    Module.myvoiceSyncing = true;
    FS.syncfs(false, function(err) {
        Module.myvoiceSyncing = false;
        if (err)
        {
            console.warn('MyVoice: saving to IndexedDB failed', err);
        }
        if (Module.myvoiceSyncAgain)
        {
            Module.myvoiceSyncAgain = false;
            FS.syncfs(false, function() {});
        }
    });
});

EM_JS(void, JsDownload, (const char *name, const uint8_t *data, int size), {
    const bytes = HEAPU8.slice(data, data + size);
    const blob = new Blob([bytes], {type : 'application/octet-stream'});
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = UTF8ToString(name);
    document.body.appendChild(a);
    a.click();
    setTimeout(function() {
        URL.revokeObjectURL(url);
        a.remove();
    }, 2000);
});

EM_JS(void, JsPickFile, (const char *accept), {
    const input = document.createElement('input');
    input.type = 'file';
    input.accept = UTF8ToString(accept);
    input.style.display = 'none';
    input.onchange = function() {
        const file = input.files && input.files[0];
        if (!file)
        {
            return;
        }
        const reader = new FileReader();
        reader.onload = function() {
            const bytes = new Uint8Array(reader.result);
            const path = '/tmp/import.bin';
            try
            {
                FS.mkdir('/tmp');
            }
            catch (e)
            {
            }
            FS.writeFile(path, bytes);
            Module.ccall('myvoice_on_file_imported', null, [ 'string', 'string' ], [ file.name, path ]);
        };
        reader.readAsArrayBuffer(file);
        input.remove();
    };
    document.body.appendChild(input);
    input.click();
});
#endif

bool IsWeb()
{
#ifdef __EMSCRIPTEN__
    return true;
#else
    return false;
#endif
}

std::string HomeDirectory()
{
#ifdef _WIN32
    if (const char *profile = std::getenv("USERPROFILE"))
    {
        return profile;
    }
#endif
    if (const char *home = std::getenv("HOME"))
    {
        return home;
    }
    return ".";
}

std::string DataRoot()
{
#ifdef __EMSCRIPTEN__
    return "/persist/MyVoice";
#elif defined(_WIN32)
    if (const char *appdata = std::getenv("APPDATA"))
    {
        return std::string(appdata) + "/MyVoice";
    }
    return HomeDirectory() + "/MyVoice";
#else
    if (const char *override_dir = std::getenv("MYVOICE_DATA_DIR"))
    {
        return override_dir;
    }
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg)
    {
        return std::string(xdg) + "/MyVoice";
    }
    return HomeDirectory() + "/.local/share/MyVoice";
#endif
}

std::string DownloadsDirectory()
{
    const std::string downloads = HomeDirectory() + "/Downloads";
    std::error_code ec;
    if (fs::is_directory(downloads, ec))
    {
        return downloads + "/MyVoice";
    }
    return DataRoot() + "/Exports";
}

void InitPersistence()
{
#ifdef __EMSCRIPTEN__
    JsMountPersistence();
#else
    persistenceReady = true;
#endif
}

bool PersistenceReady()
{
    return persistenceReady;
}

void Persist()
{
    persistPending = true;
    persistTimer = 0.0;
}

bool PersistenceDegraded()
{
    return persistenceDegraded;
}

void Update(double delta_seconds)
{
    if (!persistenceReady)
    {
        persistenceWait += delta_seconds;
        if (persistenceWait > 4.0)
        {
            persistenceReady = true;
            persistenceDegraded = true;
        }
        return;
    }
    if (!persistPending)
    {
        return;
    }
    persistTimer += delta_seconds;
    if (persistTimer < 0.4)
    {
        return;
    }
    persistPending = false;
#ifdef __EMSCRIPTEN__
    JsSyncPersistence();
#endif
}

SaveResult OfferDownload(const std::string &file_name, const std::vector<uint8_t> &bytes)
{
    SaveResult result;
#ifdef __EMSCRIPTEN__
    JsDownload(file_name.c_str(), bytes.data(), static_cast<int>(bytes.size()));
    result.ok = true;
    result.location = file_name;
#else
    const std::string directory = DownloadsDirectory();
    EnsureDirectory(directory);
    std::string path = JoinPath(directory, file_name);
    const fs::path original(path);
    int suffix = 2;
    std::error_code ec;
    while (fs::exists(path, ec))
    {
        path = (original.parent_path() / (original.stem().string() + "_" + std::to_string(suffix++) + original.extension().string())).string();
    }
    result.ok = WriteFileAtomic(path, bytes, false);
    result.location = path;
    if (!result.ok)
    {
        result.error = "Cannot write " + path;
    }
#endif
    return result;
}

bool RequestImport(const std::string &accept, ImportCallback callback)
{
#ifdef __EMSCRIPTEN__
    pendingImport = std::move(callback);
    JsPickFile(accept.c_str());
    return true;
#else
    (void)accept;
    (void)callback;
    return false;
#endif
}

void DeliverImportedFile(const std::string &file_name, std::vector<uint8_t> bytes)
{
    if (pendingImport)
    {
        auto callback = std::move(pendingImport);
        pendingImport = nullptr;
        callback(file_name, std::move(bytes));
    }
}

void OpenFolder(const std::string &path)
{
#if defined(__EMSCRIPTEN__)
    (void)path;
#elif defined(_WIN32)
    const std::string command = "explorer \"" + path + "\"";
    std::system(command.c_str());
#elif defined(__APPLE__)
    const std::string command = "open \"" + path + "\" &";
    std::system(command.c_str());
#else
    const std::string command = "xdg-open \"" + path + "\" >/dev/null 2>&1 &";
    std::system(command.c_str());
#endif
}

void MarkPersistenceReady()
{
    persistenceReady = true;
}
} // namespace myvoice::platform

extern "C"
{
#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void myvoice_on_persistence_ready()
{
    myvoice::platform::MarkPersistenceReady();
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void myvoice_on_file_imported(const char *name, const char *path)
{
    auto bytes = myvoice::ReadBinaryFile(path);
    std::error_code ec;
    std::filesystem::remove(path, ec);
    if (bytes)
    {
        myvoice::platform::DeliverImportedFile(name ? name : "import", std::move(*bytes));
    }
}
}
