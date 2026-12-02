#include "pkg_special_candidate_integration.h"

#include "pkg_container_writer.h"

#include <array>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace themepkg::special {
namespace {
using themepkg::pkgformat::PkgEntryInput;
using themepkg::pkgformat::PkgBodyPayload;

struct ExpectedSpecial {
    std::uint32_t id;
    std::uint32_t flags1;
    std::uint32_t flags2;
    std::uint32_t size;
    const char* name;
};

constexpr std::array<ExpectedSpecial, 6> kExpected{{
    {themepkg::pkgformat::kEntryKeys,          0x60000000u, 0x00000000u, 0x0800u, "KEYS"},
    {themepkg::pkgformat::kEntryImageKey,      0xE0000000u, 0x00003000u, 0x0100u, "IMAGE_KEY"},
    {themepkg::pkgformat::kEntryGeneralDigests,0x60000000u, 0x00000000u, 0x0180u, "GENERAL_DIGESTS"},
    {themepkg::pkgformat::kEntryLicenseDat,     0x80000000u, 0x00003000u, 0x0400u, "LICENSE_DAT"},
    {themepkg::pkgformat::kEntryLicenseInfo,    0x80000000u, 0x00002000u, 0x0200u, "LICENSE_INFO"},
    {themepkg::pkgformat::kEntryPsReservedDat,  0x00000000u, 0x00000000u, 0x2000u, "PSRESERVED_DAT"}
}};

void validate_metadata(const std::vector<PkgEntryInput>& entries) {
    std::map<std::uint32_t, const PkgEntryInput*> by_id;
    for (const auto& entry : entries) {
        if (!by_id.emplace(entry.id, &entry).second)
            throw std::invalid_argument("Duplicate PKG metadata entry ID.");
    }
    for (const auto& expected : kExpected) {
        const auto found = by_id.find(expected.id);
        if (found == by_id.end())
            throw std::invalid_argument(std::string("Missing required special metadata entry: ") + expected.name);
        const auto& actual = *found->second;
        if (actual.flags1 != expected.flags1 || actual.flags2 != expected.flags2)
            throw std::invalid_argument(std::string("Special metadata flags do not match reference profile: ") + expected.name);
        if (actual.data_size != expected.size)
            throw std::invalid_argument(std::string("Special metadata size does not match reference profile: ") + expected.name);
        if (!actual.name.empty())
            throw std::invalid_argument(std::string("Internal special entry must not have a filename: ") + expected.name);
    }
}

} // namespace

themepkg::pkgformat::PkgCandidateBuildOptions prepare_theme_candidate_with_special_entries(
        const themepkg::pkgformat::PkgCandidateBuildOptions& base,
        const ThemeSpecialEntryOptions& special_options) {
    if (base.content_id != special_options.content_id)
        throw std::invalid_argument("Candidate and special-entry Content IDs must match.");
    if (base.passcode != special_options.passcode)
        throw std::invalid_argument("Candidate and special-entry passcodes must match.");

    validate_metadata(base.entries);

    std::set<std::uint32_t> existing_payload_ids;
    for (const auto& payload : base.plaintext_payloads) {
        if (!existing_payload_ids.insert(payload.id).second)
            throw std::invalid_argument("Duplicate payload ID in base candidate inputs.");
    }
    for (const auto& expected : kExpected) {
        if (existing_payload_ids.count(expected.id) != 0)
            throw std::invalid_argument(std::string("Special payload already supplied by caller: ") + expected.name);
    }

    auto result = base;
    auto generated = assemble_theme_special_entry_payloads(special_options);
    if (generated.size() != kExpected.size())
        throw std::runtime_error("Special-entry assembler did not return exactly six payloads.");
    for (std::size_t i = 0; i < kExpected.size(); ++i) {
        if (generated[i].id != kExpected[i].id || generated[i].bytes.size() != kExpected[i].size)
            throw std::runtime_error(std::string("Special-entry assembler order, ID, or size mismatch: ") + kExpected[i].name);
        result.plaintext_payloads.push_back(std::move(generated[i]));
    }
    return result;
}

themepkg::pkgformat::PkgCandidateBuildReport write_theme_candidate_with_special_entries(
        std::ostream& output,
        const themepkg::pkgformat::PkgCandidateBuildOptions& base,
        const ThemeSpecialEntryOptions& special_options) {
    const auto prepared = prepare_theme_candidate_with_special_entries(base, special_options);
    return themepkg::pkgformat::write_theme_pkg_candidate(output, prepared);
}

} // namespace themepkg::special
