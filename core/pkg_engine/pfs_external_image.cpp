#include "pfs_external_image.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace themepkg::pfs {
namespace {

void put_i32_le(uint8_t* out, int32_t value) {
    const uint32_t v = static_cast<uint32_t>(value);
    out[0] = static_cast<uint8_t>(v & 0xFFu);
    out[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    out[2] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    out[3] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

void copy_block(std::vector<uint8_t>& image, uint32_t block,
                const std::vector<uint8_t>& bytes, uint32_t block_size) {
    if (bytes.size() > block_size) {
        throw std::length_error("PFS metadata does not fit in one block");
    }
    const uint64_t offset64 = static_cast<uint64_t>(block) * block_size;
    if (offset64 > image.size() || block_size > image.size() - static_cast<size_t>(offset64)) {
        throw std::out_of_range("PFS metadata block lies outside image");
    }
    std::copy(bytes.begin(), bytes.end(), image.begin() + static_cast<size_t>(offset64));
}

void validate_layout(const PfsExternalLayout& layout, size_t payload_size) {
    if (layout.block_size != kPfsBlockSize ||
        layout.total_size == 0 ||
        layout.total_size % kPfsBlockSize != 0 ||
        layout.total_size / kPfsBlockSize != layout.total_blocks) {
        throw std::invalid_argument("Invalid outer-PFS layout dimensions");
    }
    if (payload_size == 0 || layout.inodes.size() != layout.inode_count ||
        layout.inode_count < 4 || layout.payload_data_blocks == 0) {
        throw std::invalid_argument("Incomplete outer-PFS layout or empty PFSC payload");
    }
    if (layout.inodes[3].logical_size != payload_size) {
        throw std::invalid_argument("PFSC payload size does not match planned payload inode");
    }
    const uint64_t expected_blocks =
        (static_cast<uint64_t>(payload_size) + kPfsBlockSize - 1u) / kPfsBlockSize;
    if (expected_blocks != layout.payload_data_blocks ||
        layout.inodes[3].data_blocks.size() != layout.payload_data_blocks) {
        throw std::invalid_argument("PFSC payload block count does not match layout");
    }
    if (layout.total_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
        throw std::length_error("Outer-PFS image exceeds addressable memory");
    }
    for (const auto& inode : layout.inodes) {
        if (inode.inode_number >= layout.inode_count) {
            throw std::invalid_argument("Inode number is outside inode table");
        }
    }
}

} // namespace

std::vector<uint8_t> build_outer_pfs_image(
    const PfsExternalLayout& layout,
    const std::vector<uint8_t>& pfsc_payload) {
    validate_layout(layout, pfsc_payload.size());

    std::vector<uint8_t> image(static_cast<size_t>(layout.total_size), 0);

    // Block 0: PFS superblock.
    const auto header = serialize_pfs_header_block(layout.header);
    copy_block(image, 0, header, layout.block_size);

    // Inode table: ordinary DinodeS32 records, indexed by inode number.
    for (const auto& inode : layout.inodes) {
        const auto encoded = serialize_dinode_s32(inode.serialized_inode);
        const uint64_t offset64 =
            static_cast<uint64_t>(layout.inode_block_start) * layout.block_size +
            static_cast<uint64_t>(inode.inode_number) * kDinodeS32Size;
        if (offset64 > image.size() || encoded.size() > image.size() - static_cast<size_t>(offset64)) {
            throw std::out_of_range("Serialized inode lies outside inode table");
        }
        std::copy(encoded.begin(), encoded.end(),
                  image.begin() + static_cast<size_t>(offset64));
    }

    // Super-root directory and flat path table.
    copy_block(image, layout.super_root_block, layout.super_root_dirents, layout.block_size);
    if (layout.flat_path_table.size() != layout.flat_path_table_size) {
        throw std::invalid_argument("Flat path table size mismatch");
    }
    for (uint32_t i = 0; i < layout.flat_path_table_blocks; ++i) {
        const size_t source_offset = static_cast<size_t>(i) * layout.block_size;
        const size_t count = std::min<size_t>(
            layout.block_size, layout.flat_path_table.size() - source_offset);
        std::vector<uint8_t> part;
        if (count != 0) {
            part.insert(part.end(), layout.flat_path_table.begin() + source_offset,
                        layout.flat_path_table.begin() + source_offset + count);
        }
        copy_block(image, layout.flat_path_table_block + i, part, layout.block_size);
    }

    // The post-FPT padding and empty-block are intentionally left zero.
    // Single-indirect metadata contains 36-byte signed-block references.
    if (layout.indirect_metadata_count != 0) {
        if (layout.indirect_metadata_count != 1 ||
            layout.payload_indirect_entries != layout.payload_data_blocks - kPfsDirectBlockCount) {
            throw std::invalid_argument("Unsupported indirect metadata layout");
        }
        std::vector<uint8_t> indirect_bytes;
        indirect_bytes.reserve(static_cast<size_t>(layout.payload_indirect_entries) *
                               kPfsIndirectBlockRefSize);
        const auto& payload_inode = layout.inodes[3];
        for (size_t i = kPfsDirectBlockCount; i < payload_inode.data_blocks.size(); ++i) {
            indirect_bytes.insert(indirect_bytes.end(), 32, 0); // HMAC signature added in Stage 3B.4.
            const uint32_t block = payload_inode.data_blocks[i];
            if (block > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
                throw std::length_error("Indirect data block exceeds signed 32-bit range");
            }
            const size_t old_size = indirect_bytes.size();
            indirect_bytes.resize(old_size + 4);
            put_i32_le(indirect_bytes.data() + old_size, static_cast<int32_t>(block));
        }
        copy_block(image, layout.payload_indirect_block, indirect_bytes, layout.block_size);
    }

    // uroot directory.
    copy_block(image, layout.uroot_dir_block, layout.uroot_dirents, layout.block_size);

    // PFSC payload, scattered according to the planned physical block list.
    size_t consumed = 0;
    for (uint32_t block : layout.inodes[3].data_blocks) {
        const uint64_t offset64 = static_cast<uint64_t>(block) * layout.block_size;
        if (offset64 > image.size() || layout.block_size > image.size() - static_cast<size_t>(offset64)) {
            throw std::out_of_range("PFSC data block lies outside outer-PFS image");
        }
        const size_t count = std::min<size_t>(layout.block_size, pfsc_payload.size() - consumed);
        std::copy(pfsc_payload.begin() + consumed, pfsc_payload.begin() + consumed + count,
                  image.begin() + static_cast<size_t>(offset64));
        consumed += count;
    }
    if (consumed != pfsc_payload.size()) {
        throw std::logic_error("Not all PFSC payload bytes were written");
    }

    return image;
}

} // namespace themepkg::pfs
