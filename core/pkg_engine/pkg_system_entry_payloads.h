#pragma once

#include "pkg_body_writer.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

struct ThemeSystemEntryPayloadReport {
    bool valid = false;
    std::vector<PkgBodyPayload> payloads;
    std::uint64_t total_bytes = 0;
    std::string source_directory;
    std::string error;
};

// Q23: load the five non-generated system-entry plaintext payloads from
// GP4/system_entries. The existing body-encryption stage applies encryption
// according to each entry's PKG metadata. No key/license bytes are fabricated.
// Expected files and exact sizes:
//   entry_keys.bin  0x800; image_key.bin 0x100; license.dat 0x400;
//   license.info    0x200; psreserved.dat 0x2000.
ThemeSystemEntryPayloadReport load_theme_system_entry_payloads(
    const std::string& theme_root);

} // namespace themepkg::pkgformat
