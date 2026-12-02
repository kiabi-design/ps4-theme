#include "pkg_real_theme_project_pipeline.h"

#include "pkg_container_writer.h"
#include "pkg_special_candidate_integration.h"
#include "pkg_sfo_digest_input.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace themepkg::special {
namespace {

std::uint64_t read_be64(const std::uint8_t* p) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value = (value << 8U) | p[i];
    return value;
}

void set_project_payload_size(std::vector<themepkg::pkgformat::PkgEntryInput>& entries,
                              std::uint32_t id, std::size_t actual_size,
                              const char* label) {
    // Project-owned assets are variable-length payloads. Their exact byte
    // counts must be reflected in PKG METAS; the reference sizes in
    // make_theme_layout_reference_fixture() are only layout defaults.
    if (actual_size == 0U)
        throw std::runtime_error(std::string(label) + " cannot be empty.");
    if (actual_size > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error(std::string(label) + " exceeds the PKG 32-bit metadata size limit.");

    auto it = std::find_if(entries.begin(), entries.end(),
        [id](const auto& entry) { return entry.id == id; });
    if (it == entries.end())
        throw std::runtime_error(std::string("System-theme metadata entry is missing for ") + label + ".");
    if (std::find_if(std::next(it), entries.end(),
        [id](const auto& entry) { return entry.id == id; }) != entries.end())
        throw std::runtime_error(std::string("Duplicate system-theme metadata entry for ") + label + ".");

    it->data_size = static_cast<std::uint64_t>(actual_size);
}

} // namespace

RealThemeProjectBuildReport build_finalize_verify_real_theme_project_pkg(
        const RealThemeProjectBuildOptions& options,
        std::vector<std::uint8_t>& output_pkg) {
    RealThemeProjectBuildReport report;
    output_pkg.clear();
    try {
        if (options.theme_root.empty()) throw std::runtime_error("Theme project directory is empty.");
        if (options.outer_pfs_path.empty()) throw std::runtime_error("Outer PFS path is empty.");
        if (options.content_id.size() != 36U) throw std::runtime_error("Content ID must contain exactly 36 ASCII characters.");
        if (options.passcode.size() != 32U) throw std::runtime_error("Passcode must contain exactly 32 ASCII characters.");
        if (!options.entitlement_key.empty() && options.entitlement_key.size() != 16U)
            throw std::runtime_error("Entitlement key must be empty or exactly 16 bytes.");

        report.source = themepkg::pkgformat::inspect_theme_project_source(options.theme_root);
        if (!report.source.valid)
            throw std::runtime_error("Project preflight failed: " + report.source.error);

        const std::filesystem::path requested_outer_path(options.outer_pfs_path);
        const std::filesystem::path gp4_directory = requested_outer_path.parent_path();
        if (gp4_directory.empty())
            throw std::runtime_error("Outer PFS path must include its GP4 output directory.");
        report.payloads = themepkg::pkgformat::load_theme_project_pkg_payloads(
            options.theme_root, gp4_directory.string());
        if (!report.payloads.valid)
            throw std::runtime_error("Project payload loading failed: " + report.payloads.error);

        // Q17 discovers the unique *_outer.pfs under GP4. Require the explicit
        // Q11 path to identify that exact file so a stale/alternate PFS cannot
        // silently enter the candidate.
        std::error_code path_ec;
        const auto requested_outer = std::filesystem::weakly_canonical(
            std::filesystem::path(options.outer_pfs_path), path_ec);
        if (path_ec)
            throw std::runtime_error("Cannot resolve the requested outer PFS path.");
        path_ec.clear();
        const auto mapped_outer = std::filesystem::weakly_canonical(
            std::filesystem::path(report.payloads.outer_pfs_path), path_ec);
        if (path_ec || requested_outer != mapped_outer)
            throw std::runtime_error("OUTER_PFS must point to the unique GP4 *_outer.pfs mapped from this project.");

        const auto& payloads = report.payloads.body_payloads;
        const auto find_payload = [&](std::uint32_t id) -> const std::vector<std::uint8_t>& {
            const auto it = std::find_if(payloads.begin(), payloads.end(),
                [id](const auto& item) { return item.id == id; });
            if (it == payloads.end())
                throw std::runtime_error("A mandatory real project payload is missing from Q17 mapping.");
            if (std::find_if(std::next(it), payloads.end(),
                [id](const auto& item) { return item.id == id; }) != payloads.end())
                throw std::runtime_error("Q17 returned a duplicate project payload entry ID.");
            return it->bytes;
        };

        auto entries = themepkg::pkgformat::make_theme_layout_reference_fixture();
        const auto& param_sfo = find_payload(themepkg::pkgformat::kEntryParamSfo);
        const auto& icon0_png = find_payload(themepkg::pkgformat::kEntryIcon0Png);
        const auto& pic1_png = find_payload(themepkg::pkgformat::kEntryPic1Png);

        // The project's binary PARAM.SFO is the identity source of truth. Never
        // combine a real theme's payloads with a test/default Content ID supplied
        // by a caller or test harness.
        std::string sfo_content_id;
        std::string sfo_title_id;
        std::string sfo_identity_error;
        if (!ps4theme::pkg::read_param_sfo_string_field(
                param_sfo.data(), param_sfo.size(), "CONTENT_ID",
                &sfo_content_id, &sfo_identity_error)) {
            throw std::runtime_error("Cannot read CONTENT_ID from project PARAM.SFO: " + sfo_identity_error);
        }
        if (!ps4theme::pkg::read_param_sfo_string_field(
                param_sfo.data(), param_sfo.size(), "TITLE_ID",
                &sfo_title_id, &sfo_identity_error)) {
            throw std::runtime_error("Cannot read TITLE_ID from project PARAM.SFO: " + sfo_identity_error);
        }
        if (sfo_content_id != options.content_id) {
            throw std::runtime_error(
                "Content ID mismatch: requested PKG identity differs from project PARAM.SFO CONTENT_ID. "
                "Regenerate PARAM.SFO from the current project identity before packaging.");
        }
        if (sfo_content_id.size() != 36U || sfo_title_id.size() != 9U ||
            sfo_content_id.compare(7U, 9U, sfo_title_id) != 0) {
            throw std::runtime_error(
                "Project PARAM.SFO CONTENT_ID and TITLE_ID do not identify the same theme.");
        }

        // Q26: these three entries come from the user's project and are not
        // required to have the same compressed byte lengths as the MIMI
        // reference fixture. Keep the semantic checks (PSF parser, PNG
        // signature/CRC/IHDR and exact dimensions) and write the real lengths
        // into each PKG metadata record before layout/digest generation.
        set_project_payload_size(entries, themepkg::pkgformat::kEntryParamSfo,
                                 param_sfo.size(), "PARAM_SFO");
        set_project_payload_size(entries, themepkg::pkgformat::kEntryIcon0Png,
                                 icon0_png.size(), "ICON0_PNG");
        set_project_payload_size(entries, themepkg::pkgformat::kEntryPic1Png,
                                 pic1_png.size(), "PIC1_PNG");
        if (report.payloads.outer_pfs_image.empty())
            throw std::runtime_error("Outer PFS image is empty.");
        if (report.payloads.outer_pfs_image.size() > options.max_outer_pfs_bytes)
            throw std::runtime_error("Outer PFS image exceeds the configured Q11 size limit.");

        themepkg::pkgformat::PkgCandidateBuildOptions base;
        base.content_id = options.content_id;
        base.passcode = options.passcode;
        base.entries = std::move(entries);
        base.pfs_image = report.payloads.outer_pfs_image;
        base.plaintext_payloads = payloads;

        ThemeSpecialEntryOptions special;
        special.content_id = options.content_id;
        special.passcode = options.passcode;
        special.entitlement_key = options.entitlement_key;

        // First create an unsigned structural candidate so the existing SFO
        // parser supplies the exact serialized bytes and MajorParam string.
        std::ostringstream preliminary(std::ios::binary | std::ios::out);
        const auto structural = write_theme_candidate_with_special_entries(preliminary, base, special);
        if (structural.bytes_written == 0U || !preliminary.good())
            throw std::runtime_error("Preliminary structural candidate could not be written.");
        const std::string preliminary_string = preliminary.str();
        std::vector<std::uint8_t> preliminary_bytes(preliminary_string.begin(), preliminary_string.end());
        ps4theme::pkg::DigestInputs digest_inputs;
        std::string sfo_error;
        if (!ps4theme::pkg::extract_param_sfo_digest_inputs(
                preliminary_bytes.data(), preliminary_bytes.size(), &digest_inputs,
                &report.sfo_info, &sfo_error))
            throw std::runtime_error("PARAM.SFO digest-input extraction failed: " + sfo_error);
        if (digest_inputs.param_sfo_plain != param_sfo)
            throw std::runtime_error("PARAM.SFO bytes changed during structural candidate assembly.");

        report.pipeline = build_finalize_verify_theme_pkg_candidate_with_special_entries(
            base, special, digest_inputs, output_pkg);
        if (!report.pipeline.built || !report.pipeline.digests_finalized ||
            !report.pipeline.header_signature_finalized ||
            !report.pipeline.digest_verification_passed ||
            !report.pipeline.header_signature_verification_passed) {
            throw std::runtime_error("Final candidate pipeline failed: " + report.pipeline.error);
        }

        constexpr std::size_t kPfsOffsetField = 0x410U;
        constexpr std::size_t kPfsSizeField = 0x418U;
        if (output_pkg.size() < kPfsSizeField + 8U)
            throw std::runtime_error("Final PKG is truncated before its PFS location fields.");
        report.pfs_offset = read_be64(output_pkg.data() + kPfsOffsetField);
        report.pfs_bytes = read_be64(output_pkg.data() + kPfsSizeField);
        if (report.pfs_offset > output_pkg.size() || report.pfs_bytes > output_pkg.size() - report.pfs_offset)
            throw std::runtime_error("Final PKG PFS range is outside the package.");
        if (report.pfs_bytes != report.payloads.outer_pfs_image.size() ||
            std::memcmp(output_pkg.data() + static_cast<std::size_t>(report.pfs_offset),
                        report.payloads.outer_pfs_image.data(), report.payloads.outer_pfs_image.size()) != 0)
            throw std::runtime_error("Final PKG outer PFS differs from the source image byte-for-byte.");

        report.success = true;
        return report;
    } catch (const std::exception& e) {
        output_pkg.clear();
        report.success = false;
        report.error = e.what();
        return report;
    } catch (...) {
        output_pkg.clear();
        report.success = false;
        report.error = "Unknown native error while building the real theme project candidate.";
        return report;
    }
}

} // namespace themepkg::special
