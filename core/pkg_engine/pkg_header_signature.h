#ifndef PS4_THEME_STUDIO_PKG_HEADER_SIGNATURE_H
#define PS4_THEME_STUDIO_PKG_HEADER_SIGNATURE_H
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
namespace ps4theme::pkg {
struct HeaderSignatureReport {
    bool structure_valid = false;
    bool header_digest_matches = false;
    bool signature_reproduced = false;
    std::string error;
};
// Reproduces LibOrbisPkg 0.5's deterministic fPKG header-signature bytes.
// This is a format-consistency check, NOT Sony authenticity verification.
// Finalizes the 0xFE0 header digest and 0x1000 deterministic fPKG signature
// in-place. Requires a complete PKG-sized buffer (at least 0x1100 bytes).
HeaderSignatureReport finalize_pkg_header_signature(std::vector<std::uint8_t>& pkg_data);
HeaderSignatureReport verify_pkg_header_signature_reproduction(
    const std::uint8_t* pkg_data, std::size_t pkg_size);
}
#endif
