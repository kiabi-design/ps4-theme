#include "pfs_external_source_stream.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <sys/stat.h>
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

bool same_existing_file(const std::string& first, const std::string& second) {
    struct stat first_stat {};
    struct stat second_stat {};
    if (::stat(first.c_str(), &first_stat) != 0 ||
        ::stat(second.c_str(), &second_stat) != 0) {
        return false;
    }
    return first_stat.st_dev == second_stat.st_dev &&
           first_stat.st_ino == second_stat.st_ino;
}

void validate_layout(const PfsExternalLayout& layout, uint64_t source_size) {
    if (layout.block_size != kPfsBlockSize || layout.total_blocks == 0 ||
        layout.total_size != static_cast<uint64_t>(layout.total_blocks) * layout.block_size) {
        throw std::invalid_argument("Invalid outer-PFS layout dimensions");
    }
    if (layout.inode_count != 4 || layout.inodes.size() != 4 ||
        source_size == 0 || layout.inodes[3].logical_size != source_size ||
        layout.payload_data_blocks == 0) {
        throw std::invalid_argument("Incomplete layout or PFSC source size mismatch");
    }

    const uint64_t needed = source_size / layout.block_size +
        ((source_size % layout.block_size) != 0 ? 1u : 0u);
    if (needed != layout.payload_data_blocks ||
        layout.inodes[3].data_blocks.size() != layout.payload_data_blocks) {
        throw std::invalid_argument("PFSC source block count mismatch");
    }
    if (layout.payload_start_block >= layout.total_blocks ||
        static_cast<uint64_t>(layout.payload_start_block) + layout.payload_data_blocks >
            layout.total_blocks) {
        throw std::invalid_argument("PFSC data region lies outside outer-PFS image");
    }

    for (uint32_t i = 0; i < layout.payload_data_blocks; ++i) {
        if (layout.inodes[3].data_blocks[i] != layout.payload_start_block + i ||
            layout.inodes[3].data_blocks[i] >= layout.total_blocks) {
            throw std::invalid_argument("File streaming requires contiguous planned PFSC blocks");
        }
    }
    for (uint32_t i = 0; i < layout.inode_count; ++i) {
        if (layout.inodes[i].inode_number != i) {
            throw std::invalid_argument("Unexpected outer-PFS inode ordering");
        }
    }

    if (layout.inode_blocks == 0 ||
        static_cast<uint64_t>(layout.inode_block_start) + layout.inode_blocks > layout.total_blocks ||
        layout.super_root_block >= layout.total_blocks ||
        layout.flat_path_table_block >= layout.total_blocks ||
        layout.empty_block >= layout.total_blocks ||
        layout.uroot_dir_block >= layout.total_blocks) {
        throw std::invalid_argument("PFS metadata block lies outside image");
    }
    if (layout.flat_path_table.size() != layout.flat_path_table_size ||
        layout.flat_path_table_blocks == 0 || layout.flat_path_table_blocks > 1 ||
        layout.super_root_dirents.size() > layout.block_size ||
        layout.uroot_dirents.size() > layout.block_size ||
        static_cast<uint64_t>(layout.flat_path_table_block) + layout.flat_path_table_blocks >
            layout.total_blocks) {
        throw std::invalid_argument("Invalid outer-PFS directory metadata");
    }

    const bool indirect = layout.payload_data_blocks > kPfsDirectBlockCount;
    if ((indirect && (layout.indirect_metadata_count != 1 ||
                      layout.payload_indirect_entries !=
                          layout.payload_data_blocks - kPfsDirectBlockCount)) ||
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
}

void write_exact(std::ofstream& output, const uint8_t* data, size_t size) {
    if (size > static_cast<size_t>(std::numeric_limits<std::streamsize>::max())) {
        throw std::length_error("PFS block exceeds stream write limit");
    }
    output.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!output.good()) {
        throw std::runtime_error("Failed while writing streamed outer-PFS block");
    }
}

void read_exact(std::ifstream& input, uint8_t* data, size_t size) {
    if (size > static_cast<size_t>(std::numeric_limits<std::streamsize>::max())) {
        throw std::length_error("PFSC read exceeds stream read limit");
    }
    input.read(reinterpret_cast<char*>(data), static_cast<std::streamsize>(size));
    if (input.gcount() != static_cast<std::streamsize>(size)) {
        throw std::runtime_error("PFSC source ended during block read");
    }
}

} // namespace

uint64_t write_outer_pfs_image_file_streaming_from_file(
    const std::string& output_path,
    const std::string& input_pfsc_path,
    const PfsExternalLayout& layout) {
    if (output_path.empty()) {
        throw std::invalid_argument("Output path must not be empty");
    }
    if (input_pfsc_path.empty()) {
        throw std::invalid_argument("PFSC input path must not be empty");
    }
    if (output_path == input_pfsc_path || same_existing_file(output_path, input_pfsc_path)) {
        throw std::invalid_argument("PFSC input and outer-PFS output must be different files");
    }

    struct stat source_stat {};
    if (::stat(input_pfsc_path.c_str(), &source_stat) != 0) {
        throw std::runtime_error("Could not inspect PFSC source file");
    }
    if (!S_ISREG(source_stat.st_mode)) {
        throw std::invalid_argument("PFSC source must be a regular file");
    }

    std::ifstream input(input_pfsc_path, std::ios::binary | std::ios::in);
    if (!input.is_open()) {
        throw std::runtime_error("Could not open PFSC source file");
    }

    input.seekg(0, std::ios::end);
    const std::streamoff end_position = input.tellg();
    if (end_position < 0) {
        throw std::runtime_error("Could not determine PFSC source size");
    }
    const uint64_t source_size = static_cast<uint64_t>(end_position);
    validate_layout(layout, source_size);
    if (source_size > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
        throw std::length_error("PFSC source exceeds stream read limit");
    }
    input.clear();
    input.seekg(0, std::ios::beg);
    if (!input.good()) {
        throw std::runtime_error("Could not rewind PFSC source file");
    }

    const std::string temporary_path = output_path + ".pfsc_file_stream.tmp";
    if (same_existing_file(input_pfsc_path, temporary_path)) {
        throw std::invalid_argument("Temporary output path aliases PFSC source file");
    }
    std::remove(temporary_path.c_str());

    try {
        const std::vector<uint8_t> header = serialize_pfs_header_block(layout.header);
        if (header.size() != layout.block_size) {
            throw std::logic_error("Serialized PFS header has unexpected block size");
        }

        std::vector<std::vector<uint8_t>> inode_bytes(layout.inode_count);
        for (const auto& inode : layout.inodes) {
            inode_bytes[inode.inode_number] = serialize_dinode_s32(inode.serialized_inode);
        }

        std::vector<uint8_t> indirect_entries;
        if (layout.indirect_metadata_count != 0) {
            indirect_entries.reserve(static_cast<size_t>(layout.payload_indirect_entries) *
                                     kPfsIndirectBlockRefSize);
            for (size_t i = kPfsDirectBlockCount;
                 i < layout.inodes[3].data_blocks.size(); ++i) {
                indirect_entries.insert(indirect_entries.end(), 32, 0);
                const uint32_t data_block = layout.inodes[3].data_blocks[i];
                if (data_block > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
                    throw std::length_error("Indirect block exceeds signed 32-bit range");
                }
                const size_t old_size = indirect_entries.size();
                indirect_entries.resize(old_size + 4);
                put_i32_le(indirect_entries.data() + old_size,
                           static_cast<int32_t>(data_block));
            }
        }

        std::ofstream output(temporary_path,
                             std::ios::binary | std::ios::out | std::ios::trunc);
        if (!output.is_open()) {
            throw std::runtime_error("Could not open temporary outer-PFS output file");
        }

        // This is the only full-size data block used to move PFSC bytes.
        std::vector<uint8_t> block(layout.block_size, 0);
        uint64_t payload_consumed = 0;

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
                    const auto& bytes = inode_bytes[inode_index];
                    if (inode_start >= block_start + layout.block_size ||
                        inode_start + bytes.size() <= block_start) {
                        continue;
                    }
                    const uint64_t src_start = block_start > inode_start ? block_start - inode_start : 0;
                    const uint64_t dst_start = inode_start > block_start ? inode_start - block_start : 0;
                    const size_t count = static_cast<size_t>(std::min<uint64_t>(
                        bytes.size() - src_start, layout.block_size - dst_start));
                    std::copy_n(bytes.begin() + static_cast<size_t>(src_start), count,
                                block.begin() + static_cast<size_t>(dst_start));
                }
            } else if (block_index == layout.super_root_block) {
                std::copy(layout.super_root_dirents.begin(), layout.super_root_dirents.end(),
                          block.begin());
            } else if (block_index >= layout.flat_path_table_block &&
                       block_index < layout.flat_path_table_block + layout.flat_path_table_blocks) {
                const size_t offset = static_cast<size_t>(block_index - layout.flat_path_table_block) *
                                      layout.block_size;
                const size_t count = std::min<size_t>(layout.block_size,
                    layout.flat_path_table.size() - std::min(offset, layout.flat_path_table.size()));
                if (count != 0) {
                    std::copy_n(layout.flat_path_table.begin() + offset, count, block.begin());
                }
            } else if (layout.indirect_metadata_count != 0 &&
                       block_index == layout.payload_indirect_block) {
                std::copy(indirect_entries.begin(), indirect_entries.end(), block.begin());
            } else if (block_index == layout.uroot_dir_block) {
                std::copy(layout.uroot_dirents.begin(), layout.uroot_dirents.end(), block.begin());
            } else if (block_index >= layout.payload_start_block &&
                       block_index < layout.payload_start_block + layout.payload_data_blocks) {
                const size_t count = static_cast<size_t>(std::min<uint64_t>(
                    layout.block_size, source_size - payload_consumed));
                if (count != 0) {
                    read_exact(input, block.data(), count);
                    payload_consumed += count;
                }
            }

            write_exact(output, block.data(), block.size());
        }

        if (payload_consumed != source_size) {
            throw std::logic_error("Not all PFSC source bytes were streamed");
        }
        if (input.peek() != std::ifstream::traits_type::eof()) {
            throw std::runtime_error("PFSC source changed size while being streamed");
        }

        output.flush();
        if (!output.good()) {
            throw std::runtime_error("Failed to flush streamed outer-PFS output");
        }
        output.close();
        if (output.fail()) {
            throw std::runtime_error("Failed to close streamed outer-PFS output");
        }
        input.close();

        if (std::rename(temporary_path.c_str(), output_path.c_str()) != 0) {
            throw std::runtime_error("Could not publish completed outer-PFS output file");
        }
    } catch (...) {
        std::remove(temporary_path.c_str());
        throw;
    }

    return layout.total_size;
}

} // namespace themepkg::pfs
