#pragma once
#include "pkg_body_writer.h"
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::special {

struct ThemeSpecialEntryOptions {
    std::string content_id;
    std::string passcode;
    std::vector<std::uint8_t> entitlement_key; // empty or exactly 16 bytes
};

// Returns the six special system-theme entries as PLAINTEXT payloads.
// The existing metadata-aware body encryption pipeline must encrypt IDs
// IMAGE_KEY (0x20), LICENSE_DAT (0x400), and LICENSE_INFO (0x401).
// GENERAL_DIGESTS is a zero placeholder; the candidate digest finalizer must
// populate it after the body and metadata layout have been written.
std::vector<themepkg::pkgformat::PkgBodyPayload>
assemble_theme_special_entry_payloads(const ThemeSpecialEntryOptions& options);

} // namespace themepkg::special
