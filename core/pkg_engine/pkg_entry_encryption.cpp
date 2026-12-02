#include "pkg_entry_encryption.h"
#include "pkg_engine_crypto.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace ps4theme::pkg {
namespace {
void put_be32(std::uint8_t* out, std::uint32_t value) {
    out[0] = static_cast<std::uint8_t>(value >> 24);
    out[1] = static_cast<std::uint8_t>(value >> 16);
    out[2] = static_cast<std::uint8_t>(value >> 8);
    out[3] = static_cast<std::uint8_t>(value);
}

std::vector<std::uint8_t> transform(const std::vector<std::uint8_t>& input,
                                    const EntryMetaForEncryption& meta,
                                    const std::string& content_id,
                                    const std::string& passcode,
                                    bool encrypt) {
    if ((meta.flags1 & 0x80000000u) == 0)
        throw std::invalid_argument("PKG metadata does not mark this entry as encrypted.");
    const std::uint32_t key_index = (meta.flags2 & 0xF000u) >> 12;
    if (key_index > 6u)
        throw std::invalid_argument("PKG entry key index is outside the supported 0..6 range.");
    if (input.empty() || (input.size() % 16u) != 0)
        throw std::invalid_argument("Encrypted PKG entry length must be a non-zero multiple of 16 bytes.");
    if (meta.data_size != 0 && meta.data_size != input.size())
        throw std::invalid_argument("PKG metadata data_size does not match the entry buffer length.");

    const auto meta_bytes = serialize_entry_meta(meta);
    const auto content_key = themepkg::crypto::derive_content_key(content_id, passcode, key_index);
    std::vector<std::uint8_t> seed(meta_bytes);
    seed.insert(seed.end(), content_key.begin(), content_key.end());
    const auto iv_key = themepkg::crypto::sha256(seed.data(), seed.size());

    themepkg::crypto::Key128 aes_key{};
    std::array<std::uint8_t, 16> chain{};
    // LibOrbisPkg: AES key = SHA256(meta || content-key)[16..31], IV = [0..15].
    std::copy(iv_key.begin() + 16, iv_key.end(), aes_key.begin());
    std::copy(iv_key.begin(), iv_key.begin() + 16, chain.begin());

    std::vector<std::uint8_t> output(input.size());
    for (std::size_t offset = 0; offset < input.size(); offset += 16) {
        std::array<std::uint8_t, 16> block{};
        std::copy(input.begin() + static_cast<std::ptrdiff_t>(offset),
                  input.begin() + static_cast<std::ptrdiff_t>(offset + 16), block.begin());
        if (encrypt) {
            for (std::size_t i = 0; i < 16; ++i) block[i] ^= chain[i];
            themepkg::crypto::aes128_encrypt_block(aes_key, block);
            std::copy(block.begin(), block.end(), output.begin() + static_cast<std::ptrdiff_t>(offset));
            chain = block;
        } else {
            const auto ciphertext_block = block;
            themepkg::crypto::aes128_decrypt_block(aes_key, block);
            for (std::size_t i = 0; i < 16; ++i) block[i] ^= chain[i];
            std::copy(block.begin(), block.end(), output.begin() + static_cast<std::ptrdiff_t>(offset));
            chain = ciphertext_block;
        }
    }
    return output;
}
} // namespace

std::vector<std::uint8_t> serialize_entry_meta(const EntryMetaForEncryption& meta) {
    std::vector<std::uint8_t> bytes(32, 0);
    put_be32(bytes.data(), meta.id);
    put_be32(bytes.data() + 4, meta.name_table_offset);
    put_be32(bytes.data() + 8, meta.flags1);
    put_be32(bytes.data() + 12, meta.flags2);
    put_be32(bytes.data() + 16, meta.data_offset);
    put_be32(bytes.data() + 20, meta.data_size);
    return bytes;
}

std::vector<std::uint8_t> encrypt_pkg_entry(const std::vector<std::uint8_t>& plaintext,
                                            const EntryMetaForEncryption& meta,
                                            const std::string& content_id,
                                            const std::string& passcode) {
    return transform(plaintext, meta, content_id, passcode, true);
}

std::vector<std::uint8_t> decrypt_pkg_entry(const std::vector<std::uint8_t>& ciphertext,
                                            const EntryMetaForEncryption& meta,
                                            const std::string& content_id,
                                            const std::string& passcode) {
    return transform(ciphertext, meta, content_id, passcode, false);
}
} // namespace ps4theme::pkg
