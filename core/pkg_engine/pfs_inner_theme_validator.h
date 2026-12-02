#pragma once
#include <cstdint>
#include <string>
namespace themepkg::pfs {
struct InnerThemeValidationReport {
    bool valid = false;
    uint32_t inode_count = 0;
    uint32_t directory_count = 0;
    uint32_t file_count = 0;
    uint32_t flat_path_entries = 0;
    uint64_t extracted_bytes = 0;
    uint64_t compared_bytes = 0;
    std::string error;
};
InnerThemeValidationReport validate_inner_theme_pfs_against_project(
    const std::string& inner_pfs_path, const std::string& project_root);
}
