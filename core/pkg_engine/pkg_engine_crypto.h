#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::crypto {

using Hash256 = std::array<uint8_t, 32>;
using Key128 = std::array<uint8_t, 16>;
using Key256 = std::array<uint8_t, 32>;

Hash256 sha256(const uint8_t* data, size_t size);
Hash256 hmac_sha256(const uint8_t* key, size_t key_size,
                    const uint8_t* data, size_t data_size);

Hash256 derive_content_key(const std::string& content_id,
                           const std::string& passcode,
                           uint32_t index = 1);

Hash256 derive_pfs_subkey(const Key256& ekpfs,
                          const std::array<uint8_t, 16>& seed,
                          uint32_t index);

void aes128_encrypt_block(const Key128& key, std::array<uint8_t, 16>& block);
void aes128_decrypt_block(const Key128& key, std::array<uint8_t, 16>& block);

struct XtsKeys {
    Key128 tweak_key{};
    Key128 data_key{};
};

XtsKeys derive_pfs_xts_keys(const Key256& ekpfs,
                            const std::array<uint8_t, 16>& seed);
Key256 derive_pfs_sign_key(const Key256& ekpfs,
                           const std::array<uint8_t, 16>& seed);

// AES-XTS sector transform. sector must be a non-empty multiple of 16 bytes.
// The sector number is encoded little-endian, matching LibOrbisPkg 0.5.
void aes128_xts_crypt_sector(std::vector<uint8_t>& sector,
                             uint64_t sector_number,
                             const XtsKeys& keys,
                             bool encrypt);

// Builds the PFSC container expected around the inner PFS in outer PFS.
// Data is stored uncompressed in 64 KiB blocks, matching LibOrbisPkg 0.5.
void write_pfsc_wrapper(const std::string& inner_pfs_path,
                        const std::string& output_pfsc_path);

} // namespace themepkg::crypto
