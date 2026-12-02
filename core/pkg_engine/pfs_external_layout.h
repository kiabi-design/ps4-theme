#pragma once

#include "pfs_external_structs.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pfs {

constexpr uint32_t kPfscHeaderSize = 0x10000;

constexpr uint32_t kOuterPfsRootInode = 0;
constexpr uint32_t kOuterPfsFptInode = 1;
constexpr uint32_t kOuterPfsUrootInode = 2;
constexpr uint32_t kOuterPfsPayloadInode = 3;
constexpr uint32_t kPfsDirectBlockCount = 12;
constexpr uint32_t kPfsIndirectBlockRefSize = 36;
constexpr uint32_t kPfsIndirectEntriesPerBlock = kPfsBlockSize / kPfsIndirectBlockRefSize;

struct PfsExternalInodePlan {
    uint32_t inode_number = 0;
    std::string path;
    bool directory = false;
    uint64_t logical_size = 0;
    uint32_t data_block_count = 0;
    std::vector<uint32_t> data_blocks;
    std::vector<uint32_t> indirect_metadata_blocks;
    DinodeS32 serialized_inode{};
};

struct PfsExternalLayout {
    uint32_t block_size = kPfsBlockSize;
    uint64_t total_size = 0;
    uint32_t total_blocks = 0;
    uint32_t inode_count = 0;
    uint32_t inode_blocks = 0;
    uint32_t inode_block_start = 1;
    uint32_t super_root_block = 0;
    uint32_t flat_path_table_block = 0;
    uint32_t flat_path_table_size = 0;
    uint32_t flat_path_table_blocks = 0;
    // LibOrbisPkg reserves one zero block after the FPT; it is also the
    // XTS-excluded emptyBlock (not two separate blocks).
    uint32_t post_fpt_padding_block = 0;
    uint32_t empty_block = 0;
    uint32_t indirect_metadata_start = 0;
    uint32_t indirect_metadata_count = 0;
    uint32_t uroot_dir_block = 0;
    uint32_t payload_start_block = 0;
    uint32_t payload_data_blocks = 0;
    uint32_t payload_indirect_block = 0;
    uint32_t payload_indirect_entries = 0;
    uint32_t super_root_dirents_size = 0;
    uint32_t uroot_dirents_size = 0;
    PfsHeader header{};
    std::vector<uint8_t> flat_path_table;
    std::vector<uint8_t> super_root_dirents;
    std::vector<uint8_t> uroot_dirents;
    std::vector<PfsExternalInodePlan> inodes;
};

// Calculates the signed outer-PFS block layout used by LibOrbisPkg.
// Input size is the complete PFSC file: 0x10000-byte header + block-aligned
// inner PFS image. Signing and AES-XTS are performed in a later stage.
PfsExternalLayout calculate_outer_pfs_layout(uint64_t pfsc_size);

} // namespace themepkg::pfs
