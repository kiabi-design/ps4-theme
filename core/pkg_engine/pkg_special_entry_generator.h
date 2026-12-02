#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
namespace themepkg::special {
struct EntryKeysImage {
  std::array<uint8_t, 2048> entry_keys{};
  std::array<uint8_t, 256> image_key{};
};
// Creates the plaintext ENTRY_KEYS and IMAGE_KEY payloads for a debug/fPKG profile.
// These payloads are later encrypted by the existing PKG body writer using metadata-bound keys.
EntryKeysImage generate_entry_keys_and_image_key(const std::string& content_id,
                                                 const std::string& passcode);
}
