#include "pfs_external_crypto_plan.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>

namespace themepkg::pfs {
namespace {

constexpr uint32_t kXtsSectorSize = 0x1000;
constexpr uint32_t kXtsFirstSector = 16;
constexpr uint32_t kHeaderHmacLength = 0x5A0;
constexpr uint64_t kHeaderHmacOffset = 0x380;
constexpr uint32_t kDinodeBlockRefOffset = 0x64;
constexpr uint32_t kBlockRefSize = 36;
constexpr uint32_t kHeaderDinodeBlockRefOffset = 0xB8;
constexpr uint32_t kDirectBlockCount = 12;

const PfsExternalInodePlan& inode_by_number(const PfsExternalLayout& layout,
                                           uint32_t number) {
    const auto it = std::find_if(layout.inodes.begin(), layout.inodes.end(),
        [number](const PfsExternalInodePlan& inode) {
            return inode.inode_number == number;
        });
    if (it == layout.inodes.end()) {
        throw std::invalid_argument("Crypto plan is missing a required outer-PFS inode");
    }
    return *it;
}

uint64_t inode_ref_signature_offset(uint32_t inode_number, uint32_t ref_index) {
    if (ref_index >= kDirectBlockCount + 5u) {
        throw std::length_error("PFS inode block-reference index exceeds DinodeS32 capacity");
    }
    return static_cast<uint64_t>(kPfsBlockSize) +
           static_cast<uint64_t>(kDinodeS32Size) * inode_number +
           kDinodeBlockRefOffset + static_cast<uint64_t>(kBlockRefSize) * ref_index;
}

uint32_t require_block(int32_t block, uint32_t total_blocks, const char* what) {
    if (block < 0 || static_cast<uint32_t>(block) >= total_blocks) {
        throw std::invalid_argument(std::string("Invalid block reference for ") + what);
    }
    return static_cast<uint32_t>(block);
}

PfsSignatureJob make_job(PfsSignatureKind kind, uint32_t block,
                          uint64_t signature_offset, uint32_t hash_size,
                          const PfsExternalLayout& layout) {
    if (block >= layout.total_blocks || hash_size == 0 || hash_size > layout.block_size) {
        throw std::invalid_argument("PFS signature job has an invalid block or hash length");
    }
    if (signature_offset > layout.total_size ||
        layout.total_size - signature_offset < kBlockRefSize) {
        throw std::invalid_argument("PFS signature slot is outside the image");
    }
    if (static_cast<uint64_t>(block) * layout.block_size > layout.total_size ||
        layout.total_size - static_cast<uint64_t>(block) * layout.block_size < hash_size) {
        throw std::invalid_argument("PFS signature source range is outside the image");
    }
    return {kind, block, static_cast<uint64_t>(block) * layout.block_size,
            signature_offset, hash_size};
}

} // namespace

PfsExternalCryptoPlan make_pfs_external_crypto_plan(const PfsExternalLayout& layout) {
    if (layout.block_size != kPfsBlockSize || layout.total_blocks == 0 ||
        layout.total_size != static_cast<uint64_t>(layout.total_blocks) * layout.block_size) {
        throw std::invalid_argument("Crypto plan requires a complete, block-aligned outer PFS layout");
    }
    if ((layout.header.mode & (PfsModeSigned | PfsModeEncrypted)) !=
        (PfsModeSigned | PfsModeEncrypted)) {
        throw std::invalid_argument("Outer PFS crypto plan requires signed and encrypted mode flags");
    }
    if (layout.empty_block != 4 || layout.post_fpt_padding_block != layout.empty_block ||
        layout.empty_block >= layout.total_blocks) {
        throw std::invalid_argument("Unsupported PFS empty-block placement for the LibOrbisPkg XTS profile");
    }
    if (layout.inode_count != 4 || layout.inodes.size() != 4 || layout.inode_blocks != 1) {
        throw std::invalid_argument("Crypto plan currently supports the four-inode, one-inode-block outer-PFS layout");
    }
    if (layout.flat_path_table_blocks == 0 || layout.flat_path_table_blocks > kDirectBlockCount) {
        throw std::invalid_argument("Flat path table exceeds supported direct-signature layout");
    }
    if (layout.indirect_metadata_count > 1) {
        throw std::invalid_argument("Crypto plan currently supports one single-indirect metadata block");
    }

    const auto& super_root = inode_by_number(layout, kOuterPfsRootInode);
    const auto& fpt = inode_by_number(layout, kOuterPfsFptInode);
    const auto& uroot = inode_by_number(layout, kOuterPfsUrootInode);
    const auto& payload = inode_by_number(layout, kOuterPfsPayloadInode);

    if (!super_root.directory || fpt.directory || !uroot.directory || payload.directory) {
        throw std::invalid_argument("Outer-PFS inode types do not match the supported root/FPT/uroot/payload model");
    }
    if (uroot.data_block_count != 1 || payload.data_block_count != layout.payload_data_blocks ||
        payload.data_blocks.size() != payload.data_block_count) {
        throw std::invalid_argument("Outer-PFS data block plan is incomplete");
    }

    PfsExternalCryptoPlan plan;
    plan.excluded_empty_block = layout.empty_block;

    // PfsBuilder pushes uroot data first, then payload blocks in ascending order
    // into data_sigs (a Stack). Enumerating that Stack signs the payload in
    // descending block order and uroot last. Preserve that exact order here.
    std::vector<PfsSignatureJob> data_push_order;
    const uint32_t uroot_block = require_block(
        uroot.serialized_inode.direct[0].block, layout.total_blocks, "uroot data");
    data_push_order.push_back(make_job(PfsSignatureKind::UrootDirectoryData,
        uroot_block, inode_ref_signature_offset(kOuterPfsUrootInode, 0),
        layout.block_size, layout));

    if (layout.payload_data_blocks > kDirectBlockCount && layout.indirect_metadata_count != 1) {
        throw std::invalid_argument("Payload needs an indirect metadata block that is absent from the layout");
    }
    if (layout.payload_data_blocks <= kDirectBlockCount && layout.indirect_metadata_count != 0) {
        throw std::invalid_argument("Layout reserves an unnecessary indirect metadata block");
    }

    if (layout.indirect_metadata_count == 1) {
        const uint32_t indirect_block = require_block(
            payload.serialized_inode.indirect[0].block, layout.total_blocks,
            "payload indirect metadata");
        if (indirect_block != layout.payload_indirect_block ||
            payload.indirect_metadata_blocks.size() != 1 ||
            payload.indirect_metadata_blocks[0] != indirect_block) {
            throw std::invalid_argument("Payload indirect metadata references disagree with the layout");
        }
        const uint32_t indirect_data_entries = layout.payload_data_blocks - kDirectBlockCount;
        if (indirect_data_entries > kPfsIndirectEntriesPerBlock) {
            throw std::length_error("Payload exceeds one PFS single-indirect block");
        }
    }

    for (uint32_t i = 0; i < layout.payload_data_blocks; ++i) {
        const uint32_t actual_block = layout.payload_data_blocks > 0
            ? static_cast<uint32_t>(payload.data_blocks[i]) : 0u;
        if (actual_block >= layout.total_blocks) {
            throw std::invalid_argument("Payload data block lies outside the outer PFS image");
        }
        uint64_t signature_offset = 0;
        if (i < kDirectBlockCount) {
            const uint32_t direct_block = require_block(
                payload.serialized_inode.direct[i].block, layout.total_blocks,
                "payload direct data");
            if (direct_block != actual_block) {
                throw std::invalid_argument("Payload direct block array disagrees with its data-block list");
            }
            signature_offset = inode_ref_signature_offset(kOuterPfsPayloadInode, i);
        } else {
            if (layout.indirect_metadata_count != 1) {
                throw std::invalid_argument("Payload indirect data entry has no metadata block");
            }
            signature_offset = static_cast<uint64_t>(layout.payload_indirect_block) * layout.block_size +
                               static_cast<uint64_t>(i - kDirectBlockCount) * kBlockRefSize;
        }
        data_push_order.push_back(make_job(PfsSignatureKind::PfscPayloadData,
            actual_block, signature_offset, layout.block_size, layout));
    }
    std::reverse(data_push_order.begin(), data_push_order.end());
    plan.data_signatures = std::move(data_push_order);

    // PfsBuilder's final_sigs stack is consumed after data_sigs. Its dependency
    // order is: indirect blocks, FPT, super-root, inode table, PFS header.
    if (layout.indirect_metadata_count == 1) {
        const uint32_t indirect_block = layout.payload_indirect_block;
        plan.final_signatures.push_back(make_job(PfsSignatureKind::IndirectMetadata,
            indirect_block, inode_ref_signature_offset(kOuterPfsPayloadInode, 12),
            layout.block_size, layout));
    }

    for (uint32_t i = layout.flat_path_table_blocks; i-- > 0;) {
        const uint32_t block = require_block(fpt.serialized_inode.direct[i].block,
                                             layout.total_blocks, "flat path table");
        plan.final_signatures.push_back(make_job(PfsSignatureKind::FlatPathTable,
            block, inode_ref_signature_offset(kOuterPfsFptInode, i), layout.block_size, layout));
    }

    const uint32_t super_root_block = require_block(
        super_root.serialized_inode.direct[0].block, layout.total_blocks, "super-root directory");
    plan.final_signatures.push_back(make_job(PfsSignatureKind::SuperRootDirectory,
        super_root_block, inode_ref_signature_offset(kOuterPfsRootInode, 0),
        layout.block_size, layout));

    for (uint32_t i = layout.inode_blocks; i-- > 0;) {
        const uint32_t inode_block = layout.inode_block_start + i;
        if (inode_block >= layout.total_blocks) {
            throw std::invalid_argument("Inode-table block lies outside the outer PFS image");
        }
        const uint64_t signature_offset = kHeaderDinodeBlockRefOffset +
                                          static_cast<uint64_t>(i) * kBlockRefSize;
        plan.final_signatures.push_back(make_job(PfsSignatureKind::InodeTable,
            inode_block, signature_offset, layout.block_size, layout));
    }

    plan.final_signatures.push_back(make_job(PfsSignatureKind::Header, 0,
        kHeaderHmacOffset, kHeaderHmacLength, layout));

    const uint64_t total_sectors = layout.total_size / kXtsSectorSize;
    if ((layout.total_size % kXtsSectorSize) != 0 || total_sectors <= kXtsFirstSector) {
        throw std::invalid_argument("Outer PFS size is not valid for the 0x1000-byte XTS sector schedule");
    }
    plan.xts_sectors.reserve(static_cast<size_t>(total_sectors - kXtsFirstSector));
    for (uint64_t sector = kXtsFirstSector; sector < total_sectors; ++sector) {
        if (sector / (layout.block_size / kXtsSectorSize) == layout.empty_block) {
            continue;
        }
        plan.xts_sectors.push_back({sector, sector * kXtsSectorSize});
    }

    // Basic schedule invariants: header remains plaintext; exactly one full
    // empty block is excluded; all other sectors from block 1 onward are listed.
    if (plan.xts_sectors.empty() || plan.xts_sectors.front().sector_index != kXtsFirstSector) {
        throw std::logic_error("PFS XTS plan does not begin at sector 16");
    }
    for (const auto& sector : plan.xts_sectors) {
        if (sector.byte_offset != sector.sector_index * kXtsSectorSize ||
            sector.sector_index / (layout.block_size / kXtsSectorSize) == layout.empty_block) {
            throw std::logic_error("PFS XTS plan contains an invalid or excluded sector");
        }
    }

    return plan;
}

} // namespace themepkg::pfs
