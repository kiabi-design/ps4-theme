#pragma once

#include "pkg_body_writer.h"

namespace themepkg::pkgformat {

struct PkgEncryptedBodyOptions {
    std::string content_id;
    std::string passcode;
    bool clear_body_region = true;
    bool zero_initialize_missing_digest_table = true;
};

// Accepts plaintext payloads. Entries whose metadata Encrypted bit is set are
// transformed using the metadata-bound PKG AES-CBC scheme before body write.
// METAS/ENTRY_NAMES/DIGESTS retain the existing body writer's special handling.
PkgBodyWriteReport write_theme_pkg_body_with_encryption(
    std::ostream& output,
    const PkgLayoutPlan& plan,
    const std::vector<PkgBodyPayload>& plaintext_payloads,
    const PkgEncryptedBodyOptions& options);

} // namespace themepkg::pkgformat
