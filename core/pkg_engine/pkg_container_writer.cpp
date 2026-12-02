#include "pkg_container_writer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace themepkg {
namespace pkgformat {
namespace {

void put_u16_be(std::vector<uint8_t>& out, size_t at, uint16_t value) {
    if (at > out.size() || out.size() - at < 2) throw std::runtime_error("PKG header write overflow (u16).");
    out[at] = static_cast<uint8_t>(value >> 8);
    out[at + 1] = static_cast<uint8_t>(value);
}

void put_u32_be(std::vector<uint8_t>& out, size_t at, uint32_t value) {
    if (at > out.size() || out.size() - at < 4) throw std::runtime_error("PKG write overflow (u32).");
    out[at] = static_cast<uint8_t>(value >> 24);
    out[at + 1] = static_cast<uint8_t>(value >> 16);
    out[at + 2] = static_cast<uint8_t>(value >> 8);
    out[at + 3] = static_cast<uint8_t>(value);
}

void put_u64_be(std::vector<uint8_t>& out, size_t at, uint64_t value) {
    if (at > out.size() || out.size() - at < 8) throw std::runtime_error("PKG write overflow (u64).");
    for (size_t i = 0; i < 8; ++i) {
        out[at + i] = static_cast<uint8_t>(value >> (56u - static_cast<unsigned>(i * 8u)));
    }
}

uint64_t align_up(uint64_t value, uint64_t alignment) {
    if (alignment == 0 || (alignment & (alignment - 1)) != 0)
        throw std::runtime_error("PKG alignment must be a non-zero power of two.");
    const uint64_t mask = alignment - 1;
    if (value > std::numeric_limits<uint64_t>::max() - mask)
        throw std::runtime_error("PKG layout integer overflow during alignment.");
    return (value + mask) & ~mask;
}

bool is_ascii_filename(const std::string& name) {
    if (name.empty() || name.size() > 255 || name == "." || name == "..") return false;
    for (unsigned char c : name) {
        if (c < 0x21 || c > 0x7e || c == '/' || c == '\\' || c == ':') return false;
    }
    return true;
}

std::string ascii_lower(std::string value) {
    for (char& c : value) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc >= 'A' && uc <= 'Z') c = static_cast<char>(uc - 'A' + 'a');
    }
    return value;
}

void append_name(std::vector<uint8_t>& table, const std::string& name) {
    table.insert(table.end(), name.begin(), name.end());
    table.push_back(0);
}

std::map<uint32_t, PkgEntryInput> required_entries_by_id(
        const std::vector<PkgEntryInput>& entries) {
    std::map<uint32_t, PkgEntryInput> by_id;
    for (const auto& entry : entries) {
        if (!by_id.emplace(entry.id, entry).second)
            throw std::runtime_error("PKG contains duplicate entry ID " + std::to_string(entry.id) + ".");
    }
    return by_id;
}

void validate_content_id(const std::string& content_id) {
    if (content_id.size() != 36)
        throw std::runtime_error("Theme PKG Content ID must contain exactly 36 ASCII characters.");
    for (unsigned char c : content_id) {
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '_' && c != '-')
            throw std::runtime_error("Theme PKG Content ID contains an invalid character.");
    }
    if (content_id[6] != '-' || content_id[16] != '_' || content_id[19] != '-')
        throw std::runtime_error("Theme PKG Content ID separators are invalid.");
}

void validate_theme_entries(const std::vector<PkgEntryInput>& entries,
                            const std::map<uint32_t, PkgEntryInput>& by_id) {
    const std::array<uint32_t, 12> required = {{
        kEntryDigests, kEntryKeys, kEntryImageKey, kEntryGeneralDigests,
        kEntryMetas, kEntryNames, kEntryLicenseDat, kEntryLicenseInfo,
        kEntryPsReservedDat, kEntryParamSfo, kEntryPic1Png, kEntryIcon0Png
    }};
    for (uint32_t id : required) {
        if (by_id.find(id) == by_id.end())
            throw std::runtime_error("Missing required system-theme PKG entry ID " + std::to_string(id) + ".");
    }

    const auto require_size = [&](uint32_t id, uint64_t expected, const char* label) {
        if (by_id.at(id).data_size != expected)
            throw std::runtime_error(std::string(label) + " has an unexpected fixed data size.");
    };
    require_size(kEntryKeys, 0x800u, "ENTRY_KEYS");
    require_size(kEntryImageKey, 0x100u, "IMAGE_KEY");
    require_size(kEntryGeneralDigests, 0x180u, "GENERAL_DIGESTS");
    require_size(kEntryLicenseDat, 0x400u, "LICENSE_DAT");
    require_size(kEntryLicenseInfo, 0x200u, "LICENSE_INFO");
    require_size(kEntryPsReservedDat, 0x2000u, "PSRESERVED_DAT");

    struct CoreFlags { uint32_t id; uint32_t flags1; uint32_t flags2; };
    const std::array<CoreFlags, 9> core_flags = {{
        {kEntryDigests, 0x40000000u, 0x00000000u},
        {kEntryKeys, 0x60000000u, 0x00000000u},
        {kEntryImageKey, 0xE0000000u, 0x00003000u},
        {kEntryGeneralDigests, 0x60000000u, 0x00000000u},
        {kEntryMetas, 0x60000000u, 0x00000000u},
        {kEntryNames, 0x40000000u, 0x00000000u},
        {kEntryLicenseDat, 0x80000000u, 0x00003000u},
        {kEntryLicenseInfo, 0x80000000u, 0x00002000u},
        {kEntryPsReservedDat, 0x00000000u, 0x00000000u}
    }};
    for (const auto& expected : core_flags) {
        const auto& actual = by_id.at(expected.id);
        if (actual.flags1 != expected.flags1 || actual.flags2 != expected.flags2)
            throw std::runtime_error("PKG core entry flags do not match the system-theme reference profile.");
    }

    if (by_id.at(kEntryDigests).name.size() != 0 ||
        by_id.at(kEntryMetas).name.size() != 0 ||
        by_id.at(kEntryNames).name.size() != 0)
        throw std::runtime_error("Internal PKG tables must not have filename-table names.");

    if (by_id.at(kEntryParamSfo).name != "param.sfo")
        throw std::runtime_error("PARAM_SFO entry must use filename param.sfo.");
    if (by_id.at(kEntryPic1Png).name != "pic1.png")
        throw std::runtime_error("PIC1_PNG entry must use filename pic1.png.");
    if (by_id.at(kEntryIcon0Png).name != "icon0.png")
        throw std::runtime_error("ICON0_PNG entry must use filename icon0.png.");
    if (by_id.at(kEntryParamSfo).data_size == 0 || by_id.at(kEntryPic1Png).data_size == 0 ||
        by_id.at(kEntryIcon0Png).data_size == 0)
        throw std::runtime_error("PARAM_SFO, PIC1_PNG, and ICON0_PNG cannot be empty.");

    std::set<std::string> names;
    for (const auto& entry : entries) {
        if (entry.name.empty()) continue;
        if (!is_ascii_filename(entry.name))
            throw std::runtime_error("Invalid or unsafe PKG entry filename: " + entry.name);
        if (!names.insert(entry.name).second)
            throw std::runtime_error("Duplicate PKG entry filename: " + entry.name);
        if (entry.data_size > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("PKG entry exceeds the 32-bit metadata size limit.");
    }
}

std::vector<uint8_t> serialize_meta_table(const std::vector<PkgMetaRecord>& records) {
    if (records.size() > std::numeric_limits<size_t>::max() / kPkgMetaRecordSize)
        throw std::runtime_error("PKG metadata table size overflow.");
    std::vector<uint8_t> out(records.size() * kPkgMetaRecordSize, 0);
    for (size_t i = 0; i < records.size(); ++i) {
        const size_t at = i * kPkgMetaRecordSize;
        const auto& record = records[i];
        put_u32_be(out, at, record.id);
        put_u32_be(out, at + 4, record.name_table_offset);
        put_u32_be(out, at + 8, record.flags1);
        put_u32_be(out, at + 12, record.flags2);
        put_u32_be(out, at + 16, record.data_offset);
        put_u32_be(out, at + 20, record.data_size);
        // The final eight bytes are reserved and remain zero.
    }
    return out;
}

std::vector<uint8_t> serialize_header_prefix(const PkgLayoutConfig& config,
                                             const PkgLayoutPlan& plan,
                                             uint32_t entry_count) {
    if (entry_count > std::numeric_limits<uint16_t>::max())
        throw std::runtime_error("PKG entry count exceeds the header's 16-bit mirror field.");

    std::vector<uint8_t> out(kPkgHeaderPrefixSize, 0);
    out[0] = 0x7f; out[1] = 'C'; out[2] = 'N'; out[3] = 'T';
    put_u32_be(out, 0x04, 0x00000001u); // PKGFlags.Unknown as emitted by LibOrbisPkg for this profile.
    put_u32_be(out, 0x08, 0);
    put_u32_be(out, 0x0c, 0x0fu);
    put_u32_be(out, 0x10, entry_count);
    put_u16_be(out, 0x14, 6u);
    put_u16_be(out, 0x16, static_cast<uint16_t>(entry_count));
    put_u32_be(out, 0x18, plan.meta_table_offset);
    put_u32_be(out, 0x1c, plan.main_entry_data_size);
    put_u64_be(out, 0x20, plan.body_offset);
    put_u64_be(out, 0x28, plan.body_size);
    for (size_t i = 0; i < config.content_id.size(); ++i)
        out[0x40 + i] = static_cast<uint8_t>(config.content_id[i]);
    put_u32_be(out, 0x70, kThemeDrmTypePs4);
    put_u32_be(out, 0x74, kThemeContentTypeAc);
    put_u32_be(out, 0x78, kThemeContentFlags);
    put_u32_be(out, 0x7c, 0); // promote_size for AC theme PKGs.
    put_u32_be(out, 0x80, 0x20161020u);
    put_u32_be(out, 0x84, 0x01738551u);
    put_u32_be(out, 0x98, kThemeIroTagSystemTheme);
    put_u32_be(out, 0x9c, 1u);
    put_u32_be(out, 0x400, 1u);
    put_u32_be(out, 0x404, 1u);
    put_u64_be(out, 0x408, kPfsFlagsTheme);
    put_u64_be(out, 0x410, plan.pfs_image_offset);
    put_u64_be(out, 0x418, plan.pfs_image_size);
    put_u64_be(out, 0x420, 0);
    put_u64_be(out, 0x428, plan.package_size);
    put_u64_be(out, 0x430, plan.package_size);
    put_u32_be(out, 0x438, 0x10000u);
    put_u32_be(out, 0x43c, 0xD0000u);
    // PFS digests and all digest/signature fields remain zero until the later
    // digest + crypto stages have real payload bytes to hash/sign.
    return out;
}

} // namespace

PkgLayoutPlan build_theme_pkg_layout(const PkgLayoutConfig& config,
                                     const std::vector<PkgEntryInput>& physical_order) {
    validate_content_id(config.content_id);
    if (config.pfs_image_size == 0)
        throw std::runtime_error("PFS image size must be greater than zero for a theme PKG.");
    if (config.body_offset < 0x5A0u)
        throw std::runtime_error("PKG body offset is too small for a PS4 PKG header.");
    if (physical_order.size() < 12 || physical_order.size() > std::numeric_limits<uint16_t>::max())
        throw std::runtime_error("System-theme PKG must contain at least 12 and at most 65535 entries.");

    const auto by_id = required_entries_by_id(physical_order);
    validate_theme_entries(physical_order, by_id);

    PkgLayoutPlan plan;
    plan.body_offset = config.body_offset;
    plan.pfs_image_size = config.pfs_image_size;

    // Build a deterministic filename table. Offsets are relative to its first byte.
    std::vector<std::string> names;
    for (const auto& entry : physical_order) if (!entry.name.empty()) names.push_back(entry.name);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        const std::string al = ascii_lower(a), bl = ascii_lower(b);
        return al == bl ? a < b : al < bl;
    });
    std::vector<std::string> unique_names;
    unique_names.reserve(names.size());
    for (const auto& name : names) {
        if (unique_names.empty() || unique_names.back() != name) unique_names.push_back(name);
    }

    std::map<std::string, uint32_t> name_offsets;
    plan.name_table_bytes.push_back(0); // Empty name at offset zero.
    for (const auto& name : unique_names) {
        if (plan.name_table_bytes.size() > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("PKG filename table exceeds 32-bit offset capacity.");
        name_offsets[name] = static_cast<uint32_t>(plan.name_table_bytes.size());
        append_name(plan.name_table_bytes, name);
    }

    const uint64_t count = static_cast<uint64_t>(physical_order.size());
    const uint64_t generated_table_size = count * kPkgMetaRecordSize;
    if (generated_table_size > std::numeric_limits<uint32_t>::max())
        throw std::runtime_error("PKG metadata/digest table exceeds 32-bit size capacity.");

    uint64_t cursor = config.body_offset;
    std::map<uint32_t, PkgMetaRecord> records_by_id;
    uint64_t main_entry_data_size = 0;
    for (const auto& input : physical_order) {
        uint64_t data_size = input.data_size;
        if (input.id == kEntryDigests || input.id == kEntryMetas) {
            if (data_size != 0 && data_size != generated_table_size)
                throw std::runtime_error("DIGESTS/METAS size hint does not match the planned entry count.");
            data_size = generated_table_size;
        }
        if (input.id == kEntryNames) {
            if (data_size != 0 && data_size != plan.name_table_bytes.size())
                throw std::runtime_error("ENTRY_NAMES size hint does not match the generated name table.");
            data_size = plan.name_table_bytes.size();
        }
        if (data_size > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("PKG entry data size exceeds 32-bit metadata capacity.");
        cursor = align_up(cursor, config.data_alignment);
        if (cursor > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("PKG entry data offset exceeds 32-bit metadata capacity.");

        PkgMetaRecord record;
        record.id = input.id;
        record.name_table_offset = input.name.empty() ? 0u : name_offsets.at(input.name);
        record.flags1 = input.flags1;
        record.flags2 = input.flags2;
        record.data_offset = static_cast<uint32_t>(cursor);
        record.data_size = static_cast<uint32_t>(data_size);
        records_by_id.emplace(record.id, record);

        if (input.id == kEntryKeys || input.id == kEntryImageKey ||
            input.id == kEntryGeneralDigests || input.id == kEntryMetas ||
            input.id == kEntryDigests) {
            if (main_entry_data_size > std::numeric_limits<uint32_t>::max() - data_size)
                throw std::runtime_error("PKG main entry data size overflow.");
            main_entry_data_size += data_size;
        }
        if (cursor > std::numeric_limits<uint64_t>::max() - data_size)
            throw std::runtime_error("PKG body layout overflow.");
        cursor = align_up(cursor + data_size, config.data_alignment);
    }

    plan.body_size = align_up(cursor, config.body_alignment) - config.body_offset;
    if (config.body_offset > std::numeric_limits<uint64_t>::max() - plan.body_size)
        throw std::runtime_error("PKG PFS offset overflow.");
    plan.pfs_image_offset = config.body_offset + plan.body_size;
    if (plan.pfs_image_offset > std::numeric_limits<uint64_t>::max() - plan.pfs_image_size)
        throw std::runtime_error("PKG package size overflow.");
    plan.package_size = plan.pfs_image_offset + plan.pfs_image_size;
    if (main_entry_data_size > std::numeric_limits<uint32_t>::max())
        throw std::runtime_error("PKG main entry data size exceeds 32-bit header capacity.");
    plan.main_entry_data_size = static_cast<uint32_t>(main_entry_data_size);

    const auto meta_record = records_by_id.find(kEntryMetas);
    if (meta_record == records_by_id.end()) throw std::runtime_error("METAS entry unexpectedly missing.");
    plan.meta_table_offset = meta_record->second.data_offset;

    plan.records.reserve(records_by_id.size());
    for (const auto& item : records_by_id) plan.records.push_back(item.second);
    plan.meta_table_bytes = serialize_meta_table(plan.records);
    plan.header_prefix = serialize_header_prefix(config, plan, static_cast<uint32_t>(physical_order.size()));
    return plan;
}

std::vector<PkgEntryInput> make_theme_layout_reference_fixture() {
    return {
        {kEntryKeys, "", 0x60000000u, 0x00000000u, 0x800u},
        {kEntryImageKey, "", 0xE0000000u, 0x00003000u, 0x100u},
        {kEntryGeneralDigests, "", 0x60000000u, 0x00000000u, 0x180u},
        {kEntryMetas, "", 0x60000000u, 0x00000000u, 0u},
        {kEntryDigests, "", 0x40000000u, 0x00000000u, 0u},
        {kEntryNames, "", 0x40000000u, 0x00000000u, 0u},
        {kEntryLicenseDat, "", 0x80000000u, 0x00003000u, 0x400u},
        {kEntryLicenseInfo, "", 0x80000000u, 0x00002000u, 0x200u},
        {kEntryParamSfo, "param.sfo", 0x00000000u, 0x00000000u, 0x4A4u},
        {kEntryPsReservedDat, "", 0x00000000u, 0x00000000u, 0x2000u},
        {kEntryIcon0Png, "icon0.png", 0x00000000u, 0x00000000u, 0x58579u},
        {kEntryPic1Png, "pic1.png", 0x00000000u, 0x00000000u, 0xDD9BAu}
    };
}

} // namespace pkgformat
} // namespace themepkg
