#include "pkg_license_info_generator.h"

#include <algorithm>
#include <stdexcept>

namespace themepkg::special {
namespace {
constexpr std::size_t kLicenseInfoSize = 0x200;
constexpr std::uint32_t kContentTypeAc = 0x1Bu;

void put_be32(std::uint8_t* out, std::uint32_t value) {
    out[0] = static_cast<std::uint8_t>(value >> 24);
    out[1] = static_cast<std::uint8_t>(value >> 16);
    out[2] = static_cast<std::uint8_t>(value >> 8);
    out[3] = static_cast<std::uint8_t>(value);
}
} // namespace

std::vector<std::uint8_t> generate_theme_license_info(
    const std::string& content_id,
    const std::vector<std::uint8_t>& entitlement_key) {
    if (content_id.size() != 36)
        throw std::invalid_argument("PS4 Content ID must contain exactly 36 ASCII characters");
    for (unsigned char ch : content_id) {
        if (ch < 0x20 || ch > 0x7E)
            throw std::invalid_argument("PS4 Content ID must contain printable ASCII characters");
    }
    if (!entitlement_key.empty() && entitlement_key.size() != 16)
        throw std::invalid_argument("Entitlement key must be empty or exactly 16 bytes");

    std::vector<std::uint8_t> out(kLicenseInfoSize, 0);
    std::copy(content_id.begin(), content_id.end(), out.begin());
    // [0x24..0x2F] remains the 12-byte NUL padding.
    if (!entitlement_key.empty())
        std::copy(entitlement_key.begin(), entitlement_key.end(), out.begin() + 0x30);

    // LibOrbisPkg LicenseInfoWriter fields, all big-endian:
    // Unknown_40=0 for AC, ContentType=AC(0x1B), Unknown_48=0, Unknown_4C=1.
    put_be32(out.data() + 0x40, 0);
    put_be32(out.data() + 0x44, kContentTypeAc);
    put_be32(out.data() + 0x48, 0);
    put_be32(out.data() + 0x4C, 1);
    return out;
}

} // namespace themepkg::special
