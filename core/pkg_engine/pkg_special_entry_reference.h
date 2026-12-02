#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {
struct SpecialEntryDumpRecord {
    std::uint32_t id = 0;
    std::uint32_t flags1 = 0;
    std::uint32_t flags2 = 0;
    std::uint32_t data_offset = 0;
    std::uint32_t data_size = 0;
    bool decrypted = false;
    std::string name;
    std::string ciphertext_sha256;
    std::string plaintext_sha256;
};
struct SpecialEntryDumpReport {
    bool success = false;
    std::string content_id;
    std::vector<SpecialEntryDumpRecord> entries;
    std::string error;
};
// Extracts the six non-generated system-theme special entries from a reference
// PKG. Encrypted entries are decrypted with the supplied 32-byte passcode.
// Both on-disk and plaintext bytes are written for independent comparison.
SpecialEntryDumpReport dump_theme_special_entries(
    const std::string& pkg_path, const std::string& output_directory,
    const std::string& passcode = "00000000000000000000000000000000");
}
