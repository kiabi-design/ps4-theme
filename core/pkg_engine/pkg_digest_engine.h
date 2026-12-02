#ifndef PS4_THEME_STUDIO_PKG_DIGEST_ENGINE_H
#define PS4_THEME_STUDIO_PKG_DIGEST_ENGINE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ps4theme::pkg {

struct DigestCheck {
    std::string name;
    bool performed = false;
    bool passed = false;
    std::string detail;
};

struct DigestInputs {
    // Optional plaintext sce_sys/param.sfo bytes, as serialized before PKG entry encryption.
    std::vector<std::uint8_t> param_sfo_plain;

    // Optional exact ASCII string produced by LibOrbisPkg's CreateMajorParamString().
    // It is: "ATTRIBUTE" + value + optional "ATTRIBUTE2" + value +
    // "CATEGORY" + value + "FORMAT" + value + "PUBTOOLVER" + value.
    std::string major_param_string;
};

struct PkgDigestReport {
    bool structure_valid = false;
    std::string error;
    std::uint32_t entry_count = 0;
    std::uint16_t sc_entry_count = 0;
    std::uint64_t body_offset = 0;
    std::uint64_t body_size = 0;
    std::uint64_t pfs_offset = 0;
    std::uint64_t pfs_size = 0;
    std::vector<DigestCheck> checks;

    bool all_performed_checks_passed() const;
    std::size_t passed_count() const;
    std::size_t failed_count() const;
    std::size_t skipped_count() const;
};

// Standard SHA-256. The function accepts nullptr only when size is zero.
void sha256(const std::uint8_t* data, std::size_t size, std::uint8_t out[32]);
std::string sha256_hex(const std::uint8_t* data, std::size_t size);

// Read-only verifier for the PKG container digest fields used by PS4 themes.
// It does not decrypt encrypted entries, verify RSA signatures, or modify the PKG.
PkgDigestReport verify_pkg_digests(
    const std::uint8_t* pkg_data,
    std::size_t pkg_size,
    const DigestInputs* optional_inputs = nullptr);

} // namespace ps4theme::pkg

#endif // PS4_THEME_STUDIO_PKG_DIGEST_ENGINE_H
