#ifndef PS4_THEME_STUDIO_PKG_SPECIAL_ENTRY_ANALYSIS_H
#define PS4_THEME_STUDIO_PKG_SPECIAL_ENTRY_ANALYSIS_H

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pkg {

struct SpecialEntryAnalysisReport {
    bool valid = false;
    std::string error;
    std::vector<std::string> checks;
};

// Read-only analysis of the six plaintext special-entry files extracted from a
// debug/fPKG reference. It does not create entries, encrypt data, or sign RIFs.
SpecialEntryAnalysisReport analyze_special_entry_reference(
    const std::string& extracted_directory,
    const std::string& content_id,
    const std::string& passcode);

} // namespace themepkg::pkg
#endif
