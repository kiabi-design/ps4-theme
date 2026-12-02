#pragma once

#include "pfs_external_layout.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pfs {

// Streams the unencrypted outer-PFS image one 64 KiB block at a time.
// Unlike write_outer_pfs_image_file(), this does not allocate a second
// buffer equal to the complete outer image. Returns bytes written.
uint64_t write_outer_pfs_image_file_streaming(
    const std::string& output_path,
    const PfsExternalLayout& layout,
    const std::vector<uint8_t>& pfsc_payload);

} // namespace themepkg::pfs
