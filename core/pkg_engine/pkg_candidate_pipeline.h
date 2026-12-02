#pragma once

#include "pkg_candidate_builder.h"
#include "pkg_candidate_digest_finalizer.h"
#include "pkg_digest_engine.h"
#include "pkg_header_signature.h"
#include "pkg_project_source.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

struct PkgCandidatePipelineReport {
    bool source_preflight_passed = false;
    bool candidate_pipeline_started = false;
    bool project_payloads_mapped = false;
    bool project_outer_pfs_mapped = false;
    bool project_sfo_digest_preflight_passed = false;
    bool built = false;
    bool digests_finalized = false;
    bool header_signature_finalized = false;
    bool digest_verification_passed = false;
    bool header_signature_verification_passed = false;
    std::uint64_t source_project_bytes = 0;
    std::uint32_t source_project_files = 0;
    std::uint32_t source_png_files = 0;
    std::uint32_t source_png_chunks_checked = 0;
    std::uint64_t source_at9_bytes = 0;
    std::uint64_t project_param_sfo_bytes = 0;
    std::uint64_t project_icon0_bytes = 0;
    std::uint64_t project_pic1_bytes = 0;
    std::uint64_t project_outer_pfs_bytes = 0;
    std::uint64_t project_inner_pfsc_bytes = 0;
    std::string project_major_param_string;
    std::uint64_t bytes_written = 0;
    std::uint32_t entries_hashed = 0;
    std::size_t digest_checks_passed = 0;
    std::size_t digest_checks_failed = 0;
    std::size_t digest_checks_skipped = 0;
    std::string error;
};

// Runs the complete in-memory candidate pipeline. The returned bytes are a
// structurally/digest-consistent debug fPKG candidate; this does not establish
// Sony retail authenticity or guarantee PS4 installation.
PkgCandidatePipelineReport build_finalize_verify_theme_pkg_candidate(
    const PkgCandidateBuildOptions& build_options,
    const ps4theme::pkg::DigestInputs& digest_inputs,
    std::vector<std::uint8_t>& output_pkg);

// Q16: source/semantic gate around the existing candidate pipeline. This
// overload does not map project assets into PKG payloads.
PkgCandidatePipelineReport build_finalize_verify_theme_pkg_candidate_from_project(
    const std::string& theme_root,
    const PkgCandidateBuildOptions& build_options,
    const ps4theme::pkg::DigestInputs& digest_inputs,
    std::vector<std::uint8_t>& output_pkg);

// Q18: map the real project's PARAM.SFO, ICON0.PNG, PIC1.PNG and encrypted
// outer PFS into the candidate. Existing caller-supplied system payloads
// (KEYS, IMAGE_KEY, licenses and PS_RESERVED_DAT) are retained unchanged as
// plaintext inputs and processed by the existing body-encryption stage.
// Q22 derives both PARAM.SFO digest inputs directly from the real project's
// plaintext sce_sys/param.sfo; caller-provided SFO digest inputs are ignored.
PkgCandidatePipelineReport build_finalize_verify_theme_pkg_candidate_from_real_project(
    const std::string& theme_root,
    const PkgCandidateBuildOptions& build_options,
    const ps4theme::pkg::DigestInputs& digest_inputs,
    std::vector<std::uint8_t>& output_pkg);

} // namespace themepkg::pkgformat
