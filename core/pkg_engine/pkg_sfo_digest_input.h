#ifndef PS4_THEME_STUDIO_PKG_SFO_DIGEST_INPUT_H
#define PS4_THEME_STUDIO_PKG_SFO_DIGEST_INPUT_H

#include "pkg_digest_engine.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ps4theme::pkg {

struct ParamSfoDigestInfo {
    std::uint32_t entry_id = 0;
    std::uint32_t entry_flags1 = 0;
    std::uint32_t entry_offset = 0;
    std::uint32_t entry_size = 0;
    std::size_t serialized_size = 0;
    bool serialized_matches_entry = false;
    std::string major_param_string;
};

// Parses the project's plaintext sce_sys/param.sfo directly (before PKG
// entry encryption), reproduces LibOrbisPkg serialization and MajorParam,
// and rejects the input unless the serialization matches byte-for-byte.
bool build_param_sfo_digest_inputs_from_plaintext(
    const std::uint8_t* sfo_data,
    std::size_t sfo_size,
    DigestInputs* digest_inputs,
    ParamSfoDigestInfo* info,
    std::string* error);

// Reads a UTF-8/UTF-8-special string field from a binary PARAM.SFO using the
// same strict PSF parser used by the digest pipeline. Returns false for a
// missing field, non-string field, malformed SFO, or invalid arguments.
bool read_param_sfo_string_field(
    const std::uint8_t* sfo_data,
    std::size_t sfo_size,
    const std::string& field_name,
    std::string* value,
    std::string* error);

// Extracts the unencrypted PARAM_SFO PKG entry, parses it, and serializes it
// using the same rules as LibOrbisPkg's ParamSfo.Serialize(). The output is
// suitable for DigestInputs and includes the exact CreateMajorParamString().
// Encrypted SFO entries are rejected explicitly; this routine does not decrypt.
bool extract_param_sfo_digest_inputs(
    const std::uint8_t* pkg_data,
    std::size_t pkg_size,
    DigestInputs* digest_inputs,
    ParamSfoDigestInfo* info,
    std::string* error);

} // namespace ps4theme::pkg

#endif // PS4_THEME_STUDIO_PKG_SFO_DIGEST_INPUT_H
