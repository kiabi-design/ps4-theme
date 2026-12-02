#pragma once

#include "pfs_external_layout.h"
#include "pkg_engine_crypto.h"

#include <string>

namespace themepkg::pfs {

// Encrypts an already HMAC-signed outer-PFS image in place using the
// LibOrbisPkg AES-XTS sector plan. The image is replaced transactionally:
// the original remains intact unless every selected sector is encrypted.
// Call this exactly once, and only after sign_outer_pfs_image_file().
void encrypt_outer_pfs_image_file(const std::string& image_path,
                                  const PfsExternalLayout& layout,
                                  const crypto::Key256& ekpfs);

} // namespace themepkg::pfs
