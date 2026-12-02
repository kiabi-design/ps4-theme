#include "pfs_external_stream.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace themepkg::pfs {
namespace {

void put_i32_le(uint8_t* out, int32_t value) {
    const uint32_t v = static_cast<uint32_t>(value);
    out[0] = static_cast<uint8_t>(v & 0xFFu);
    out[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    out[2] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    out[3] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

void validate_stream_inputs(const std::string& output_path,
                            const PfsExternalLayout& layout,
                            const std::vector<uint8_t>& payload) {
    if (output_path.empty()) throw std::invalid_argument("Output path must not be empty");
    if (layout.block_size != kPfsBlockSize || layout.total_blocks == 0 ||
        layout.total_size != static_cast<uint64_t>(layout.total_blocks) * layout.block_size) {
        throw std::invalid_argument("Invalid outer-PFS layout dimensions");
    }
    if (payload.empty() || layout.inode_count != 4 || layout.inodes.size() != 4 ||
        layout.payload_data_blocks == 0 || layout.inodes[3].logical_size != payload.size()) {
        throw std::invalid_argument("Incomplete layout or PFSC payload size mismatch");
    }
    const uint64_t needed = (static_cast<uint64_t>(payload.size()) + layout.block_size - 1u) /
                           layout.block_size;
    if (needed != layout.payload_data_blocks ||
        layout.inodes[3].data_blocks.size() != layout.payload_data_blocks) {
        throw std::invalid_argument("PFSC payload block count mismatch");
    }
    for (uint32_t i = 0; i < layout.payload_data_blocks; ++i) {
        if (layout.inodes[3].data_blocks[i] != layout.payload_start_block + i ||
            layout.inodes[3].data_blocks[i] >= layout.total_blocks) {
            throw std::invalid_argument("Streaming writer requires contiguous planned PFSC blocks");
        }
    }
    if (layout.inodes[0].inode_number != 0 || layout.inodes[1].inode_number != 1 ||
        layout.inodes[2].inode_number != 2 || layout.inodes[3].inode_number != 3) {
        throw std::invalid_argument("Unexpected outer-PFS inode ordering");
    }
    if (layout.flat_path_table.size() != layout.flat_path_table_size ||
        layout.flat_path_table_blocks == 0 ||
        layout.flat_path_table_blocks > 1 ||
        layout.super_root_dirents.size() > layout.block_size ||
        layout.uroot_dirents.size() > layout.block_size) {
        throw std::invalid_argument("Invalid outer-PFS directory metadata");
    }
    const bool indirect = layout.payload_data_blocks > kPfsDirectBlockCount;
    if ((indirect && (layout.indirect_metadata_count != 1 ||
                      layout.payload_indirect_entries != layout.payload_data_blocks - kPfsDirectBlockCount)) ||
        (!indirect && (layout.indirect_metadata_count != 0 ||
                       layout.payload_indirect_entries != 0))) {
        throw std::invalid_argument("Unsupported indirect metadata layout");
    }
    if (layout.indirect_metadata_count != 0 &&
        (layout.payload_indirect_block >= layout.total_blocks ||
         layout.payload_indirect_block != layout.indirect_metadata_start ||
         static_cast<uint64_t>(layout.payload_indirect_entries) * kPfsIndirectBlockRefSize >
             layout.block_size)) {
        throw std::invalid_argument("Indirect metadata lies outside its block");
    }
    if (layout.inode_block_start >= layout.total_blocks ||
        layout.super_root_block >= layout.total_blocks ||
        layout.flat_path_table_block >= layout.total_blocks ||
        layout.empty_block >= layout.total_blocks ||
        layout.uroot_dir_block >= layout.total_blocks) {
        throw std::invalid_argument("PFS metadata block lies outside image");
    }
    for (const auto& inode : layout.inodes) {
        if (inode.inode_number >= layout.inode_count) {
            throw std::invalid_argument("Inode number is outside inode table");
        }
    }
}

void write_exact(std::ofstream& out, const std::vector<uint8_t>& bytes) {
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out.good()) throw std::runtime_error("Failed while streaming PFS block");
}

} // namespace

uint64_t write_outer_pfs_image_file_streaming(
    const std::string& output_path,
    const PfsExternalLayout& layout,
    const std::vector<uint8_t>& pfsc_payload) {
    validate_stream_inputs(output_path, layout, pfsc_payload);

    // Serialize all small metadata before creating a temporary output.
    const std::vector<uint8_t> header = serialize_pfs_header_block(layout.header);
    std::vector<std::vector<uint8_t>> inode_bytes(layout.inode_count);
    for (const auto& inode : layout.inodes) {
        inode_bytes[inode.inode_number] = serialize_dinode_s32(inode.serialized_inode);
    }
    const auto indirect_entries = [&]() {
        std::vector<uint8_t> bytes;
        if (layout.indirect_metadata_count == 0) return bytes;
        bytes.reserve(static_cast<size_t>(layout.payload_indirect_entries) *
                      kPfsIndirectBlockRefSize);
        for (size_t i = kPfsDirectBlockCount; i < layout.inodes[3].data_blocks.size(); ++i) {
            bytes.insert(bytes.end(), 32, 0); // HMAC signatures are added in a later stage.
            const uint32_t block = layout.inodes[3].data_blocks[i];
            if (block > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
                throw std::length_error("Indirect block exceeds signed 32-bit range");
            }
            const size_t old = bytes.size();
            bytes.resize(old + 4);
            put_i32_le(bytes.data() + old, static_cast<int32_t>(block));
        }
        return bytes;
    }();

    const std::string temporary_path = output_path + ".streaming.tmp";
    std::remove(temporary_path.c_str());

    try {
        std::ofstream out(temporary_path, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!out.is_open()) throw std::runtime_error("Could not open temporary PFS output file");

        std::vector<uint8_t> block(layout.block_size, 0);
        size_t payload_consumed = 0;
        for (uint32_t block_index = 0; block_index < layout.total_blocks; ++block_index) {
            std::fill(block.begin(), block.end(), 0);

            if (block_index == 0) {
                std::copy(header.begin(), header.end(), block.begin());
            } else if (block_index >= layout.inode_block_start &&
                       block_index < layout.inode_block_start + layout.inode_blocks) {
                const uint64_t block_start =
                    static_cast<uint64_t>(block_index - layout.inode_block_start) * layout.block_size;
                for (uint32_t inode_index = 0; inode_index < layout.inode_count; ++inode_index) {
                    const uint64_t inode_start = static_cast<uint64_t>(inode_index) * kDinodeS32Size;
                    if (inode_start >= block_start + layout.block_size ||
                        inode_start + inode_bytes[inode_index].size() <= block_start) continue;
                    const uint64_t src_start = block_start > inode_start ? block_start - inode_start : 0;
                    const uint64_t dst_start = inode_start > block_start ? inode_start - block_start : 0;
                    const size_t count = static_cast<size_t>(std::min<uint64_t>(
                        inode_bytes[inode_index].size() - src_start,
                        layout.block_size - dst_start));
                    std::copy_n(inode_bytes[inode_index].begin() + static_cast<size_t>(src_start),
                                count, block.begin() + static_cast<size_t>(dst_start));
                }
            } else if (block_index == layout.super_root_block) {
                std::copy(layout.super_root_dirents.begin(), layout.super_root_dirents.end(), block.begin());
            } else if (block_index >= layout.flat_path_table_block &&
                       block_index < layout.flat_path_table_block + layout.flat_path_table_blocks) {
                const size_t offset = static_cast<size_t>(block_index - layout.flat_path_table_block) *
                                      layout.block_size;
                const size_t count = std::min<size_t>(layout.block_size,
                    layout.flat_path_table.size() - std::min(offset, layout.flat_path_table.size()));
                if (count) std::copy_n(layout.flat_path_table.begin() + offset, count, block.begin());
            } else if (layout.indirect_metadata_count && block_index == layout.payload_indirect_block) {
                std::copy(indirect_entries.begin(), indirect_entries.end(), block.begin());
            } else if (block_index == layout.uroot_dir_block) {
                std::copy(layout.uroot_dirents.begin(), layout.uroot_dirents.end(), block.begin());
            } else if (block_index >= layout.payload_start_block &&
                       block_index < layout.payload_start_block + layout.payload_data_blocks) {
                const size_t count = std::min<size_t>(layout.block_size,
                                                       pfsc_payload.size() - payload_consumed);
                if (count) {
                    std::copy_n(pfsc_payload.begin() + payload_consumed, count, block.begin());
                    payload_consumed += count;
                }
            }
            write_exact(out, block);
        }
        out.flush();
        if (!out.good()) throw std::runtime_error("Failed to flush streamed PFS image");
        out.close();
        if (out.fail()) throw std::runtime_error("Failed to close streamed PFS image");

        if (payload_consumed != pfsc_payload.size()) {
            throw std::logic_error("Not all PFSC payload bytes were streamed");
        }
        if (std::rename(temporary_path.c_str(), output_path.c_str()) != 0) {
            throw std::runtime_error("Could not atomically replace destination with streamed PFS image");
        }
    } catch (...) {
        std::remove(temporary_path.c_str());
        throw;
    }

    return layout.total_size;
}

} // namespace themepkg::pfs
