#include "pkg_special_candidate_pipeline.h"

#include "pkg_special_candidate_integration.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace themepkg::special {
namespace {
constexpr std::uint32_t kRequiredGeneralDigestFlags =
    (1u << 1) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 6);

void put_be32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset > bytes.size() || bytes.size() - offset < 4u)
        throw std::runtime_error("GENERAL_DIGESTS payload is truncated before its flags field.");
    bytes[offset] = static_cast<std::uint8_t>(value >> 24);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 16);
    bytes[offset + 2] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 3] = static_cast<std::uint8_t>(value);
}
} // namespace

themepkg::pkgformat::PkgCandidatePipelineReport
build_finalize_verify_theme_pkg_candidate_with_special_entries(
        const themepkg::pkgformat::PkgCandidateBuildOptions& build_options,
        const ThemeSpecialEntryOptions& special_options,
        const ps4theme::pkg::DigestInputs& digest_inputs,
        std::vector<std::uint8_t>& output_pkg) {
    output_pkg.clear();
    try {
        auto prepared = prepare_theme_candidate_with_special_entries(build_options, special_options);
        const auto general = std::find_if(prepared.plaintext_payloads.begin(),
            prepared.plaintext_payloads.end(), [](const auto& payload) {
                return payload.id == themepkg::pkgformat::kEntryGeneralDigests;
            });
        if (general == prepared.plaintext_payloads.end())
            throw std::runtime_error("GENERAL_DIGESTS payload is missing after special-entry assembly.");
        // These are profile-selection bits, not digest values. The digest
        // finalizer fills the digest slots after the candidate is assembled.
        put_be32(general->bytes, 28u, kRequiredGeneralDigestFlags);
        return themepkg::pkgformat::build_finalize_verify_theme_pkg_candidate(
            prepared, digest_inputs, output_pkg);
    } catch (const std::exception& e) {
        themepkg::pkgformat::PkgCandidatePipelineReport report;
        report.error = e.what();
        output_pkg.clear();
        return report;
    }
}

} // namespace themepkg::special
