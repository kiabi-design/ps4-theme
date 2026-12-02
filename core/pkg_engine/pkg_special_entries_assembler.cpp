#include "pkg_special_entries_assembler.h"
#include "pkg_special_entry_generator.h"
#include "pkg_license_dat_generator.h"
#include "pkg_license_info_generator.h"
#include "pkg_psreserved_dat_generator.h"
#include "pkg_container_writer.h"

#include <array>
#include <stdexcept>
#include <utility>

namespace themepkg::special {
namespace {
using themepkg::pkgformat::PkgBodyPayload;
void require_size(const std::vector<std::uint8_t>& bytes, std::size_t expected,
                  const char* label) {
    if (bytes.size() != expected)
        throw std::runtime_error(std::string(label) + " generator returned an invalid size.");
}
}

std::vector<PkgBodyPayload> assemble_theme_special_entry_payloads(
        const ThemeSpecialEntryOptions& options) {
    if (options.content_id.size() != 36)
        throw std::invalid_argument("Content ID must contain exactly 36 characters.");
    if (options.passcode.size() != 32)
        throw std::invalid_argument("PKG passcode must contain exactly 32 characters.");
    if (!options.entitlement_key.empty() && options.entitlement_key.size() != 16)
        throw std::invalid_argument("Entitlement key must be empty or exactly 16 bytes.");

    const auto keys_image = generate_entry_keys_and_image_key(
        options.content_id, options.passcode);
    std::vector<std::uint8_t> keys(keys_image.entry_keys.begin(), keys_image.entry_keys.end());
    std::vector<std::uint8_t> image(keys_image.image_key.begin(), keys_image.image_key.end());
    auto license_dat = generate_theme_license_dat(options.content_id, options.entitlement_key);
    auto license_info = generate_theme_license_info(options.content_id, options.entitlement_key);
    auto reserved = generate_psreserved_dat();
    std::vector<std::uint8_t> general_digests(0x180u, 0u);

    require_size(keys, 0x800u, "ENTRY_KEYS");
    require_size(image, 0x100u, "IMAGE_KEY");
    require_size(general_digests, 0x180u, "GENERAL_DIGESTS");
    require_size(license_dat, 0x400u, "LICENSE_DAT");
    require_size(license_info, 0x200u, "LICENSE_INFO");
    require_size(reserved, 0x2000u, "PSRESERVED_DAT");
    std::string reserved_error;
    if (!validate_psreserved_dat(reserved, &reserved_error))
        throw std::runtime_error("Generated PSRESERVED_DAT failed validation: " + reserved_error);

    // IDs and ordering follow the LibOrbisPkg system-theme metadata profile.
    // Payload bytes are plaintext here; encryption happens exactly once in the
    // existing write_theme_pkg_body_with_encryption() path.
    std::vector<PkgBodyPayload> result;
    result.reserve(6);
    result.push_back({themepkg::pkgformat::kEntryKeys, std::move(keys)});
    result.push_back({themepkg::pkgformat::kEntryImageKey, std::move(image)});
    result.push_back({themepkg::pkgformat::kEntryGeneralDigests, std::move(general_digests)});
    result.push_back({themepkg::pkgformat::kEntryLicenseDat, std::move(license_dat)});
    result.push_back({themepkg::pkgformat::kEntryLicenseInfo, std::move(license_info)});
    result.push_back({themepkg::pkgformat::kEntryPsReservedDat, std::move(reserved)});
    return result;
}

} // namespace themepkg::special
