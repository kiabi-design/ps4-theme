#pragma once

#include "pkg_container_writer.h"
#include "pkg_digest_engine.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

struct PkgCandidateDigestFinalizeReport {
    bool finalized = false;
    std::uint32_t entries_hashed = 0;
    std::uint64_t body_offset = 0;
    std::uint64_t body_size = 0;
    std::uint64_t pfs_offset = 0;
    std::uint64_t pfs_size = 0;
    std::string error;
};

// Finalizes the SHA-256 digest fields of a complete structural candidate.
// Requires the exact serialized plaintext PARAM_SFO and exact LibOrbisPkg
// CreateMajorParamString(). It deliberately does NOT create the RSA header
// signature; callers must run the separate fPKG signature stage afterwards.
PkgCandidateDigestFinalizeReport finalize_theme_pkg_candidate_digests(
    std::vector<std::uint8_t>& pkg,
    const PkgLayoutPlan& layout,
    const ps4theme::pkg::DigestInputs& inputs);

} // namespace themepkg::pkgformat
