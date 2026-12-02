#pragma once

#include "pfs_external_layout.h"

#include <cstdint>
#include <string>

namespace themepkg::pfs {

// Builds the unencrypted outer-PFS image while reading the complete PFSC
// payload directly from input_path. The PFSC is copied through one 64 KiB
// working block; it is never loaded into a full-size vector.
// The destination is published only after the temporary output is complete.
// Returns the exact outer-image byte count. Throws on any validation or I/O
// error. Input and output must not identify the same existing file.
uint64_t write_outer_pfs_image_file_streaming_from_file(
    const std::string& output_path,
    const std::string& input_pfsc_path,
    const PfsExternalLayout& layout);

} // namespace themepkg::pfs
