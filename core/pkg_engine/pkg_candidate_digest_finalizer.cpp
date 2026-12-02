#include "pkg_candidate_digest_finalizer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace themepkg::pkgformat {
namespace {
constexpr std::size_t kHeaderDigestOffset = 0xFE0;
constexpr std::size_t kPfsSignedBytes = 0x10000;
constexpr std::uint32_t kDigestContent = 1u << 1;
constexpr std::uint32_t kDigestGame = 1u << 2;
constexpr std::uint32_t kDigestHeader = 1u << 3;
constexpr std::uint32_t kDigestMajorParam = 1u << 5;
constexpr std::uint32_t kDigestParam = 1u << 6;

std::uint16_t be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}
std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}
std::uint64_t be64(const std::uint8_t* p) {
    std::uint64_t v = 0;
    for (unsigned i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}
void hash(const std::uint8_t* p, std::size_t n, std::uint8_t out[32]) {
    ps4theme::pkg::sha256(p, n, out);
}
void require_range(const std::vector<std::uint8_t>& pkg, std::uint64_t off, std::uint64_t len,
                   const char* label) {
    if (off > pkg.size() || len > pkg.size() - static_cast<std::size_t>(off))
        throw std::runtime_error(std::string(label) + " range is outside the candidate PKG.");
}
void hash_concat(const std::vector<std::uint8_t>& pkg,
                 const std::vector<std::pair<std::uint64_t, std::uint64_t>>& ranges,
                 std::uint8_t out[32]) {
    std::vector<std::uint8_t> material;
    std::uint64_t total = 0;
    for (const auto& r : ranges) {
        if (r.second > std::numeric_limits<std::size_t>::max() - total)
            throw std::runtime_error("Digest concatenation size overflow.");
        total += r.second;
    }
    material.reserve(static_cast<std::size_t>(total));
    for (const auto& r : ranges)
        material.insert(material.end(), pkg.begin() + static_cast<std::ptrdiff_t>(r.first),
                        pkg.begin() + static_cast<std::ptrdiff_t>(r.first + r.second));
    hash(material.data(), material.size(), out);
}
} // namespace

PkgCandidateDigestFinalizeReport finalize_theme_pkg_candidate_digests(
        std::vector<std::uint8_t>& pkg, const PkgLayoutPlan& layout,
        const ps4theme::pkg::DigestInputs& inputs) {
    PkgCandidateDigestFinalizeReport report;
    try {
        if (pkg.size() != layout.package_size)
            throw std::runtime_error("Candidate byte length does not match the planned package size.");
        if (pkg.size() < 0x1100u)
            throw std::runtime_error("Candidate is too small for PKG digest/signature fields.");
        if (inputs.param_sfo_plain.empty() || inputs.major_param_string.empty())
            throw std::runtime_error("Exact plaintext PARAM_SFO and MajorParam inputs are required.");
        if (layout.pfs_image_size < kPfsSignedBytes)
            throw std::runtime_error("PFS image must be at least 0x10000 bytes for the signed-range digest.");

        std::unordered_map<std::uint32_t, std::size_t> index;
        for (std::size_t i = 0; i < layout.records.size(); ++i) {
            if (!index.emplace(layout.records[i].id, i).second)
                throw std::runtime_error("Duplicate metadata entry ID in layout plan.");
            require_range(pkg, layout.records[i].data_offset, layout.records[i].data_size, "Metadata entry");
        }
        const auto find = [&](std::uint32_t id) -> const PkgMetaRecord& {
            const auto it = index.find(id);
            if (it == index.end()) throw std::runtime_error("Required digest entry is missing: " + std::to_string(id));
            return layout.records[it->second];
        };
        const auto& digests = find(kEntryDigests);
        const auto& keys = find(kEntryKeys);
        const auto& image_key = find(kEntryImageKey);
        const auto& general = find(kEntryGeneralDigests);
        const auto& metas = find(kEntryMetas);
        const auto& param_sfo = find(kEntryParamSfo);
        if (digests.data_size < layout.records.size() * 32u || general.data_size < 224u)
            throw std::runtime_error("DIGESTS or GENERAL_DIGESTS entry is too small.");
        if (layout.records.empty() || layout.records.front().id != kEntryDigests)
            throw std::runtime_error("DIGESTS must be metadata record zero for this profile.");
        if ((param_sfo.flags1 & 0x80000000u) != 0u)
            throw std::runtime_error("PARAM_SFO entry is encrypted; plaintext digest input cannot be matched safely.");
        if (param_sfo.data_size != inputs.param_sfo_plain.size() ||
            !std::equal(inputs.param_sfo_plain.begin(), inputs.param_sfo_plain.end(),
                        pkg.begin() + param_sfo.data_offset))
            throw std::runtime_error("Supplied serialized PARAM_SFO does not match the unencrypted PKG entry bytes.");
        if (be32(pkg.data() + 0x10) != layout.records.size())
            throw std::runtime_error("Header entry count does not match the layout plan.");
        const std::uint16_t sc_count = be16(pkg.data() + 0x14);
        if (sc_count == 0 || static_cast<std::uint64_t>(sc_count) * 0x20u > metas.data_size)
            throw std::runtime_error("Header SC entry count exceeds the metadata table.");
        require_range(pkg, layout.pfs_image_offset, layout.pfs_image_size, "PFS image");
        if (be64(pkg.data() + 0x410) != layout.pfs_image_offset ||
            be64(pkg.data() + 0x418) != layout.pfs_image_size ||
            be64(pkg.data() + 0x20) != layout.body_offset ||
            be64(pkg.data() + 0x28) != layout.body_size)
            throw std::runtime_error("PKG header ranges do not match the supplied layout plan.");
        if (layout.body_offset > pkg.size() || layout.body_size > pkg.size() - layout.body_offset)
            throw std::runtime_error("Body range is outside the candidate PKG.");

        // PFS digests are part of the serialized header and therefore precede GeneralHeaderDigest.
        std::uint8_t d[32]{};
        hash(pkg.data() + layout.pfs_image_offset, static_cast<std::size_t>(layout.pfs_image_size), d);
        std::copy(d, d + 32, pkg.begin() + 0x440);
        hash(pkg.data() + layout.pfs_image_offset, kPfsSignedBytes, d);
        std::copy(d, d + 32, pkg.begin() + 0x460);

        std::uint8_t* gd = pkg.data() + general.data_offset;
        const std::uint32_t flags = be32(gd + 28);
        const std::uint32_t required_flags = kDigestContent | kDigestGame | kDigestHeader | kDigestMajorParam | kDigestParam;
        if ((flags & required_flags) != required_flags)
            throw std::runtime_error("GENERAL_DIGESTS does not enable all required theme digest fields.");
        hash(inputs.param_sfo_plain.data(), inputs.param_sfo_plain.size(), d);
        std::copy(d, d + 32, gd + 192);
        hash(reinterpret_cast<const std::uint8_t*>(inputs.major_param_string.data()),
             inputs.major_param_string.size(), d);
        std::copy(d, d + 32, gd + 160);
        std::copy(pkg.begin() + 0x440, pkg.begin() + 0x460, gd + 64);

        std::vector<std::uint8_t> content;
        content.insert(content.end(), pkg.begin() + 0x40, pkg.begin() + 0x64);
        content.insert(content.end(), 12u, 0u);
        content.insert(content.end(), pkg.begin() + 0x70, pkg.begin() + 0x78);
        content.insert(content.end(), pkg.begin() + 0x440, pkg.begin() + 0x460);
        content.insert(content.end(), gd + 160, gd + 192);
        hash(content.data(), content.size(), d);
        std::copy(d, d + 32, gd + 32);

        std::vector<std::uint8_t> header_material;
        header_material.insert(header_material.end(), pkg.begin(), pkg.begin() + 0x40);
        header_material.insert(header_material.end(), pkg.begin() + 0x400, pkg.begin() + 0x480);
        hash(header_material.data(), header_material.size(), d);
        std::copy(d, d + 32, gd + 96);

        // Per-entry digests cover the on-disk representation (ciphertext for encrypted entries).
        std::uint8_t* digest_table = pkg.data() + digests.data_offset;
        std::fill(digest_table, digest_table + digests.data_size, 0u);
        for (std::size_t i = 1; i < layout.records.size(); ++i) {
            const auto& m = layout.records[i];
            hash(pkg.data() + m.data_offset, m.data_size, d);
            std::copy(d, d + 32, digest_table + i * 32u);
        }

        hash(digest_table, digests.data_size, d);
        std::copy(d, d + 32, pkg.begin() + 0x140);
        hash(pkg.data() + layout.body_offset, static_cast<std::size_t>(layout.body_size), d);
        std::copy(d, d + 32, pkg.begin() + 0x160);

        // SC_ENTRIES1_HASH: keys + image key + general digests + METAS + DIGESTS.
        hash_concat(pkg, {{keys.data_offset, keys.data_size}, {image_key.data_offset, image_key.data_size},
                          {general.data_offset, general.data_size}, {metas.data_offset, metas.data_size},
                          {digests.data_offset, digests.data_size}}, d);
        std::copy(d, d + 32, pkg.begin() + 0x100);

        // SC_ENTRIES2_HASH: keys + image key + general digests + first sc_count metadata records.
        hash_concat(pkg, {{keys.data_offset, keys.data_size}, {image_key.data_offset, image_key.data_size},
                          {general.data_offset, general.data_size}, {metas.data_offset,
                          static_cast<std::uint64_t>(sc_count) * 0x20u}}, d);
        std::copy(d, d + 32, pkg.begin() + 0x120);

        // The outer header digest is last among digest fields. RSA signature at 0x1000 remains untouched.
        hash(pkg.data(), kHeaderDigestOffset, d);
        std::copy(d, d + 32, pkg.begin() + kHeaderDigestOffset);
        report.finalized = true;
        report.entries_hashed = static_cast<std::uint32_t>(layout.records.size() - 1u);
        report.body_offset = layout.body_offset;
        report.body_size = layout.body_size;
        report.pfs_offset = layout.pfs_image_offset;
        report.pfs_size = layout.pfs_image_size;
        return report;
    } catch (const std::exception& e) {
        report.error = e.what();
        return report;
    }
}

} // namespace themepkg::pkgformat
