#pragma once

#include "pkg_candidate_pipeline.h"
#include "pkg_project_payloads.h"
#include "pkg_project_source.h"
#include "pkg_sfo_digest_input.h"
#include "pkg_special_candidate_pipeline.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::special {

struct RealThemeProjectBuildOptions {
    std::string theme_root;
    std::string outer_pfs_path;
    std::string content_id;
    std::string passcode;
    std::vector<std::uint8_t> entitlement_key;
    std::uint64_t max_outer_pfs_bytes = 2ull * 1024ull * 1024ull * 1024ull;
};

struct RealThemeProjectBuildReport {
    bool success = false;
    themepkg::pkgformat::ProjectSourceReport source;
    themepkg::pkgformat::ThemeProjectPkgPayloadReport payloads;
    themepkg::pkgformat::PkgCandidatePipelineReport pipeline;
    ps4theme::pkg::ParamSfoDigestInfo sfo_info;
    std::uint64_t pfs_offset = 0;
    std::uint64_t pfs_bytes = 0;
    std::string error;
};

// Builds a finalized debug fPKG candidate from a real static-theme project
// and its already-built outer PFS image. This does not perform Sony retail
// signing/authenticity verification or guarantee installation on hardware.
RealThemeProjectBuildReport build_finalize_verify_real_theme_project_pkg(
    const RealThemeProjectBuildOptions& options,
    std::vector<std::uint8_t>& output_pkg);

} // namespace themepkg::special
