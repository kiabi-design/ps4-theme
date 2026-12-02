#include "pkg_candidate_builder.h"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

namespace themepkg::pkgformat {
namespace {

void write_at(std::ostream& out, std::uint64_t offset,
              const std::uint8_t* data, std::size_t size) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))
        throw std::runtime_error("Candidate output range exceeds stream limits.");
    out.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!out) throw std::runtime_error("Could not seek while writing PKG candidate.");
    if (size) out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out) throw std::runtime_error("Failed writing PKG candidate bytes.");
}

void zero_fill(std::ostream& out, std::uint64_t size) {
    const std::array<std::uint8_t, 64u * 1024u> zeros{};
    std::uint64_t offset = 0;
    while (offset < size) {
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(zeros.size(), size - offset));
        write_at(out, offset, zeros.data(), n);
        offset += n;
    }
}

} // namespace

PkgCandidateBuildReport write_theme_pkg_candidate(
        std::ostream& output, const PkgCandidateBuildOptions& options) {
    if (options.content_id.size() != 36)
        throw std::invalid_argument("Content ID must contain exactly 36 characters.");
    if (options.passcode.size() != 32)
        throw std::invalid_argument("PKG passcode must contain exactly 32 characters.");
    if (options.pfs_image.empty())
        throw std::invalid_argument("External PFS image is empty.");

    PkgLayoutConfig config;
    config.content_id = options.content_id;
    config.pfs_image_size = options.pfs_image.size();
    config.body_offset = options.body_offset;
    config.data_alignment = options.data_alignment;
    config.body_alignment = options.body_alignment;

    PkgCandidateBuildReport report;
    report.layout = build_theme_pkg_layout(config, options.entries);
    if (report.layout.package_size > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()))
        throw std::runtime_error("Candidate PKG size exceeds output stream limits.");

    // Deterministic zero initialization reserves header digest/signature bytes,
    // body padding and digest slots. Later stages must finalize these fields.
    zero_fill(output, report.layout.package_size);
    write_at(output, 0, report.layout.header_prefix.data(), report.layout.header_prefix.size());

    PkgEncryptedBodyOptions body_options;
    body_options.content_id = options.content_id;
    body_options.passcode = options.passcode;
    body_options.clear_body_region = true;
    body_options.zero_initialize_missing_digest_table = true;
    report.body = write_theme_pkg_body_with_encryption(
        output, report.layout, options.plaintext_payloads, body_options);

    write_at(output, report.layout.pfs_image_offset,
             options.pfs_image.data(), options.pfs_image.size());
    output.flush();
    if (!output) throw std::runtime_error("Failed flushing completed PKG candidate.");

    report.bytes_written = report.layout.package_size;
    report.digest_fields_finalized = false;
    report.header_signature_finalized = false;
    return report;
}

} // namespace themepkg::pkgformat
