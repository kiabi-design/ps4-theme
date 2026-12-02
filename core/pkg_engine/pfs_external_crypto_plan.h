#pragma once

#include "pfs_external_layout.h"

#include <cstdint>
#include <vector>

namespace themepkg::pfs {

enum class PfsSignatureKind : uint8_t {
    UrootDirectoryData,
    PfscPayloadData,
    IndirectMetadata,
    FlatPathTable,
    SuperRootDirectory,
    InodeTable,
    Header,
};

struct PfsSignatureJob {
    PfsSignatureKind kind = PfsSignatureKind::PfscPayloadData;
    uint32_t block_index = 0;
    uint64_t source_offset = 0;
    uint64_t signature_offset = 0;
    uint32_t hash_size = 0;
};

struct PfsXtsSectorJob {
    uint64_t sector_index = 0;
    uint64_t byte_offset = 0;
};

struct PfsExternalCryptoPlan {
    uint32_t pfs_block_size = kPfsBlockSize;
    uint32_t xts_sector_size = 0x1000;
    uint32_t first_xts_sector = 16;
    uint32_t excluded_empty_block = 4;
    bool sign_before_encrypt = true;
    std::vector<PfsSignatureJob> data_signatures;
    // Ordered in the dependency order used by LibOrbisPkg's final_sigs stack.
    std::vector<PfsSignatureJob> final_signatures;
    std::vector<PfsXtsSectorJob> xts_sectors;
};

// Creates an execution plan only. It does not calculate HMACs or modify/encrypt
// the PFS image. Data-block signatures are ordered before final metadata
// signatures; XTS sectors follow the LibOrbisPkg 0x1000-byte sector schedule.
PfsExternalCryptoPlan make_pfs_external_crypto_plan(const PfsExternalLayout& layout);

} // namespace themepkg::pfs
