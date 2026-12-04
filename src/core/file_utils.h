#pragma once
#include <exception>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace myvoice
{
std::optional<std::vector<uint8_t>> ReadBinaryFile(const std::string &path);
std::optional<std::string> ReadTextFile(const std::string &path);

// Writes to "<path>.tmp", flushes, keeps the previous version as "<path>.bak" and renames the
// temporary file over the target, so a crash mid-write never leaves a truncated file behind.
bool WriteFileAtomic(
    const std::string &path, const void *data, size_t size, bool keep_backup = true
);
bool WriteFileAtomic(const std::string &path, const std::string &text);
bool WriteFileAtomic(
    const std::string &path, const std::vector<uint8_t> &bytes, bool keep_backup = true
);

bool EnsureDirectory(const std::string &path);
bool FileExists(const std::string &path);

// Lowercase, filesystem safe name (letters, digits, '-', '_'); never empty.
std::string SanitizeFileName(const std::string &name);
std::string CurrentIsoTimestamp();
std::string MakeUniqueId(const std::string &prefix);
std::string JoinPath(const std::string &a, const std::string &b);

// Runs a JSON reading function and turns nlohmann type errors (a field holding the wrong kind of
// value) into the fallback result. Builds without exception support (the WebAssembly build) call
// the function directly.
template <typename Function, typename Fallback>
auto GuardJsonRead(Function &&function, Fallback &&fallback) -> decltype(function())
{
#if defined(__cpp_exceptions)
    try
    {
        return function();
    }
    catch (const std::exception &)
    {
        return fallback();
    }
#else
    (void)fallback;
    return function();
#endif
}
} // namespace myvoice
