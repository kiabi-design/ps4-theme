#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkgformat {

struct SystemEntryAuditItem {
    std::uint32_t id = 0;
    std::uint32_t flags1 = 0;
    std::uint32_t flags2 = 0;
    std::uint32_t data_offset = 0;
    std::uint32_t data_size = 0;
    bool all_zero = false;
};

struct SystemEntryReferenceAudit {
    bool valid = false;
    std::uint64_t package_size = 0;
    std::uint32_t entry_count = 0;
    std::vector<SystemEntryAuditItem> items;
    std::string error;
};

// Audits metadata and payload characteristics only. It never exports key or license bytes.
SystemEntryReferenceAudit audit_theme_system_entries_in_reference_pkg(
    const std::string& pkg_path);

} // namespace themepkg::pkgformat
