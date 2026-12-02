#ifndef PS4_THEME_STUDIO_PKG_ENTRY_ENCRYPTION_H
#define PS4_THEME_STUDIO_PKG_ENTRY_ENCRYPTION_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ps4theme::pkg {

struct EntryMetaForEncryption {
    std::uint32_t id = 0;
    std::uint32_t name_table_offset = 0;
    std::uint32_t flags1 = 0;
    std::uint32_t flags2 = 0;
    std::uint32_t data_offset = 0;
    std::uint32_t data_size = 0;
};

// Serializes the exact 32-byte big-endian LibOrbisPkg MetaEntry record.
std::vector<std::uint8_t> serialize_entry_meta(const EntryMetaForEncryption& meta);

// LibOrbisPkg 0.5-compatible entry transform. Input length must be a multiple
// of 16 bytes; no padding is added. The metadata encrypted flag/key index are
// validated before any transform is performed.
std::vector<std::uint8_t> encrypt_pkg_entry(
    const std::vector<std::uint8_t>& plaintext,
    const EntryMetaForEncryption& meta,
    const std::string& content_id,
    const std::string& passcode);

std::vector<std::uint8_t> decrypt_pkg_entry(
    const std::vector<std::uint8_t>& ciphertext,
    const EntryMetaForEncryption& meta,
    const std::string& content_id,
    const std::string& passcode);

} // namespace ps4theme::pkg
#endif
