#pragma once

#include "pfs_external_crypto_plan.h"
#include "pkg_engine_crypto.h"

#include <string>

namespace themepkg::pfs {

// Applies the PFS HMAC-SHA256 signature jobs to an already assembled plaintext
// outer-PFS image. The operation is transactional: the original file is kept
// unless every signature has been written successfully.
void sign_outer_pfs_image_file(const std::string& image_path,
                               const PfsExternalLayout& layout,
                               const crypto::Key256& ekpfs);

} // namespace themepkg::pfs
