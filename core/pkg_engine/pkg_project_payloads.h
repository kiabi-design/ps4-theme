#pragma once

#include "pkg_body_writer.h"

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

struct ThemeProjectPkgPayloadReport {
    bool valid = false;
    std::vector<PkgBodyPayload> body_payloads;
    std::vector<std::uint8_t> outer_pfs_image;
    std::string outer_pfs_path;
    std::string inner_pfsc_path;
    std::uint64_t param_sfo_bytes = 0;
    std::uint64_t icon0_bytes = 0;
    std::uint64_t pic1_bytes = 0;
    std::uint64_t outer_pfs_bytes = 0;
    std::uint64_t inner_pfsc_bytes = 0;
    std::string error;
};

// Q17: read-only mapping of real project-owned payloads to their PS4 PKG
// entry IDs. It requires the Q15/Q14 source preflight, then loads PARAM.SFO,
// ICON0.PNG, PIC1.PNG and the already-built encrypted outer PFS image.
// Special encrypted system entries are intentionally not synthesized here.
ThemeProjectPkgPayloadReport load_theme_project_pkg_payloads(
    const std::string& theme_root,
    const std::string& gp4_directory = "");

} // namespace themepkg::pkgformat
