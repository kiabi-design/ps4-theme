#include "pfs_external_layout.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace themepkg::pfs {
namespace {

constexpr uint32_t kInodeRxOnly = 0x16Du;
constexpr uint16_t kInodeDirectoryBit = 0x4000u;
constexpr uint16_t kInodeFileBit = 0x8000u;
constexpr uint32_t kFlagCompressed = 0x1u;
constexpr uint32_t kFlagReadOnly = 0x10u;
constexpr uint32_t kFlagInternal = 0x20000u;
constexpr uint32_t kFlagUnknown2 = 0x4u;
constexpr uint32_t kFlagUnknown3 = 0x8u;
constexpr uint32_t kSignedInodeFlags = kFlagUnknown2 | kFlagUnknown3;
constexpr uint32_t kMaxSingleIndirectBlocks = kPfsIndirectEntriesPerBlock;

uint64_t ceil_div(uint64_t value, uint64_t divisor) {
    return value / divisor + ((value % divisor) != 0 ? 1u : 0u);
}

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 24u) & 0xFFu));
}

uint32_t hash_path(const std::string& path) {
    uint32_t hash = 0;
    for (unsigned char ch : path) {
        if (ch > 0x7Fu || ch == 0) {
            throw std::invalid_argument("PFS flat-path entries must be ASCII");
        }
        const uint32_t upper = (ch >= 'a' && ch <= 'z')
            ? static_cast<uint32_t>(ch - ('a' - 'A'))
            : static_cast<uint32_t>(ch);
        hash = upper + 31u * hash;
    }
    return hash;
}

uint32_t checked_block_index(uint64_t value) {
    if (value > static_cast<uint64_t>(std::numeric_limits<int32_t>::max())) {
        throw std::length_error("Outer PFS block index exceeds signed 32-bit inode references");
    }
    return static_cast<uint32_t>(value);
}

void set_inode_common(DinodeS32& inode, bool directory, uint32_t flags,
                      uint64_t size, uint32_t blocks, uint16_t links) {
    inode.mode = static_cast<uint16_t>(kInodeRxOnly | (directory ? kInodeDirectoryBit : kInodeFileBit));
    inode.nlink = links;
    inode.flags = flags | kSignedInodeFlags;
    // LibOrbisPkg removes readonly from all outer-PFS inodes when Sign=true.
    inode.flags &= ~kFlagReadOnly;
    inode.size = static_cast<int64_t>(size);
    inode.size_compressed = static_cast<int64_t>(size);
    inode.blocks = blocks;
}

std::vector<uint8_t> make_dirents(const std::vector<PfsDirent>& dirents) {
    std::vector<uint8_t> bytes;
    for (const auto& entry : dirents) {
        const auto encoded = serialize_dirent(entry);
        bytes.insert(bytes.end(), encoded.begin(), encoded.end());
    }
    if (bytes.size() > kPfsBlockSize) {
        throw std::length_error("PFS directory entries exceed one 64 KiB block");
    }
    return bytes;
}

void assign_data_blocks(PfsExternalInodePlan& plan, uint32_t first_block,
                        uint32_t indirect_block) {
    plan.data_blocks.clear();
    plan.indirect_metadata_blocks.clear();
    plan.data_blocks.reserve(plan.data_block_count);
    for (uint32_t i = 0; i < plan.data_block_count; ++i) {
        plan.data_blocks.push_back(checked_block_index(static_cast<uint64_t>(first_block) + i));
    }

    for (uint32_t i = 0; i < plan.data_blocks.size() && i < kPfsDirectBlockCount; ++i) {
        plan.serialized_inode.direct[i].block = static_cast<int32_t>(plan.data_blocks[i]);
    }

    if (plan.data_block_count > kPfsDirectBlockCount) {
        plan.indirect_metadata_blocks.push_back(indirect_block);
        plan.serialized_inode.indirect[0].block = static_cast<int32_t>(indirect_block);
    }
}

} // namespace

PfsExternalLayout calculate_outer_pfs_layout(uint64_t pfsc_size) {
    if (pfsc_size < 2ull * kPfsBlockSize ||
        (pfsc_size - kPfscHeaderSize) % kPfsBlockSize != 0) {
        throw std::invalid_argument(
            "PFSC size must be a 0x10000-byte header plus a non-empty block-aligned inner PFS");
    }
    if (pfsc_size > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
        throw std::length_error("PFSC payload exceeds signed 64-bit PFS file size");
    }

    PfsExternalLayout layout;
    const uint64_t payload_blocks_64 = ceil_div(pfsc_size, kPfsBlockSize);
    if (payload_blocks_64 > std::numeric_limits<uint32_t>::max()) {
        throw std::length_error("PFSC payload requires too many 64 KiB blocks");
    }
    layout.payload_data_blocks = static_cast<uint32_t>(payload_blocks_64);
    if (layout.payload_data_blocks > kPfsDirectBlockCount + kMaxSingleIndirectBlocks) {
        throw std::length_error("PFSC payload needs double-indirect blocks; this substage currently supports up to 12 + 1820 data blocks");
    }

    // LibOrbisPkg 0.5's outer root contains one file; SetupRootStructure
    // adds the super-root, flat_path_table, and uroot inodes before payload.
    layout.inode_count = 4;
    constexpr uint32_t kInodesPerBlock = kPfsBlockSize / static_cast<uint32_t>(kDinodeS32Size);
    layout.inode_blocks = static_cast<uint32_t>(ceil_div(layout.inode_count, kInodesPerBlock));
    if (layout.inode_blocks == 0) {
        throw std::logic_error("Outer PFS must reserve at least one inode block");
    }

    // LibOrbisPkg's FlatPathTable is built before the uroot node is inserted
    // into allNodes. FSNode.FullPath() therefore hashes this root-child file
    // as "/pfs_image.dat" (the leading slash is significant).
    constexpr char kPayloadPath[] = "/pfs_image.dat";
    const uint32_t payload_path_hash = hash_path(kPayloadPath);
    layout.flat_path_table_size = 8;
    put_u32(layout.flat_path_table, payload_path_hash);
    put_u32(layout.flat_path_table, kOuterPfsPayloadInode);
    layout.flat_path_table_blocks = static_cast<uint32_t>(ceil_div(layout.flat_path_table_size, kPfsBlockSize));

    uint64_t next_block = 1; // block 0 is the PFS header
    layout.inode_block_start = checked_block_index(next_block);
    next_block += layout.inode_blocks;
    layout.super_root_block = checked_block_index(next_block);
    next_block += 1; // super-root directory occupies one block
    layout.flat_path_table_block = checked_block_index(next_block);
    next_block += layout.flat_path_table_blocks;
    // PfsBuilder increments Ndblock once for the empty block after the FPT,
    // then stores that same block index in emptyBlock for XTS exclusion.
    layout.empty_block = checked_block_index(next_block++);
    layout.post_fpt_padding_block = layout.empty_block;
    layout.indirect_metadata_start = checked_block_index(next_block);

    const uint32_t required_indirect = layout.payload_data_blocks > kPfsDirectBlockCount ? 1u : 0u;
    layout.indirect_metadata_count = required_indirect;
    next_block += required_indirect;

    // The uroot directory data is emitted before file payload blocks.
    layout.uroot_dir_block = checked_block_index(next_block++);
    layout.payload_start_block = checked_block_index(next_block);
    next_block += layout.payload_data_blocks;
    layout.total_blocks = checked_block_index(next_block);
    layout.total_size = static_cast<uint64_t>(layout.total_blocks) * kPfsBlockSize;

    // Internal super-root directory: flat_path_table, then uroot.
    const std::vector<PfsDirent> super_entries = {
        {kOuterPfsFptInode, DirentType::File, "flat_path_table"},
        {kOuterPfsUrootInode, DirentType::Directory, "uroot"},
    };
    layout.super_root_dirents = make_dirents(super_entries);
    layout.super_root_dirents_size = static_cast<uint32_t>(layout.super_root_dirents.size());

    // Actual filesystem root is named uroot and contains dot, dotdot, payload.
    const std::vector<PfsDirent> root_entries = {
        {kOuterPfsUrootInode, DirentType::Dot, "."},
        {kOuterPfsUrootInode, DirentType::DotDot, ".."},
        {kOuterPfsPayloadInode, DirentType::File, "pfs_image.dat"},
    };
    layout.uroot_dirents = make_dirents(root_entries);
    layout.uroot_dirents_size = static_cast<uint32_t>(layout.uroot_dirents.size());

    // Inode 0: super-root directory.
    PfsExternalInodePlan super_root;
    super_root.inode_number = kOuterPfsRootInode;
    super_root.path = "/";
    super_root.directory = true;
    super_root.logical_size = kPfsBlockSize;
    super_root.data_block_count = 1;
    set_inode_common(super_root.serialized_inode, true, kFlagInternal | kFlagReadOnly,
                     kPfsBlockSize, 1, 1);
    super_root.serialized_inode.direct[0].block = static_cast<int32_t>(layout.super_root_block);
    layout.inodes.push_back(std::move(super_root));

    // Inode 1: internal flat_path_table file.
    PfsExternalInodePlan fpt;
    fpt.inode_number = kOuterPfsFptInode;
    fpt.path = "flat_path_table";
    fpt.directory = false;
    fpt.logical_size = layout.flat_path_table_size;
    fpt.data_block_count = layout.flat_path_table_blocks;
    set_inode_common(fpt.serialized_inode, false, kFlagInternal | kFlagReadOnly,
                     layout.flat_path_table_size, layout.flat_path_table_blocks, 1);
    fpt.serialized_inode.direct[0].block = static_cast<int32_t>(layout.flat_path_table_block);
    layout.inodes.push_back(std::move(fpt));

    // Inode 2: user-visible root directory (/uroot).
    PfsExternalInodePlan uroot;
    uroot.inode_number = kOuterPfsUrootInode;
    uroot.path = "uroot";
    uroot.directory = true;
    uroot.logical_size = kPfsBlockSize;
    uroot.data_block_count = 1;
    set_inode_common(uroot.serialized_inode, true, kFlagReadOnly,
                     kPfsBlockSize, 1, 3);
    uroot.serialized_inode.direct[0].block = static_cast<int32_t>(layout.uroot_dir_block);
    layout.inodes.push_back(std::move(uroot));

    // Inode 3: PFSC payload. The outer PFS uses compressed-file flag semantics.
    PfsExternalInodePlan payload;
    payload.inode_number = kOuterPfsPayloadInode;
    payload.path = "/pfs_image.dat"; // FlatPathTable key emitted by LibOrbisPkg
    payload.directory = false;
    payload.logical_size = pfsc_size;
    payload.data_block_count = layout.payload_data_blocks;
    set_inode_common(payload.serialized_inode, false, kFlagReadOnly | kFlagCompressed,
                     pfsc_size, layout.payload_data_blocks, 1);
    // FSFile(PfsBuilder) sets Size to PFSC header + inner PFS, but
    // CompressedSize to the original inner PFS byte count.
    payload.serialized_inode.size_compressed =
        static_cast<int64_t>(pfsc_size - kPfscHeaderSize);
    assign_data_blocks(payload, layout.payload_start_block,
                       layout.indirect_metadata_count != 0 ? layout.indirect_metadata_start : 0);
    layout.payload_indirect_block = layout.indirect_metadata_count != 0
        ? layout.indirect_metadata_start : 0;
    layout.payload_indirect_entries = layout.payload_data_blocks > kPfsDirectBlockCount
        ? layout.payload_data_blocks - kPfsDirectBlockCount : 0;
    layout.inodes.push_back(std::move(payload));

    // Populate the PFS superblock fields exactly as the signed outer PFS builder expects.
    layout.header.version = 1;
    layout.header.magic = 20130315;
    layout.header.read_only = 1;
    layout.header.mode = PfsModeSigned | PfsModeEncrypted | PfsModeUnknownFlagAlwaysSet;
    layout.header.block_size = kPfsBlockSize;
    layout.header.nblock = 1; // PfsHeader.NBlock remains the LibOrbisPkg default
    layout.header.dinode_count = layout.inode_count;
    layout.header.data_block_count = layout.total_blocks;
    layout.header.dinode_block_count = layout.inode_blocks;
    layout.header.unknown_index = 1;
    layout.header.seed.fill(0);
    layout.header.inode_block_signature.mode = 0;
    layout.header.inode_block_signature.nlink = 1;
    layout.header.inode_block_signature.flags = 0;
    layout.header.inode_block_signature.size =
        static_cast<int64_t>(layout.inode_blocks) * kPfsBlockSize;
    layout.header.inode_block_signature.size_compressed = layout.header.inode_block_signature.size;
    layout.header.inode_block_signature.blocks = layout.inode_blocks;
    for (uint32_t i = 0; i < layout.inode_blocks && i < layout.header.inode_block_signature.direct.size(); ++i) {
        layout.header.inode_block_signature.direct[i].block =
            static_cast<int64_t>(layout.inode_block_start + i);
    }

    return layout;
}

} // namespace themepkg::pfs
