#pragma once

#include "pfs_external_layout.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pfs {

// Writes a complete, unencrypted outer-PFS image to a filesystem path.
// The image is assembled and validated in memory before the destination is
// opened. Returns the exact number of bytes written. On failure, throws.
uint64_t write_outer_pfs_image_file(
    const std::string& output_path,
    const PfsExternalLayout& layout,
    const std::vector<uint8_t>& pfsc_payload);

} // namespace themepkg::pfs
