#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::special {

// PS4 AC/system-theme PSRESERVED_DAT: exactly 0x2000 zero bytes.
// This is a structural payload generator, not a license/signature generator.
std::vector<std::uint8_t> generate_psreserved_dat();

// Returns true only for the exact reference-compatible 0x2000-byte zero image.
bool validate_psreserved_dat(const std::vector<std::uint8_t>& bytes,
                             std::string* error = nullptr);

} // namespace themepkg::special
