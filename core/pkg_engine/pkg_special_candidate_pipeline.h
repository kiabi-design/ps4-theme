#pragma once

#include "pkg_candidate_pipeline.h"
#include "pkg_special_entries_assembler.h"

namespace themepkg::special {

// Full pipeline for a system-theme candidate: assemble six special entries,
// build the encrypted body, finalize all digest fields, finalize deterministic
// debug fPKG header bytes, then independently verify both layers.
// This is not Sony retail signing/authenticity verification.
themepkg::pkgformat::PkgCandidatePipelineReport
build_finalize_verify_theme_pkg_candidate_with_special_entries(
    const themepkg::pkgformat::PkgCandidateBuildOptions& build_options,
    const ThemeSpecialEntryOptions& special_options,
    const ps4theme::pkg::DigestInputs& digest_inputs,
    std::vector<std::uint8_t>& output_pkg);

} // namespace themepkg::special
