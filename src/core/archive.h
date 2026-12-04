#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace myvoice
{
struct ArchiveEntry
{
    std::string path; // forward slashes, relative
    std::vector<uint8_t> data;
};

// Minimal ZIP (PKWARE APPNOTE) support using the "stored" method only. Any unzip tool can open
// the archives MyVoice writes; reading supports stored entries (and rejects deflated ones with a
// clear error) which is what MyVoice itself produces.
std::vector<uint8_t> WriteZip(const std::vector<ArchiveEntry> &entries);
std::optional<std::vector<ArchiveEntry>> ReadZip(const std::vector<uint8_t> &bytes, std::string *error);

uint32_t Crc32(const uint8_t *data, size_t size);

// Adds every regular file below directory (recursively) with the given archive prefix.
// Files ending in .tmp or .bak are skipped.
bool AddDirectoryToArchive(
    const std::string &directory, const std::string &prefix, std::vector<ArchiveEntry> &entries
);
// Extracts entries below destination; rejects absolute paths and "..".
bool ExtractArchive(
    const std::vector<ArchiveEntry> &entries, const std::string &destination, std::string *error
);
} // namespace myvoice
