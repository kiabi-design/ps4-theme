#pragma once

#include "pkg_body_encryption_integration.h"

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

struct PkgCandidateBuildOptions {
    std::string content_id;
    std::string passcode;
    std::vector<PkgEntryInput> entries;
    std::vector<PkgBodyPayload> plaintext_payloads;
    std::vector<std::uint8_t> pfs_image;
    std::uint64_t body_offset = kDefaultBodyOffset;
    std::uint64_t data_alignment = kDefaultDataAlignment;
    std::uint64_t body_alignment = kDefaultBodyAlignment;
};

struct PkgCandidateBuildReport {
    PkgLayoutPlan layout;
    PkgBodyWriteReport body;
    std::uint64_t bytes_written = 0;
    bool digest_fields_finalized = false;
    bool header_signature_finalized = false;
};

// Creates a structural/debug candidate only. Digest and RSA/signature areas
// are deliberately left zero; this output is NOT an installable PKG.
PkgCandidateBuildReport write_theme_pkg_candidate(
    std::ostream& output,
    const PkgCandidateBuildOptions& options);

} // namespace themepkg::pkgformat
