#include "core/file_utils.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

namespace fs = std::filesystem;

namespace myvoice
{
std::optional<std::vector<uint8_t>> ReadBinaryFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return std::nullopt;
    }
    file.seekg(0, std::ios::end);
    const auto size = file.tellg();
    if (size < 0)
    {
        return std::nullopt;
    }
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (size > 0 && !file.read(reinterpret_cast<char *>(bytes.data()), size))
    {
        return std::nullopt;
    }
    return bytes;
}

std::optional<std::string> ReadTextFile(const std::string &path)
{
    auto bytes = ReadBinaryFile(path);
    if (!bytes)
    {
        return std::nullopt;
    }
    return std::string(bytes->begin(), bytes->end());
}

bool WriteFileAtomic(const std::string &path, const void *data, size_t size, bool keep_backup)
{
    std::error_code ec;
    const fs::path target(path);
    if (target.has_parent_path())
    {
        fs::create_directories(target.parent_path(), ec);
    }
    const std::string temp_path = path + ".tmp";
    {
        FILE *file = std::fopen(temp_path.c_str(), "wb");
        if (!file)
        {
            return false;
        }
        const size_t written = size > 0 ? std::fwrite(data, 1, size, file) : 0;
        const bool flushed = std::fflush(file) == 0;
        std::fclose(file);
        if (written != size || !flushed)
        {
            fs::remove(temp_path, ec);
            return false;
        }
    }
    if (keep_backup && fs::exists(target, ec))
    {
        fs::copy_file(target, path + ".bak", fs::copy_options::overwrite_existing, ec);
    }
    fs::rename(temp_path, target, ec);
    if (ec)
    {
        // rename over an existing file can fail on some filesystems; fall back to remove+rename.
        std::error_code remove_ec;
        fs::remove(target, remove_ec);
        ec.clear();
        fs::rename(temp_path, target, ec);
    }
    return !ec;
}

bool WriteFileAtomic(const std::string &path, const std::string &text)
{
    return WriteFileAtomic(path, text.data(), text.size());
}

bool WriteFileAtomic(const std::string &path, const std::vector<uint8_t> &bytes, bool keep_backup)
{
    return WriteFileAtomic(path, bytes.data(), bytes.size(), keep_backup);
}

bool EnsureDirectory(const std::string &path)
{
    std::error_code ec;
    fs::create_directories(path, ec);
    return fs::is_directory(path, ec);
}

bool FileExists(const std::string &path)
{
    std::error_code ec;
    return fs::exists(path, ec);
}

std::string SanitizeFileName(const std::string &name)
{
    std::string result;
    for (const char c : name)
    {
        const unsigned char u = static_cast<unsigned char>(c);
        if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || c == '-' || c == '_')
        {
            result.push_back(c);
        }
        else if (u >= 'A' && u <= 'Z')
        {
            result.push_back(static_cast<char>(u - 'A' + 'a'));
        }
        else if (c == ' ' || c == '.')
        {
            if (!result.empty() && result.back() != '_')
            {
                result.push_back('_');
            }
        }
    }
    while (!result.empty() && result.back() == '_')
    {
        result.pop_back();
    }
    return result.empty() ? std::string("untitled") : result;
}

std::string CurrentIsoTimestamp()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
#if defined(_WIN32)
    gmtime_s(&tm_utc, &t);
#else
    gmtime_r(&t, &tm_utc);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
    return buffer;
}

std::string MakeUniqueId(const std::string &prefix)
{
    static std::atomic<uint32_t> counter{0};
    static std::mt19937 rng(static_cast<uint32_t>(
        std::chrono::steady_clock::now().time_since_epoch().count() & 0xffffffffu
    ));
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()
    )
                        .count();
    std::ostringstream out;
    out << prefix << std::hex << ms << "_" << (rng() & 0xffffu) << "_" << counter++;
    return out.str();
}

std::string JoinPath(const std::string &a, const std::string &b)
{
    if (a.empty())
    {
        return b;
    }
    if (a.back() == '/')
    {
        return a + b;
    }
    return a + "/" + b;
}
} // namespace myvoice
