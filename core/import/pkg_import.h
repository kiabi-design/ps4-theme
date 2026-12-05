#pragma once
#include <cstdint>
#include <string>

namespace themepkg::import_pkg {

struct Summary {
    uint32_t files = 0;
    uint64_t bytes = 0;
    std::string title, title_id, content_id;
    bool has_theme_xml = false;
};

// Extracts the theme files of a fake (debug) theme PKG into dest_dir.
// Throws std::runtime_error with a Spanish, user-facing message on failure.
Summary import_theme_pkg(const std::string& pkg_path, const std::string& dest_dir,
                         const std::string& passcode);

} // namespace themepkg::import_pkg
