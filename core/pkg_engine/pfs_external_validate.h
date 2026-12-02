#pragma once

#include <cstdint>
#include <vector>

namespace themepkg::pfs {

struct PfsImageValidationSummary {
    uint32_t total_blocks = 0;
    uint32_t payload_blocks = 0;
    uint32_t indirect_entries = 0;
    uint32_t indirect_block = 0;
    uint32_t uroot_block = 0;
    uint32_t payload_start_block = 0;
    uint64_t pfsc_size = 0;
    uint64_t inner_pfs_size = 0;
};

// Parses the serialized image as raw bytes. This verifier intentionally does
// not consume PfsHeader, DinodeS32, PfsExternalLayout, or their serializers.
// The expected PFSC bytes are supplied independently for exact payload checks.
PfsImageValidationSummary validate_outer_pfs_image_bytes(
    const std::vector<uint8_t>& image,
    const std::vector<uint8_t>& expected_pfsc);

} // namespace themepkg::pfs
