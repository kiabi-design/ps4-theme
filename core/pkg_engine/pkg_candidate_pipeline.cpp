#include "pkg_candidate_pipeline.h"

#include "pkg_project_payloads.h"
#include "pkg_sfo_digest_input.h"

#include <algorithm>
#include <map>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace themepkg::pkgformat {
namespace {

void copy_candidate_report(const PkgCandidatePipelineReport& from,
                           PkgCandidatePipelineReport& to) {
    to.built = from.built;
    to.digests_finalized = from.digests_finalized;
    to.header_signature_finalized = from.header_signature_finalized;
    to.digest_verification_passed = from.digest_verification_passed;
    to.header_signature_verification_passed = from.header_signature_verification_passed;
    to.bytes_written = from.bytes_written;
    to.entries_hashed = from.entries_hashed;
    to.digest_checks_passed = from.digest_checks_passed;
    to.digest_checks_failed = from.digest_checks_failed;
    to.digest_checks_skipped = from.digest_checks_skipped;
    to.error = from.error;
}

const PkgBodyPayload& find_payload(const std::vector<PkgBodyPayload>& payloads,
                                   std::uint32_t id) {
    const auto it = std::find_if(payloads.begin(), payloads.end(),
        [id](const PkgBodyPayload& payload) { return payload.id == id; });
    if (it == payloads.end())
        throw std::runtime_error("Project mapper did not return required PKG payload ID " +
                                 std::to_string(id) + ".");
    return *it;
}

} // namespace

PkgCandidatePipelineReport build_finalize_verify_theme_pkg_candidate(
        const PkgCandidateBuildOptions& build_options,
        const ps4theme::pkg::DigestInputs& digest_inputs,
        std::vector<std::uint8_t>& output_pkg) {
    PkgCandidatePipelineReport report;
    output_pkg.clear();
    try {
        std::ostringstream stream(std::ios::binary | std::ios::out);
        const auto built = write_theme_pkg_candidate(stream, build_options);
        const std::string raw = stream.str();
        if (raw.size() != built.layout.package_size || raw.size() != built.bytes_written)
            throw std::runtime_error("Candidate builder returned an inconsistent byte length.");
        output_pkg.assign(raw.begin(), raw.end());
        report.built = true;
        report.bytes_written = output_pkg.size();

        const auto digest_finalized = finalize_theme_pkg_candidate_digests(
            output_pkg, built.layout, digest_inputs);
        if (!digest_finalized.finalized)
            throw std::runtime_error("Digest finalization failed: " + digest_finalized.error);
        report.digests_finalized = true;
        report.entries_hashed = digest_finalized.entries_hashed;

        const auto signature_finalized = ps4theme::pkg::finalize_pkg_header_signature(output_pkg);
        if (!signature_finalized.structure_valid || !signature_finalized.header_digest_matches ||
            !signature_finalized.signature_reproduced)
            throw std::runtime_error("Header signature finalization failed: " + signature_finalized.error);
        report.header_signature_finalized = true;

        const auto digest_verified = ps4theme::pkg::verify_pkg_digests(
            output_pkg.data(), output_pkg.size(), &digest_inputs);
        report.digest_checks_passed = digest_verified.passed_count();
        report.digest_checks_failed = digest_verified.failed_count();
        report.digest_checks_skipped = digest_verified.skipped_count();
        if (!digest_verified.structure_valid || !digest_verified.all_performed_checks_passed())
            throw std::runtime_error("Final candidate failed digest verification: " + digest_verified.error);
        report.digest_verification_passed = true;

        const auto signature_verified = ps4theme::pkg::verify_pkg_header_signature_reproduction(
            output_pkg.data(), output_pkg.size());
        if (!signature_verified.structure_valid || !signature_verified.header_digest_matches ||
            !signature_verified.signature_reproduced)
            throw std::runtime_error("Final candidate failed header signature verification: " + signature_verified.error);
        report.header_signature_verification_passed = true;
        return report;
    } catch (const std::exception& e) {
        report.error = e.what();
        output_pkg.clear();
        return report;
    }
}

PkgCandidatePipelineReport build_finalize_verify_theme_pkg_candidate_from_project(
        const std::string& theme_root,
        const PkgCandidateBuildOptions& build_options,
        const ps4theme::pkg::DigestInputs& digest_inputs,
        std::vector<std::uint8_t>& output_pkg) {
    PkgCandidatePipelineReport report;
    output_pkg.clear();
    const ProjectSourceReport source = inspect_theme_project_source(theme_root);
    if (!source.valid || !source.semantic_validation_passed) {
        report.error = "Project source preflight rejected candidate build: " +
            (source.error.empty() ? std::string("semantic validation did not pass.") : source.error);
        return report;
    }
    report.source_preflight_passed = true;
    report.source_project_bytes = source.total_bytes;
    report.source_project_files = source.file_count;
    report.source_png_files = source.semantic_png_count;
    report.source_png_chunks_checked = source.semantic_png_chunks_checked;
    report.source_at9_bytes = source.semantic_at9_bytes;
    report.candidate_pipeline_started = true;
    const auto built = build_finalize_verify_theme_pkg_candidate(
        build_options, digest_inputs, output_pkg);
    copy_candidate_report(built, report);
    return report;
}

PkgCandidatePipelineReport build_finalize_verify_theme_pkg_candidate_from_real_project(
        const std::string& theme_root,
        const PkgCandidateBuildOptions& build_options,
        const ps4theme::pkg::DigestInputs& digest_inputs,
        std::vector<std::uint8_t>& output_pkg) {
    PkgCandidatePipelineReport report;
    output_pkg.clear();
    // Retained in the public signature for source compatibility. Q22 no
    // longer trusts caller-supplied SFO digest inputs for real projects.
    (void)digest_inputs;
    try {
        // Keep Q15/Q14 as the first gate. No candidate builder is reached if
        // inventory or semantic validation fails.
        const ProjectSourceReport source = inspect_theme_project_source(theme_root);
        if (!source.valid || !source.semantic_validation_passed)
            throw std::runtime_error("Q15/Q14 project preflight rejected candidate build: " +
                (source.error.empty() ? std::string("semantic validation did not pass.") : source.error));
        report.source_preflight_passed = true;
        report.source_project_bytes = source.total_bytes;
        report.source_project_files = source.file_count;
        report.source_png_files = source.semantic_png_count;
        report.source_png_chunks_checked = source.semantic_png_chunks_checked;
        report.source_at9_bytes = source.semantic_at9_bytes;

        // Q17 performs its own mandatory preflight and maps the exact project
        // bytes. This intentionally rechecks the source immediately before
        // mapping so the pipeline never consumes a stale preflight result.
        auto mapped = load_theme_project_pkg_payloads(theme_root);
        if (!mapped.valid)
            throw std::runtime_error("Q17 real-project payload mapping failed: " + mapped.error);
        if (mapped.body_payloads.size() != 3u || mapped.outer_pfs_image.empty())
            throw std::runtime_error("Q17 mapper returned an incomplete project payload set.");
        // Validate unique metadata IDs and exact source sizes before mutating
        // the candidate options or entering the builder.
        std::map<std::uint32_t, std::uint64_t> metadata_sizes;
        for (const auto& entry : build_options.entries) {
            if (!metadata_sizes.emplace(entry.id, entry.data_size).second)
                throw std::runtime_error("Candidate metadata contains a duplicate entry ID.");
        }
        for (const auto& payload : mapped.body_payloads) {
            auto meta = metadata_sizes.find(payload.id);
            if (meta == metadata_sizes.end())
                throw std::runtime_error("Candidate metadata is missing mapped project entry ID " +
                                         std::to_string(payload.id) + ".");
            const bool project_owned = payload.id == kEntryParamSfo ||
                                       payload.id == kEntryIcon0Png ||
                                       payload.id == kEntryPic1Png;
            if (!project_owned)
                throw std::runtime_error("Q17 returned an unexpected project-owned PKG payload ID " +
                                         std::to_string(payload.id) + ".");
            if (payload.bytes.empty() || payload.bytes.size() > std::numeric_limits<std::uint32_t>::max())
                throw std::runtime_error("Mapped project payload is empty or exceeds the PKG 32-bit metadata size limit.");

            // The fixture's sizes describe the MIMI reference package. For
            // project-owned PARAM.SFO/ICON0/PIC1, the source bytes are the
            // authority. Synchronize METAS sizes before the generic builder
            // performs its strict metadata/payload equality checks.
            meta->second = static_cast<std::uint64_t>(payload.bytes.size());
        }

        PkgCandidateBuildOptions real_options = build_options;
        for (auto& entry : real_options.entries) {
            const auto actual_size = metadata_sizes.find(entry.id);
            if (actual_size != metadata_sizes.end()) entry.data_size = actual_size->second;
        }
        std::map<std::uint32_t, std::size_t> existing_payload_counts;
        for (const auto& payload : real_options.plaintext_payloads)
            ++existing_payload_counts[payload.id];
        for (const auto& mapped_payload : mapped.body_payloads) {
            const auto count = existing_payload_counts.find(mapped_payload.id);
            if (count != existing_payload_counts.end() && count->second > 1u)
                throw std::runtime_error("Candidate input contains duplicate placeholders for mapped project entry ID " +
                                         std::to_string(mapped_payload.id) + ".");
        }
        real_options.plaintext_payloads.erase(
            std::remove_if(real_options.plaintext_payloads.begin(), real_options.plaintext_payloads.end(),
                [&](const PkgBodyPayload& payload) {
                    return metadata_sizes.count(payload.id) != 0u &&
                        (payload.id == kEntryParamSfo || payload.id == kEntryIcon0Png ||
                         payload.id == kEntryPic1Png);
                }), real_options.plaintext_payloads.end());
        for (auto& payload : mapped.body_payloads)
            real_options.plaintext_payloads.push_back(std::move(payload));
        real_options.pfs_image = std::move(mapped.outer_pfs_image);

        // Q22: make the real project SFO the single source of truth for all
        // SFO-dependent digests. Parse it, reproduce LibOrbisPkg serialization,
        // and require byte-for-byte identity before the candidate builder starts.
        const auto& project_sfo = find_payload(
            real_options.plaintext_payloads, kEntryParamSfo).bytes;
        ps4theme::pkg::DigestInputs real_digest_inputs;
        ps4theme::pkg::ParamSfoDigestInfo sfo_info;
        std::string sfo_error;
        if (!ps4theme::pkg::build_param_sfo_digest_inputs_from_plaintext(
                project_sfo.data(), project_sfo.size(),
                &real_digest_inputs, &sfo_info, &sfo_error))
            throw std::runtime_error("Q22 project PARAM.SFO digest preflight failed: " + sfo_error);
        if (!sfo_info.serialized_matches_entry ||
            sfo_info.serialized_size != project_sfo.size() ||
            real_digest_inputs.param_sfo_plain != project_sfo)
            throw std::runtime_error("Q22 project PARAM.SFO is not byte-identical to the LibOrbisPkg-compatible serialization.");
        report.project_sfo_digest_preflight_passed = true;
        report.project_major_param_string = sfo_info.major_param_string;

        report.project_payloads_mapped = true;
        report.project_outer_pfs_mapped = true;
        report.project_param_sfo_bytes = mapped.param_sfo_bytes;
        report.project_icon0_bytes = mapped.icon0_bytes;
        report.project_pic1_bytes = mapped.pic1_bytes;
        report.project_outer_pfs_bytes = mapped.outer_pfs_bytes;
        report.project_inner_pfsc_bytes = mapped.inner_pfsc_bytes;

        report.candidate_pipeline_started = true;
        const auto built = build_finalize_verify_theme_pkg_candidate(
            real_options, real_digest_inputs, output_pkg);
        copy_candidate_report(built, report);
        return report;
    } catch (const std::exception& e) {
        report.error = e.what();
        output_pkg.clear();
        report.candidate_pipeline_started = false;
        report.built = false;
        report.digests_finalized = false;
        report.header_signature_finalized = false;
        report.digest_verification_passed = false;
        report.header_signature_verification_passed = false;
        report.bytes_written = 0;
        return report;
    } catch (...) {
        report.error = "Unknown native error while building a real-project PKG candidate.";
        output_pkg.clear();
        report.candidate_pipeline_started = false;
        report.built = false;
        report.bytes_written = 0;
        return report;
    }
}

} // namespace themepkg::pkgformat
