#pragma once

#include "pfs_external_layout.h"

#include <cstdint>
#include <vector>

namespace themepkg::pfs {

// Builds the outer PFS image in memory from a previously calculated layout
// and the complete PFSC file bytes. All unassigned/reserved bytes are zero.
// This stage deliberately leaves HMAC signatures and AES-XTS encryption zero/off.
std::vector<uint8_t> build_outer_pfs_image(
    const PfsExternalLayout& layout,
    const std::vector<uint8_t>& pfsc_payload);

} // namespace themepkg::pfs
