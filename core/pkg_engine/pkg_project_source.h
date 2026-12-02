#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

enum class ProjectFileRole {
    InnerPfs,
    ParamSfo,
    Icon0Png,
    Pic1Png,
    ThemeXml
};

struct ProjectSourceFile {
    std::string relative_path;
    std::uint64_t size = 0;
    ProjectFileRole role = ProjectFileRole::InnerPfs;
};

struct ProjectSourceReport {
    bool valid = false;
    std::uint64_t total_bytes = 0;
    std::uint64_t inner_pfs_bytes = 0;
    std::uint32_t file_count = 0;
    bool semantic_validation_passed = false;
    std::uint32_t semantic_png_count = 0;
    std::uint32_t semantic_png_chunks_checked = 0;
    std::uint64_t semantic_png_bytes_checked = 0;
    std::uint64_t semantic_at9_bytes = 0;
    std::vector<ProjectSourceFile> files;
    std::string error;
};

// Read-only preflight of a real PS4 static-theme project directory.
// It inventories source files and validates mandatory metadata/assets without
// modifying the project or constructing GP4/PFS/PKG output.
ProjectSourceReport inspect_theme_project_source(const std::string& theme_root);

} // namespace themepkg::pkgformat
