#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkg {

constexpr uint64_t kHeaderSize = 0x5A0;
constexpr uint64_t kHeaderDigestOffset = 0xFE0;
constexpr uint64_t kHeaderSignatureOffset = 0x1000;
constexpr uint64_t kEntryTableDefaultOffset = 0x2000;
constexpr uint64_t kMetaEntrySize = 0x20;
constexpr uint32_t kEntryParamSfo = 0x00001000;
constexpr uint32_t kEntryPic1Png = 0x00001006;
constexpr uint32_t kEntryIcon0Png = 0x00001200;

struct HeaderView {
    uint32_t flags = 0;
    uint32_t entry_count = 0;
    uint16_t sc_entry_count = 0;
    uint16_t entry_count_2 = 0;
    uint32_t entry_table_offset = 0;
    uint32_t main_ent_data_size = 0;
    uint64_t body_offset = 0;
    uint64_t body_size = 0;
    std::string content_id;
    uint32_t drm_type = 0;
    uint32_t content_type = 0;
    uint32_t content_flags = 0;
    uint32_t iro_tag = 0;
    uint32_t ekc_version = 0;
    uint32_t pfs_image_count = 0;
    uint64_t pfs_flags = 0;
    uint64_t pfs_image_offset = 0;
    uint64_t pfs_image_size = 0;
    uint64_t mount_image_offset = 0;
    uint64_t mount_image_size = 0;
    uint64_t package_size = 0;
    uint32_t pfs_signed_size = 0;
    uint32_t pfs_cache_size = 0;
    std::vector<uint8_t> raw;
};

struct MetaEntryView {
    uint32_t id = 0;
    uint32_t name_table_offset = 0;
    uint32_t flags1 = 0;
    uint32_t flags2 = 0;
    uint32_t data_offset = 0;
    uint32_t data_size = 0;
};

struct Inspection {
    HeaderView header;
    std::vector<MetaEntryView> entries;
    bool has_param_sfo = false;
    bool has_icon0_png = false;
    bool has_pic1_png = false;
    bool has_pfs_image = false;
};

// Read-only PKG format inspection. This stage deliberately does not write or
// sign PKGs; it establishes a byte-accurate format layer before the native builder.
Inspection inspect_pkg_file(const std::string& path);

} // namespace themepkg::pkg
