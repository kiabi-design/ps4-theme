#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::special {

// Serializes LibOrbisPkg 0.5 LICENSE_INFO for PS4 AC/system-theme packages.
// entitlement_key may be empty (all-zero 16-byte entitlement) or exactly 16 bytes.
// The returned value is the 0x200-byte plaintext payload; PKG entry encryption
// remains the responsibility of the existing metadata-bound body writer.
std::vector<std::uint8_t> generate_theme_license_info(
    const std::string& content_id,
    const std::vector<std::uint8_t>& entitlement_key = {});

} // namespace themepkg::special
