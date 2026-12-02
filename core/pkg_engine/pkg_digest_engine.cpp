#include "pkg_digest_engine.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace ps4theme::pkg {
namespace {

constexpr std::size_t kMinimumPkgHeader = 0x1100;
constexpr std::size_t kHeaderDigestOffset = 0xFE0;
constexpr std::size_t kMetaRecordSize = 0x20;
constexpr std::size_t kPfsSignedDigestSize = 0x10000;
constexpr std::uint32_t kEntryDigests = 0x00000001;
constexpr std::uint32_t kEntryKeys = 0x00000010;
constexpr std::uint32_t kEntryImageKey = 0x00000020;
constexpr std::uint32_t kEntryGeneralDigests = 0x00000080;
constexpr std::uint32_t kEntryMetas = 0x00000100;
constexpr std::uint32_t kDigestContent = 1U << 1;
constexpr std::uint32_t kDigestGame = 1U << 2;
constexpr std::uint32_t kDigestHeader = 1U << 3;
constexpr std::uint32_t kDigestMajorParam = 1U << 5;
constexpr std::uint32_t kDigestParam = 1U << 6;
constexpr std::uint32_t kContentTypeGd = 0x1A;
constexpr std::uint32_t kContentTypeAc = 0x1B;
constexpr std::uint32_t kContentFlagGdAc = 0x02000000;

constexpr std::array<std::uint32_t, 64> kShaK = {{
    0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
    0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
    0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
    0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
    0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
    0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
    0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
    0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U
}};

inline std::uint32_t rotr(std::uint32_t x, unsigned n) {
    return (x >> n) | (x << (32U - n));
}

class Sha256State {
public:
    Sha256State() : state_{{
        0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,
        0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U
    }} {}

    void update(const std::uint8_t* input, std::size_t len) {
        if (len == 0) return;
        std::size_t offset = 0;
        total_bytes_ += static_cast<std::uint64_t>(len);
        if (buffer_size_ != 0) {
            const std::size_t take = std::min(len, 64U - buffer_size_);
            std::memcpy(buffer_.data() + buffer_size_, input, take);
            buffer_size_ += take;
            offset += take;
            if (buffer_size_ == 64U) {
                transform(buffer_.data());
                buffer_size_ = 0;
            }
        }
        while (len - offset >= 64U) {
            transform(input + offset);
            offset += 64U;
        }
        if (offset < len) {
            buffer_size_ = len - offset;
            std::memcpy(buffer_.data(), input + offset, buffer_size_);
        }
    }

    void finish(std::uint8_t out[32]) {
        const std::uint64_t bit_length = total_bytes_ * 8U;
        buffer_[buffer_size_++] = 0x80U;
        if (buffer_size_ > 56U) {
            std::fill(buffer_.begin() + static_cast<std::ptrdiff_t>(buffer_size_), buffer_.end(), 0U);
            transform(buffer_.data());
            buffer_size_ = 0;
        }
        std::fill(buffer_.begin() + static_cast<std::ptrdiff_t>(buffer_size_), buffer_.begin() + 56, 0U);
        for (std::size_t i = 0; i < 8; ++i) {
            buffer_[63U - i] = static_cast<std::uint8_t>(bit_length >> (i * 8U));
        }
        transform(buffer_.data());
        for (std::size_t i = 0; i < state_.size(); ++i) {
            out[i * 4U] = static_cast<std::uint8_t>(state_[i] >> 24U);
            out[i * 4U + 1U] = static_cast<std::uint8_t>(state_[i] >> 16U);
            out[i * 4U + 2U] = static_cast<std::uint8_t>(state_[i] >> 8U);
            out[i * 4U + 3U] = static_cast<std::uint8_t>(state_[i]);
        }
    }

private:
    void transform(const std::uint8_t block[64]) {
        std::uint32_t w[64]{};
        for (std::size_t i = 0; i < 16; ++i) {
            const std::size_t p = i * 4U;
            w[i] = (static_cast<std::uint32_t>(block[p]) << 24U) |
                   (static_cast<std::uint32_t>(block[p + 1U]) << 16U) |
                   (static_cast<std::uint32_t>(block[p + 2U]) << 8U) |
                   static_cast<std::uint32_t>(block[p + 3U]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15U], 7U) ^ rotr(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
            const std::uint32_t s1 = rotr(w[i - 2U], 17U) ^ rotr(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
            w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
        }
        std::uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        std::uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t s1 = rotr(e, 6U) ^ rotr(e, 11U) ^ rotr(e, 25U);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = h + s1 + ch + kShaK[i] + w[i];
            const std::uint32_t s0 = rotr(a, 2U) ^ rotr(a, 13U) ^ rotr(a, 22U);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + maj;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }

    std::array<std::uint32_t, 8> state_;
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffer_size_ = 0;
    std::uint64_t total_bytes_ = 0;
};

bool range_ok(std::uint64_t offset, std::uint64_t length, std::size_t total) {
    return offset <= static_cast<std::uint64_t>(total) &&
           length <= static_cast<std::uint64_t>(total) - offset;
}

std::uint16_t read_be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8U) | p[1]);
}

std::uint32_t read_be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24U) |
           (static_cast<std::uint32_t>(p[1]) << 16U) |
           (static_cast<std::uint32_t>(p[2]) << 8U) |
           static_cast<std::uint32_t>(p[3]);
}

std::uint64_t read_be64(const std::uint8_t* p) {
    return (static_cast<std::uint64_t>(read_be32(p)) << 32U) | read_be32(p + 4U);
}

void hash_range(const std::uint8_t* data, std::uint64_t offset, std::uint64_t length, std::uint8_t out[32]) {
    sha256(data + static_cast<std::size_t>(offset), static_cast<std::size_t>(length), out);
}

bool equal_32(const std::uint8_t* a, const std::uint8_t* b) {
    return std::memcmp(a, b, 32U) == 0;
}

std::string hex_32(const std::uint8_t* bytes) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < 32U; ++i) out << std::setw(2) << static_cast<unsigned>(bytes[i]);
    return out.str();
}

void add_check(PkgDigestReport& report, const std::string& name, bool passed, const std::string& detail) {
    report.checks.push_back(DigestCheck{name, true, passed, detail});
}

void add_skipped(PkgDigestReport& report, const std::string& name, const std::string& detail) {
    report.checks.push_back(DigestCheck{name, false, false, detail});
}

struct MetaRecord {
    std::uint32_t id = 0;
    std::uint32_t name_offset = 0;
    std::uint32_t flags1 = 0;
    std::uint32_t flags2 = 0;
    std::uint32_t data_offset = 0;
    std::uint32_t data_size = 0;
};

bool find_unique_meta(const std::vector<MetaRecord>& metas, std::uint32_t id, std::size_t* index) {
    bool found = false;
    for (std::size_t i = 0; i < metas.size(); ++i) {
        if (metas[i].id == id) {
            if (found) return false;
            found = true;
            *index = i;
        }
    }
    return found;
}

} // namespace

void sha256(const std::uint8_t* data, std::size_t size, std::uint8_t out[32]) {
    Sha256State state;
    if (size != 0U && data != nullptr) state.update(data, size);
    state.finish(out);
}

std::string sha256_hex(const std::uint8_t* data, std::size_t size) {
    std::uint8_t digest[32]{};
    sha256(data, size, digest);
    return hex_32(digest);
}

bool PkgDigestReport::all_performed_checks_passed() const {
    if (!structure_valid) return false;
    for (const auto& check : checks) if (check.performed && !check.passed) return false;
    return true;
}

std::size_t PkgDigestReport::passed_count() const {
    return static_cast<std::size_t>(std::count_if(checks.begin(), checks.end(), [](const DigestCheck& c) { return c.performed && c.passed; }));
}

std::size_t PkgDigestReport::failed_count() const {
    return static_cast<std::size_t>(std::count_if(checks.begin(), checks.end(), [](const DigestCheck& c) { return c.performed && !c.passed; }));
}

std::size_t PkgDigestReport::skipped_count() const {
    return static_cast<std::size_t>(std::count_if(checks.begin(), checks.end(), [](const DigestCheck& c) { return !c.performed; }));
}

PkgDigestReport verify_pkg_digests(const std::uint8_t* pkg_data, std::size_t pkg_size, const DigestInputs* optional_inputs) {
    PkgDigestReport report;
    if (pkg_data == nullptr) {
        report.error = "PKG buffer is null.";
        return report;
    }
    if (pkg_size < kMinimumPkgHeader) {
        report.error = "PKG is truncated: minimum header/signature area is missing.";
        return report;
    }
    static constexpr std::uint8_t kMagic[4] = {0x7FU, 'C', 'N', 'T'};
    if (std::memcmp(pkg_data, kMagic, sizeof(kMagic)) != 0) {
        report.error = "Invalid PKG magic; expected 7F 43 4E 54 (7fCNT).";
        return report;
    }

    const std::uint32_t entry_count = read_be32(pkg_data + 0x10U);
    const std::uint16_t sc_entry_count = read_be16(pkg_data + 0x14U);
    const std::uint32_t meta_table_offset = read_be32(pkg_data + 0x18U);
    const std::uint32_t main_entry_data_size = read_be32(pkg_data + 0x1CU);
    const std::uint64_t body_offset = read_be64(pkg_data + 0x20U);
    const std::uint64_t body_size = read_be64(pkg_data + 0x28U);
    const std::uint32_t drm_type = read_be32(pkg_data + 0x70U);
    const std::uint32_t content_type = read_be32(pkg_data + 0x74U);
    const std::uint32_t content_flags = read_be32(pkg_data + 0x78U);
    const std::uint64_t pfs_offset = read_be64(pkg_data + 0x410U);
    const std::uint64_t pfs_size = read_be64(pkg_data + 0x418U);
    const std::uint64_t declared_package_size = read_be64(pkg_data + 0x430U);

    report.entry_count = entry_count;
    report.sc_entry_count = sc_entry_count;
    report.body_offset = body_offset;
    report.body_size = body_size;
    report.pfs_offset = pfs_offset;
    report.pfs_size = pfs_size;

    if (entry_count == 0U || entry_count > 4096U) {
        report.error = "Invalid or unsupported metadata entry count.";
        return report;
    }
    const std::uint64_t meta_table_size = static_cast<std::uint64_t>(entry_count) * kMetaRecordSize;
    if (!range_ok(meta_table_offset, meta_table_size, pkg_size)) {
        report.error = "Metadata table points outside the PKG.";
        return report;
    }
    if (body_size == 0U || !range_ok(body_offset, body_size, pkg_size)) {
        report.error = "Body range is empty or points outside the PKG.";
        return report;
    }
    if (declared_package_size != 0U && declared_package_size > pkg_size) {
        report.error = "Declared package_size exceeds the available PKG bytes.";
        return report;
    }
    if (pfs_size != 0U && !range_ok(pfs_offset, pfs_size, pkg_size)) {
        report.error = "PFS image range points outside the PKG.";
        return report;
    }
    if (pfs_size != 0U && pfs_offset < body_offset + body_size) {
        report.error = "PFS image overlaps the PKG body.";
        return report;
    }

    std::vector<MetaRecord> metas;
    metas.reserve(entry_count);
    for (std::uint32_t i = 0; i < entry_count; ++i) {
        const std::uint8_t* p = pkg_data + meta_table_offset + static_cast<std::size_t>(i) * kMetaRecordSize;
        MetaRecord m;
        m.id = read_be32(p);
        m.name_offset = read_be32(p + 4U);
        m.flags1 = read_be32(p + 8U);
        m.flags2 = read_be32(p + 12U);
        m.data_offset = read_be32(p + 16U);
        m.data_size = read_be32(p + 20U);
        if (!range_ok(m.data_offset, m.data_size, pkg_size)) {
            report.error = "A metadata record points outside the PKG (index " + std::to_string(i) + ").";
            return report;
        }
        metas.push_back(m);
    }

    std::size_t digest_index = 0, keys_index = 0, image_key_index = 0, general_index = 0, metas_index = 0;
    if (!find_unique_meta(metas, kEntryDigests, &digest_index) ||
        !find_unique_meta(metas, kEntryKeys, &keys_index) ||
        !find_unique_meta(metas, kEntryImageKey, &image_key_index) ||
        !find_unique_meta(metas, kEntryGeneralDigests, &general_index) ||
        !find_unique_meta(metas, kEntryMetas, &metas_index)) {
        report.error = "Required SC metadata entries are missing or duplicated.";
        return report;
    }
    if (digest_index != 0U) {
        report.error = "Unsupported digest table order: .digests must be metadata record 0.";
        return report;
    }
    const MetaRecord& digest_meta = metas[digest_index];
    const MetaRecord& keys_meta = metas[keys_index];
    const MetaRecord& image_key_meta = metas[image_key_index];
    const MetaRecord& general_meta = metas[general_index];
    const MetaRecord& metas_meta = metas[metas_index];

    if (metas_meta.data_offset != meta_table_offset || metas_meta.data_size < meta_table_size) {
        report.error = "Header metadata-table pointer does not match the METAS entry.";
        return report;
    }
    const std::uint64_t body_end = body_offset + body_size;
    for (std::size_t i = 0; i < metas.size(); ++i) {
        const std::uint64_t entry_start = metas[i].data_offset;
        const std::uint64_t entry_end = entry_start + metas[i].data_size;
        if (entry_start < body_offset || entry_end > body_end) {
            report.error = "A metadata entry is not wholly contained in the PKG body (index " + std::to_string(i) + ").";
            return report;
        }
    }

    if (digest_meta.data_size < entry_count * 32U) {
        report.error = "Digest table is shorter than entry_count * 32.";
        return report;
    }
    if (general_meta.data_size < 224U) {
        report.error = "GENERAL_DIGESTS entry is too small for the base digest layout.";
        return report;
    }
    if (sc_entry_count == 0U || static_cast<std::uint64_t>(sc_entry_count) * kMetaRecordSize > metas_meta.data_size) {
        report.error = "sc_entry_count exceeds the stored metadata table length.";
        return report;
    }

    report.structure_valid = true;
    add_check(report, "PKG structure", true, "Header, body, PFS range, metadata records and required SC entries are in range.");

    // Header digest: SHA256(PKG[0 .. 0xFE0)). Signature bytes are intentionally not verified here.
    std::uint8_t digest[32]{};
    hash_range(pkg_data, 0U, kHeaderDigestOffset, digest);
    add_check(report, "Header digest (0xFE0)", equal_32(digest, pkg_data + kHeaderDigestOffset),
              "SHA-256 over bytes [0, 0xFE0). Stored value at 0xFE0.");

    if (pfs_size != 0U) {
        if (pfs_size < kPfsSignedDigestSize) {
            add_skipped(report, "PFS signed digest", "PFS image is smaller than 0x10000 bytes; LibOrbisPkg's fixed signed range cannot be calculated safely.");
        } else {
            hash_range(pkg_data, pfs_offset, kPfsSignedDigestSize, digest);
            add_check(report, "PFS signed digest", equal_32(digest, pkg_data + 0x460U), "SHA-256 over the first 0x10000 bytes of the outer PFS.");
        }
        hash_range(pkg_data, pfs_offset, pfs_size, digest);
        add_check(report, "PFS image digest", equal_32(digest, pkg_data + 0x440U), "SHA-256 over the complete outer PFS image.");
    } else {
        add_skipped(report, "PFS signed digest", "Package has no PFS image.");
        add_skipped(report, "PFS image digest", "Package has no PFS image.");
    }

    // Per-entry digests. Entry 0 is .digests itself and is the all-zero sentinel in LibOrbisPkg.
    const std::uint8_t* digest_table = pkg_data + digest_meta.data_offset;
    bool zero_sentinel = true;
    for (std::size_t i = 0; i < 32U; ++i) zero_sentinel = zero_sentinel && digest_table[i] == 0U;
    add_check(report, "Digest table sentinel[0]", zero_sentinel, "The first 32-byte digest slot is reserved for the .digests entry and should be zero.");
    bool all_entry_digests_match = true;
    std::size_t mismatched_entries = 0;
    for (std::size_t i = 1; i < metas.size(); ++i) {
        hash_range(pkg_data, metas[i].data_offset, metas[i].data_size, digest);
        if (!equal_32(digest, digest_table + i * 32U)) {
            all_entry_digests_match = false;
            ++mismatched_entries;
        }
    }
    add_check(report, "Per-entry digests", all_entry_digests_match,
              all_entry_digests_match ? "All metadata entries 1..N-1 match their SHA-256 slots." :
              std::to_string(mismatched_entries) + " metadata entry digest(s) do not match.");

    hash_range(pkg_data, digest_meta.data_offset, digest_meta.data_size, digest);
    add_check(report, "Digest table hash", equal_32(digest, pkg_data + 0x140U), "SHA-256 over the complete .digests entry.");

    hash_range(pkg_data, body_offset, body_size, digest);
    add_check(report, "Body digest", equal_32(digest, pkg_data + 0x160U), "SHA-256 over the complete body range from header offsets 0x20/0x28.");

    // SC_ENTRIES1_HASH = ENTRY_KEYS + IMAGE_KEY + GENERAL_DIGESTS + METAS + DIGESTS.
    Sha256State sc1;
    const MetaRecord* sc1_entries[] = {&keys_meta, &image_key_meta, &general_meta, &metas_meta, &digest_meta};
    std::uint64_t sc1_size = 0;
    for (const MetaRecord* m : sc1_entries) {
        sc1.update(pkg_data + m->data_offset, m->data_size);
        sc1_size += m->data_size;
    }
    sc1.finish(digest);
    add_check(report, "SC entries 1 hash", equal_32(digest, pkg_data + 0x100U),
              "Hash of ENTRY_KEYS, IMAGE_KEY, GENERAL_DIGESTS, METAS and DIGESTS in that order.");
    add_check(report, "SC entries 1 size", sc1_size == main_entry_data_size,
              "Concatenated SC entries size=" + std::to_string(sc1_size) + ", header main_ent_data_size=" + std::to_string(main_entry_data_size) + ".");

    // SC_ENTRIES2_HASH uses sc_entry_count * 0x20 bytes from the front of METAS.
    Sha256State sc2;
    sc2.update(pkg_data + keys_meta.data_offset, keys_meta.data_size);
    sc2.update(pkg_data + image_key_meta.data_offset, image_key_meta.data_size);
    sc2.update(pkg_data + general_meta.data_offset, general_meta.data_size);
    const std::size_t metas_sc_size = static_cast<std::size_t>(sc_entry_count) * kMetaRecordSize;
    sc2.update(pkg_data + metas_meta.data_offset, metas_sc_size);
    sc2.finish(digest);
    add_check(report, "SC entries 2 hash", equal_32(digest, pkg_data + 0x120U),
              "Hash of ENTRY_KEYS, IMAGE_KEY, GENERAL_DIGESTS and the first sc_entry_count metadata records.");

    // General digest entry has a fixed base map: content, game, header, system, major-param, param.
    const std::uint8_t* gd = pkg_data + general_meta.data_offset;
    const std::uint32_t digest_flags = read_be32(gd + 28U);
    if ((digest_flags & kDigestHeader) != 0U) {
        Sha256State header_state;
        header_state.update(pkg_data, 64U);
        header_state.update(pkg_data + 0x400U, 128U);
        header_state.finish(digest);
        add_check(report, "General header digest", equal_32(digest, gd + 96U),
                  "SHA-256 over serialized header ranges [0,0x40) and [0x400,0x480).");
    } else {
        add_skipped(report, "General header digest", "HeaderDigest flag is not set in GENERAL_DIGESTS.");
    }
    if ((digest_flags & kDigestGame) != 0U && pfs_size != 0U) {
        add_check(report, "General game digest", equal_32(pkg_data + 0x440U, gd + 64U), "GENERAL_DIGESTS GameDigest must equal the header PFS image digest.");
    } else {
        add_skipped(report, "General game digest", "GameDigest flag is unset or the package has no PFS image.");
    }

    if (optional_inputs != nullptr && !optional_inputs->param_sfo_plain.empty()) {
        sha256(optional_inputs->param_sfo_plain.data(), optional_inputs->param_sfo_plain.size(), digest);
        if ((digest_flags & kDigestParam) != 0U) {
            add_check(report, "General param.sfo digest", equal_32(digest, gd + 192U), "SHA-256 of caller-supplied plaintext serialized param.sfo.");
        } else {
            add_skipped(report, "General param.sfo digest", "ParamDigest flag is not set in GENERAL_DIGESTS.");
        }
    } else {
        add_skipped(report, "General param.sfo digest", "Requires plaintext serialized param.sfo; the PKG entry may be encrypted.");
    }

    bool have_major = optional_inputs != nullptr && !optional_inputs->major_param_string.empty();
    std::uint8_t major_digest[32]{};
    if (have_major) {
        sha256(reinterpret_cast<const std::uint8_t*>(optional_inputs->major_param_string.data()),
               optional_inputs->major_param_string.size(), major_digest);
        if ((digest_flags & kDigestMajorParam) != 0U) {
            add_check(report, "General major-param digest", equal_32(major_digest, gd + 160U), "SHA-256 of the exact LibOrbisPkg CreateMajorParamString() ASCII string.");
        } else {
            add_skipped(report, "General major-param digest", "MajorParamDigest flag is not set in GENERAL_DIGESTS.");
        }
        if ((digest_flags & kDigestContent) != 0U) {
            std::vector<std::uint8_t> content_material;
            content_material.reserve(36U + 12U + 4U + 4U + 32U + 32U);
            content_material.insert(content_material.end(), pkg_data + 0x40U, pkg_data + 0x64U);
            content_material.insert(content_material.end(), 12U, 0U);
            for (int shift = 24; shift >= 0; shift -= 8) content_material.push_back(static_cast<std::uint8_t>(drm_type >> shift));
            for (int shift = 24; shift >= 0; shift -= 8) content_material.push_back(static_cast<std::uint8_t>(content_type >> shift));
            if (content_type == kContentTypeAc || content_type == kContentTypeGd || (content_flags & kContentFlagGdAc) != 0U) {
                content_material.insert(content_material.end(), pkg_data + 0x440U, pkg_data + 0x460U);
            }
            content_material.insert(content_material.end(), major_digest, major_digest + 32U);
            sha256(content_material.data(), content_material.size(), digest);
            add_check(report, "General content digest", equal_32(digest, gd + 32U), "LibOrbisPkg ContentDigest sequence including ID, DRM/content type, PFS digest when applicable, and major-param digest.");
        } else {
            add_skipped(report, "General content digest", "ContentDigest flag is not set in GENERAL_DIGESTS.");
        }
    } else {
        add_skipped(report, "General major-param digest", "Requires exact CreateMajorParamString() produced from the plaintext param.sfo values.");
        add_skipped(report, "General content digest", "Requires the major-param string to calculate ContentDigest.");
    }

    add_skipped(report, "RSA header signature", "Not verified: requires the correct PKG signing public-key workflow. This module does not sign or authenticate packages.");
    add_skipped(report, "Encrypted entry plaintext digests", "Encrypted entry bytes are checked against the raw entry digest table; decryption and plaintext SFO validation require the matching key material.");

    return report;
}

} // namespace ps4theme::pkg
