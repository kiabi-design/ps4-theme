#pragma once
#include <cstdint>
#include <string>
namespace themepkg::pfs {
struct RealProjectPfsValidationReport {
    bool valid = false;
    uint32_t hmac_checks = 0;
    uint32_t xts_sectors = 0;
    uint32_t pfsc_sectors = 0;
    uint64_t outer_bytes = 0;
    uint64_t pfsc_bytes = 0;
    uint64_t inner_pfs_bytes = 0;
    std::string error;
};
RealProjectPfsValidationReport validate_real_theme_pfs_chain(
    const std::string& outer_pfs_path,
    const std::string& pfsc_path,
    const std::string& inner_pfs_path,
    const std::string& content_id,
    const std::string& passcode);
}
