#pragma once
#include <string>

namespace themepkg {
constexpr int kEngineVersion = 6;

// Writes a real PSF 1.1 binary file to <theme_root>/sce_sys/param.sfo.
// The caller supplies editable project metadata; no placeholder/empty SFO is written.
std::string generate_theme_param_sfo(const std::string& theme_root,
                                     const std::string& title,
                                     const std::string& title_id,
                                     const std::string& content_id,
                                     const std::string& provider);

// Builds a GP4 project for a PS4 system theme. The SFO must already exist and
// must agree with the Content ID stored in the GP4 package node.
std::string generate_theme_gp4(const std::string& theme_root,
                               const std::string& gp4_output,
                               const std::string& content_id);

// Builds the unsigned/unencrypted inner PFS payload used by PS4 system themes.
std::string build_theme_inner_pfs(const std::string& theme_root,
                                  const std::string& pfs_output);

// Builds the internal PFS, wraps it as PFSC, then creates the signed/encrypted
// outer PFS using the theme Content ID and the GP4 default zero passcode.
// This is still an intermediate image, not a complete installable PKG.
std::string build_theme_outer_pfs(const std::string& theme_root,
                                  const std::string& outer_pfs_output,
                                  const std::string& content_id);
}
