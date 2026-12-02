#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg {
namespace pkgformat {

constexpr uint32_t kEntryDigests = 0x00000001u;
constexpr uint32_t kEntryKeys = 0x00000010u;
constexpr uint32_t kEntryImageKey = 0x00000020u;
constexpr uint32_t kEntryGeneralDigests = 0x00000080u;
constexpr uint32_t kEntryMetas = 0x00000100u;
constexpr uint32_t kEntryNames = 0x00000200u;
constexpr uint32_t kEntryLicenseDat = 0x00000400u;
constexpr uint32_t kEntryLicenseInfo = 0x00000401u;
constexpr uint32_t kEntryPsReservedDat = 0x00000409u;
constexpr uint32_t kEntryParamSfo = 0x00001000u;
constexpr uint32_t kEntryPic1Png = 0x00001006u;
constexpr uint32_t kEntryIcon0Png = 0x00001200u;

constexpr uint32_t kThemeContentTypeAc = 0x1Bu;
constexpr uint32_t kThemeContentFlags = 0x0A000000u;
constexpr uint32_t kThemeDrmTypePs4 = 0x0Fu;
constexpr uint32_t kThemeIroTagSystemTheme = 2u;
constexpr uint64_t kPfsFlagsTheme = 0x80000000000003CCull;
constexpr uint64_t kDefaultBodyOffset = 0x2000ull;
constexpr uint64_t kDefaultDataAlignment = 0x10ull;
constexpr uint64_t kDefaultBodyAlignment = 0x80000ull;
constexpr size_t kPkgHeaderPrefixSize = 0x5A0u;
constexpr size_t kPkgMetaRecordSize = 0x20u;

struct PkgEntryInput {
    uint32_t id = 0;
    std::string name; // Empty for internal entries without a filename.
    uint32_t flags1 = 0;
    uint32_t flags2 = 0;
    uint64_t data_size = 0;
};

struct PkgLayoutConfig {
    std::string content_id;
    uint64_t pfs_image_size = 0;
    uint64_t body_offset = kDefaultBodyOffset;
    uint64_t data_alignment = kDefaultDataAlignment;
    uint64_t body_alignment = kDefaultBodyAlignment;
};

struct PkgMetaRecord {
    uint32_t id = 0;
    uint32_t name_table_offset = 0;
    uint32_t flags1 = 0;
    uint32_t flags2 = 0;
    uint32_t data_offset = 0;
    uint32_t data_size = 0;
};

struct PkgLayoutPlan {
    std::vector<PkgMetaRecord> records; // Sorted by entry ID, as in LibOrbisPkg.
    std::vector<uint8_t> meta_table_bytes;
    std::vector<uint8_t> name_table_bytes;
    std::vector<uint8_t> header_prefix; // 0x5A0-byte structural template; not finalized/signed.
    uint64_t body_offset = 0;
    uint64_t body_size = 0;
    uint64_t pfs_image_offset = 0;
    uint64_t pfs_image_size = 0;
    uint64_t package_size = 0;
    uint32_t meta_table_offset = 0;
    uint32_t main_entry_data_size = 0;
};

// Plans the system-theme PKG's body-entry layout and serializes the metadata
// table, filename table, and structural header prefix. It does not write entry
// payloads, digest values, encryption, header digest, or RSA signature.
PkgLayoutPlan build_theme_pkg_layout(const PkgLayoutConfig& config,
                                     const std::vector<PkgEntryInput>& physical_order);

// Builds the 12-entry metadata fixture using sizes/flags measured from the
// installed-and-tested Metal Sonic theme reference PKG.
std::vector<PkgEntryInput> make_theme_layout_reference_fixture();

} // namespace pkgformat
} // namespace themepkg
