#include "pkg_psreserved_dat_generator.h"

#include <algorithm>

namespace themepkg::special {
namespace {
constexpr std::size_t kPsReservedBytes = 0x2000;
}

std::vector<std::uint8_t> generate_psreserved_dat() {
    return std::vector<std::uint8_t>(kPsReservedBytes, 0);
}

bool validate_psreserved_dat(const std::vector<std::uint8_t>& bytes,
                             std::string* error) {
    if (bytes.size() != kPsReservedBytes) {
        if (error) *error = "PSRESERVED_DAT must be exactly 0x2000 bytes";
        return false;
    }
    if (!std::all_of(bytes.begin(), bytes.end(),
                     [](std::uint8_t value) { return value == 0; })) {
        if (error) *error = "PSRESERVED_DAT must contain only zero bytes";
        return false;
    }
    if (error) error->clear();
    return true;
}

} // namespace themepkg::special
