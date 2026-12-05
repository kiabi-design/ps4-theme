#include "pkg_container_format.h"

#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace themepkg::pkg {
namespace {
uint32_t read_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
            static_cast<uint32_t>(p[3]);
}
uint64_t read_be64(const uint8_t* p) {
    return (static_cast<uint64_t>(read_be32(p)) << 32) | read_be32(p + 4);
}
uint16_t read_be16(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}
void read_exact(std::ifstream& in, uint64_t offset, uint8_t* out, size_t size) {
    if (offset > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<size_t>(std::numeric_limits<std::streamsize>::max()))
        throw std::runtime_error("PKG range exceeds host stream limits");
    in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!in) throw std::runtime_error("Cannot seek to requested PKG range");
    in.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(size));
    if (in.gcount() != static_cast<std::streamsize>(size))
        throw std::runtime_error("PKG is truncated while reading a required structure");
}
void require_range(uint64_t offset, uint64_t size, uint64_t file_size, const char* what) {
    if (offset > file_size || size > file_size - offset)
        throw std::runtime_error(std::string("PKG ") + what + " range is outside the file");
}
}

Inspection inspect_pkg_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open PKG file");
    const auto end = in.tellg();
    if (end < 0) throw std::runtime_error("Cannot determine PKG size");
    const uint64_t file_size = static_cast<uint64_t>(end);
    if (file_size < kHeaderSize) throw std::runtime_error("PKG is smaller than its fixed header");

    Inspection result;
    auto& h = result.header;
    h.raw.resize(static_cast<size_t>(kHeaderSize));
    read_exact(in, 0, h.raw.data(), h.raw.size());
    const auto* b = h.raw.data();
    if (!(b[0] == 0x7f && b[1] == 'C' && b[2] == 'N' && b[3] == 'T'))
        throw std::runtime_error("Invalid PKG magic; expected 0x7F CNT");

    h.flags = read_be32(b + 0x04);
    h.entry_count = read_be32(b + 0x10);
    h.sc_entry_count = read_be16(b + 0x14);
    h.entry_count_2 = read_be16(b + 0x16);
    h.entry_table_offset = read_be32(b + 0x18);
    h.main_ent_data_size = read_be32(b + 0x1c);
    h.body_offset = read_be64(b + 0x20);
    h.body_size = read_be64(b + 0x28);
    h.content_id.assign(reinterpret_cast<const char*>(b + 0x40), 0x30);
    while (!h.content_id.empty() && h.content_id.back() == '\0') h.content_id.pop_back();
    h.drm_type = read_be32(b + 0x70);
    h.content_type = read_be32(b + 0x74);
    h.content_flags = read_be32(b + 0x78);
    h.iro_tag = read_be32(b + 0x98);
    h.ekc_version = read_be32(b + 0x9c);
    h.pfs_image_count = read_be32(b + 0x404);
    h.pfs_flags = read_be64(b + 0x408);
    h.pfs_image_offset = read_be64(b + 0x410);
    h.pfs_image_size = read_be64(b + 0x418);
    h.mount_image_offset = read_be64(b + 0x420);
    h.mount_image_size = read_be64(b + 0x428);
    h.package_size = read_be64(b + 0x430);
    h.pfs_signed_size = read_be32(b + 0x438);
    h.pfs_cache_size = read_be32(b + 0x43c);

    if (h.content_id.empty()) throw std::runtime_error("PKG Content ID is empty");
    if (h.entry_count == 0 || h.entry_count > 65535)
        throw std::runtime_error("PKG entry count is outside supported bounds");
    if (h.entry_count_2 != static_cast<uint16_t>(h.entry_count))
        throw std::runtime_error("PKG entry_count_2 does not match entry_count");
    if (h.entry_table_offset < kHeaderSignatureOffset + 0x100 ||
        h.entry_table_offset % 16 != 0)
        throw std::runtime_error("PKG entry table offset is invalid or unaligned");
    const uint64_t table_size = static_cast<uint64_t>(h.entry_count) * kMetaEntrySize;
    require_range(h.entry_table_offset, table_size, file_size, "entry table");
    if (h.package_size != 0 && h.package_size != file_size)
        throw std::runtime_error("PKG package_size field does not match physical file size");

    std::vector<uint8_t> table(static_cast<size_t>(table_size));
    read_exact(in, h.entry_table_offset, table.data(), table.size());
    result.entries.reserve(h.entry_count);
    for (uint32_t i = 0; i < h.entry_count; ++i) {
        const auto* p = table.data() + static_cast<size_t>(i) * kMetaEntrySize;
        MetaEntryView e;
        e.id = read_be32(p);
        e.name_table_offset = read_be32(p + 4);
        e.flags1 = read_be32(p + 8);
        e.flags2 = read_be32(p + 12);
        e.data_offset = read_be32(p + 16);
        e.data_size = read_be32(p + 20);
        if (e.data_size != 0) require_range(e.data_offset, e.data_size, file_size, "entry data");
        result.has_param_sfo |= e.id == kEntryParamSfo;
        result.has_icon0_png |= e.id == kEntryIcon0Png;
        result.has_pic1_png |= e.id == kEntryPic1Png;
        result.entries.push_back(e);
    }
    if (h.pfs_image_size != 0) {
        require_range(h.pfs_image_offset, h.pfs_image_size, file_size, "outer PFS image");
        result.has_pfs_image = true;
    }
    return result;
}

} // namespace themepkg::pkg
