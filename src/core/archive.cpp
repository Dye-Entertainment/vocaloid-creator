#include "core/archive.h"
#include "core/file_utils.h"

#include <algorithm>
#include <array>
#include <filesystem>

namespace fs = std::filesystem;

namespace myvoice
{
namespace
{
void PutU16(std::vector<uint8_t> &out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

void PutU32(std::vector<uint8_t> &out, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
    {
        out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
    }
}

uint16_t GetU16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t GetU32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

// Fixed DOS timestamp (2024-01-01 00:00) keeps exports reproducible.
constexpr uint16_t DOS_TIME = 0;
constexpr uint16_t DOS_DATE = ((2024 - 1980) << 9) | (1 << 5) | 1;
} // namespace

uint32_t Crc32(const uint8_t *data, size_t size)
{
    static const std::array<uint32_t, 256> table = []
    {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
            {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i)
    {
        crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

std::vector<uint8_t> WriteZip(const std::vector<ArchiveEntry> &entries)
{
    std::vector<uint8_t> out;
    std::vector<uint8_t> central;
    for (const auto &entry : entries)
    {
        const uint32_t offset = static_cast<uint32_t>(out.size());
        const uint32_t crc = Crc32(entry.data.data(), entry.data.size());
        const uint32_t size = static_cast<uint32_t>(entry.data.size());
        PutU32(out, 0x04034b50);
        PutU16(out, 20);
        PutU16(out, 0x0800); // UTF-8 names
        PutU16(out, 0);
        PutU16(out, DOS_TIME);
        PutU16(out, DOS_DATE);
        PutU32(out, crc);
        PutU32(out, size);
        PutU32(out, size);
        PutU16(out, static_cast<uint16_t>(entry.path.size()));
        PutU16(out, 0);
        out.insert(out.end(), entry.path.begin(), entry.path.end());
        out.insert(out.end(), entry.data.begin(), entry.data.end());

        PutU32(central, 0x02014b50);
        PutU16(central, 20);
        PutU16(central, 20);
        PutU16(central, 0x0800);
        PutU16(central, 0);
        PutU16(central, DOS_TIME);
        PutU16(central, DOS_DATE);
        PutU32(central, crc);
        PutU32(central, size);
        PutU32(central, size);
        PutU16(central, static_cast<uint16_t>(entry.path.size()));
        PutU16(central, 0);
        PutU16(central, 0);
        PutU16(central, 0);
        PutU16(central, 0);
        PutU32(central, 0);
        PutU32(central, offset);
        central.insert(central.end(), entry.path.begin(), entry.path.end());
    }
    const uint32_t central_offset = static_cast<uint32_t>(out.size());
    out.insert(out.end(), central.begin(), central.end());
    PutU32(out, 0x06054b50);
    PutU16(out, 0);
    PutU16(out, 0);
    PutU16(out, static_cast<uint16_t>(entries.size()));
    PutU16(out, static_cast<uint16_t>(entries.size()));
    PutU32(out, static_cast<uint32_t>(central.size()));
    PutU32(out, central_offset);
    PutU16(out, 0);
    return out;
}

std::optional<std::vector<ArchiveEntry>> ReadZip(const std::vector<uint8_t> &bytes, std::string *error)
{
    auto fail = [error](const std::string &message) -> std::optional<std::vector<ArchiveEntry>>
    {
        if (error)
        {
            *error = message;
        }
        return std::nullopt;
    };
    if (bytes.size() < 22)
    {
        return fail("file is too small to be a ZIP archive");
    }
    size_t eocd = std::string::npos;
    const size_t search_start = bytes.size() >= 22 + 65535 ? bytes.size() - 22 - 65535 : 0;
    for (size_t i = bytes.size() - 22 + 1; i-- > search_start;)
    {
        if (GetU32(&bytes[i]) == 0x06054b50)
        {
            eocd = i;
            break;
        }
    }
    if (eocd == std::string::npos)
    {
        return fail("not a ZIP archive (no end of central directory)");
    }
    const uint16_t count = GetU16(&bytes[eocd + 10]);
    size_t pos = GetU32(&bytes[eocd + 16]);
    std::vector<ArchiveEntry> entries;
    for (uint16_t i = 0; i < count; ++i)
    {
        if (pos + 46 > bytes.size() || GetU32(&bytes[pos]) != 0x02014b50)
        {
            return fail("corrupt central directory");
        }
        const uint16_t method = GetU16(&bytes[pos + 10]);
        const uint32_t crc = GetU32(&bytes[pos + 16]);
        const uint32_t compressed = GetU32(&bytes[pos + 20]);
        const uint32_t uncompressed = GetU32(&bytes[pos + 24]);
        const uint16_t name_length = GetU16(&bytes[pos + 28]);
        const uint16_t extra_length = GetU16(&bytes[pos + 30]);
        const uint16_t comment_length = GetU16(&bytes[pos + 32]);
        const uint32_t local_offset = GetU32(&bytes[pos + 42]);
        if (pos + 46 + name_length > bytes.size())
        {
            return fail("corrupt central directory entry");
        }
        std::string name(bytes.begin() + pos + 46, bytes.begin() + pos + 46 + name_length);
        pos += 46 + name_length + extra_length + comment_length;
        if (!name.empty() && name.back() == '/')
        {
            continue;
        }
        if (method != 0)
        {
            return fail("'" + name + "' is compressed; MyVoice archives use uncompressed (stored) ZIP entries");
        }
        if (local_offset + 30 > bytes.size() || GetU32(&bytes[local_offset]) != 0x04034b50)
        {
            return fail("corrupt local header for '" + name + "'");
        }
        const size_t data_start = local_offset + 30 + GetU16(&bytes[local_offset + 26]) + GetU16(&bytes[local_offset + 28]);
        if (compressed != uncompressed || data_start + compressed > bytes.size())
        {
            return fail("truncated entry '" + name + "'");
        }
        ArchiveEntry entry;
        entry.path = name;
        entry.data.assign(bytes.begin() + data_start, bytes.begin() + data_start + compressed);
        if (Crc32(entry.data.data(), entry.data.size()) != crc)
        {
            return fail("checksum mismatch in '" + name + "'");
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

bool AddDirectoryToArchive(const std::string &directory, const std::string &prefix, std::vector<ArchiveEntry> &entries)
{
    std::error_code ec;
    if (!fs::is_directory(directory, ec))
    {
        return false;
    }
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(directory, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
    {
        if (it->is_regular_file())
        {
            const auto extension = it->path().extension().string();
            if (extension == ".tmp" || extension == ".bak")
            {
                continue;
            }
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto &file : files)
    {
        auto data = ReadBinaryFile(file.string());
        if (!data)
        {
            return false;
        }
        const std::string relative = fs::relative(file, directory, ec).generic_string();
        entries.push_back({prefix.empty() ? relative : prefix + "/" + relative, std::move(*data)});
    }
    return true;
}

bool ExtractArchive(const std::vector<ArchiveEntry> &entries, const std::string &destination, std::string *error)
{
    for (const auto &entry : entries)
    {
        const fs::path relative(entry.path);
        bool unsafe = relative.is_absolute() || entry.path.find('\\') != std::string::npos;
        for (const auto &part : relative)
        {
            unsafe |= part == "..";
        }
        if (unsafe)
        {
            if (error)
            {
                *error = "unsafe path in archive: " + entry.path;
            }
            return false;
        }
        const fs::path target = fs::path(destination) / relative;
        if (!WriteFileAtomic(target.string(), entry.data, false))
        {
            if (error)
            {
                *error = "cannot write " + target.string();
            }
            return false;
        }
    }
    return true;
}
} // namespace myvoice
