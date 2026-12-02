#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::special {

// Generates a 0x400-byte LibOrbisPkg-compatible AC/system-theme LICENSE_DAT.
// Uses the public LibOrbisPkg debug RIF keyset and its debug AES key; this is
// deterministic fPKG/debug data, NOT a Sony retail license or retail signature.
// entitlement_key may be empty (zero-filled) or exactly 16 bytes.
std::vector<std::uint8_t> generate_theme_license_dat(
    const std::string& content_id,
    const std::vector<std::uint8_t>& entitlement_key = {});

} // namespace themepkg::special
