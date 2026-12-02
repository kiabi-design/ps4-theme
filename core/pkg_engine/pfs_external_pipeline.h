#pragma once

#include "pfs_external_layout.h"
#include "pkg_engine_crypto.h"

#include <cstdint>
#include <string>

namespace themepkg::pfs {

struct PfsExternalBuildResult {
    PfsExternalLayout layout;
    uint64_t pfsc_source_size = 0;
    uint64_t bytes_written = 0;
    bool hmac_signed = false;
    bool aes_xts_encrypted = false;
};

// Builds a complete encrypted outer-PFS image from a PFSC file. The PFSC is
// streamed into a staging image, HMAC signatures are applied in LibOrbisPkg
// dependency order, then AES-XTS is applied to the planned sectors. The final
// output path is published only after all three phases succeed; an existing
// output is preserved on failure. This is an outer-PFS image, not a complete
// installable PKG and this function is not yet wired into JNI/Android UI.
PfsExternalBuildResult build_signed_encrypted_outer_pfs_image_from_file(
    const std::string& output_path,
    const std::string& input_pfsc_path,
    const crypto::Key256& ekpfs);

// Development-only unencrypted outer-PFS pipeline retained for byte-layout
// tests and diagnostics. It does not produce an installable image.
PfsExternalBuildResult build_outer_pfs_image_from_file(
    const std::string& output_path,
    const std::string& input_pfsc_path);

} // namespace themepkg::pfs
