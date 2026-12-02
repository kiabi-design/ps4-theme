#pragma once

#include "pkg_container_writer.h"

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

namespace themepkg {
namespace pkgformat {

// Bytes for one PKG entry in its on-disk representation. For entries whose
// metadata marks them encrypted, the caller must provide ciphertext already.
// This module deliberately does not derive keys or encrypt/decrypt entries.
struct PkgBodyPayload {
    uint32_t id = 0;
    std::vector<uint8_t> bytes;
};

struct PkgBodyWriteOptions {
    // Clear [body_offset, body_offset + body_size) before writing payloads.
    // Keep enabled for deterministic output and to guarantee zero padding.
    bool clear_body_region = true;

    // DIGESTS is created as a zero-filled table when not supplied by the caller.
    // Set false to require an explicit DIGESTS payload.
    bool zero_initialize_missing_digest_table = true;
};

struct PkgBodyWriteReport {
    uint32_t entries_written = 0;
    uint64_t payload_bytes_written = 0;
    uint64_t body_padding_bytes = 0;
    uint64_t body_offset = 0;
    uint64_t body_size = 0;
    uint64_t body_end = 0;
};

// Writes only the PKG body, using absolute offsets from the beginning of the
// output stream. METAS and ENTRY_NAMES are generated from PkgLayoutPlan.
// DIGESTS is caller-supplied or initialized to zero. Every other entry needs
// exactly one payload whose byte count equals its metadata DataSize.
//
// The stream must be seekable and writable. The function does not write the
// PKG header, PFS image, digests, encrypted transformations, or RSA signature.
PkgBodyWriteReport write_theme_pkg_body(
    std::ostream& output,
    const PkgLayoutPlan& plan,
    const std::vector<PkgBodyPayload>& payloads,
    const PkgBodyWriteOptions& options = {});

} // namespace pkgformat
} // namespace themepkg
