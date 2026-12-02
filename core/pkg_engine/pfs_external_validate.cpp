#include "pfs_external_validate.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace themepkg::pfs {
namespace {

constexpr uint32_t kBlockSize = 0x10000;
constexpr uint32_t kPfscHeaderSize = 0x10000;
constexpr uint32_t kDinodeS32Size = 0x2C8;
constexpr uint32_t kDinodeS64DirectOffset = 0x68;
constexpr uint32_t kDinodeS32DirectOffset = 0x64;
constexpr uint32_t kDinodeS32IndirectOffset = 0x214;
constexpr uint32_t kDirectCount = 12;
constexpr uint32_t kRefSize = 36;
constexpr uint32_t kInodeRxOnly = 0x16D;
constexpr uint32_t kInternalFlags = 0x2000C;
constexpr uint32_t kOrdinaryFlags = 0x0000C;
constexpr uint32_t kPayloadFlags = 0x0000D;
constexpr uint32_t kDirectoryMode = 0x4000 | kInodeRxOnly;
constexpr uint32_t kFileMode = 0x8000 | kInodeRxOnly;

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error("PFS byte validation failed: " + message);
}

void require(bool condition, const std::string& message) {
    if (!condition) fail(message);
}

uint16_t get_u16(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset > bytes.size() || bytes.size() - offset < 2) fail("u16 read out of bounds");
    return static_cast<uint16_t>(bytes[offset]) |
           static_cast<uint16_t>(static_cast<uint16_t>(bytes[offset + 1]) << 8u);
}

uint32_t get_u32(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset > bytes.size() || bytes.size() - offset < 4) fail("u32 read out of bounds");
    return static_cast<uint32_t>(bytes[offset]) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 8u) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 16u) |
           (static_cast<uint32_t>(bytes[offset + 3]) << 24u);
}

int32_t get_i32(const std::vector<uint8_t>& bytes, size_t offset) {
    return static_cast<int32_t>(get_u32(bytes, offset));
}

uint64_t get_u64(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset > bytes.size() || bytes.size() - offset < 8) fail("u64 read out of bounds");
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= static_cast<uint64_t>(bytes[offset + i]) << (8u * i);
    return value;
}

int64_t get_i64(const std::vector<uint8_t>& bytes, size_t offset) {
    return static_cast<int64_t>(get_u64(bytes, offset));
}

void require_zero(const std::vector<uint8_t>& bytes, size_t offset, size_t count,
                  const std::string& what) {
    if (offset > bytes.size() || count > bytes.size() - offset) fail(what + " range is outside image");
    if (!std::all_of(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                     bytes.begin() + static_cast<std::ptrdiff_t>(offset + count),
                     [](uint8_t b) { return b == 0; })) {
        fail(what + " must be zero before signing/encryption");
    }
}

uint32_t hash_liborbis_path(const std::string& path) {
    uint32_t hash = 0;
    for (unsigned char ch : path) {
        const uint32_t upper = (ch >= 'a' && ch <= 'z')
            ? static_cast<uint32_t>(ch - ('a' - 'A'))
            : static_cast<uint32_t>(ch);
        hash = upper + 31u * hash;
    }
    return hash;
}

struct Entry {
    uint32_t inode = 0;
    uint32_t type = 0;
    uint32_t name_length = 0;
    uint32_t entry_size = 0;
    std::string name;
};

std::vector<Entry> parse_dirents(const std::vector<uint8_t>& image,
                                 uint32_t block,
                                 const std::string& label) {
    const size_t base = static_cast<size_t>(block) * kBlockSize;
    require(base <= image.size() && kBlockSize <= image.size() - base,
            label + " directory block out of bounds");
    std::vector<Entry> entries;
    size_t pos = base;
    const size_t end = base + kBlockSize;
    while (pos + 16 <= end) {
        const uint32_t entry_size = get_u32(image, pos + 12);
        if (entry_size == 0) break;
        const uint32_t name_length = get_u32(image, pos + 8);
        require(entry_size >= 17u + name_length, label + " dirent size is too small");
        require((entry_size & 7u) == 0, label + " dirent size is not 8-byte aligned");
        require(entry_size <= end - pos, label + " dirent extends beyond its directory block");
        require(name_length <= entry_size - 16u, label + " dirent name exceeds entry size");

        Entry entry;
        entry.inode = get_u32(image, pos);
        entry.type = get_u32(image, pos + 4);
        entry.name_length = name_length;
        entry.entry_size = entry_size;
        entry.name.assign(reinterpret_cast<const char*>(image.data() + pos + 16), name_length);
        require(image[pos + 16 + name_length] == 0,
                label + " dirent is missing its NUL terminator");
        for (size_t i = pos + 17u + name_length; i < pos + entry_size; ++i)
            require(image[i] == 0, label + " dirent padding is not zero");
        entries.push_back(std::move(entry));
        pos += entry_size;
    }
    require_zero(image, pos, end - pos, label + " directory tail");
    return entries;
}

void require_entry(const Entry& entry, uint32_t inode, uint32_t type,
                   const std::string& name, const std::string& where) {
    require(entry.inode == inode, where + " inode number mismatch");
    require(entry.type == type, where + " type mismatch");
    require(entry.name == name, where + " name mismatch");
}

void validate_inode_record(const std::vector<uint8_t>& image, uint32_t index,
                           uint16_t mode, uint16_t links, uint32_t flags,
                           uint64_t size, uint64_t size_compressed,
                           uint32_t blocks, uint32_t first_block,
                           const std::string& name) {
    const size_t base = static_cast<size_t>(kBlockSize) +
                        static_cast<size_t>(index) * kDinodeS32Size;
    require(base <= image.size() && kDinodeS32Size <= image.size() - base,
            name + " inode record out of bounds");
    require(get_u16(image, base) == mode, name + " inode mode mismatch");
    require(get_u16(image, base + 2) == links, name + " inode link count mismatch");
    require(get_u32(image, base + 4) == flags, name + " inode flags mismatch");
    require(get_u64(image, base + 8) == size, name + " inode size mismatch");
    require(get_u64(image, base + 16) == size_compressed,
            name + " inode compressed-size mismatch");
    require(get_u32(image, base + 0x60) == blocks, name + " inode block count mismatch");
    require(get_i32(image, base + kDinodeS32DirectOffset + 32) ==
                static_cast<int32_t>(first_block),
            name + " first direct block pointer mismatch");
}

void validate_inode_signature_slots_are_zero(const std::vector<uint8_t>& image) {
    for (uint32_t inode = 0; inode < 4; ++inode) {
        const size_t base = static_cast<size_t>(kBlockSize) +
                            static_cast<size_t>(inode) * kDinodeS32Size;
        for (uint32_t i = 0; i < kDirectCount; ++i)
            require_zero(image, base + kDinodeS32DirectOffset + i * kRefSize, 32,
                         "DinodeS32 direct signature");
        for (uint32_t i = 0; i < 5; ++i)
            require_zero(image, base + kDinodeS32IndirectOffset + i * kRefSize, 32,
                         "DinodeS32 indirect signature");
    }
}

} // namespace

PfsImageValidationSummary validate_outer_pfs_image_bytes(
    const std::vector<uint8_t>& image,
    const std::vector<uint8_t>& expected_pfsc) {
    require(expected_pfsc.size() >= 2ull * kBlockSize,
            "expected PFSC must contain a header and a non-empty inner PFS");
    require(expected_pfsc.size() % kBlockSize == 0,
            "expected PFSC size must be a multiple of 0x10000");
    require(image.size() % kBlockSize == 0, "outer image size is not block-aligned");

    const uint64_t payload_blocks_64 = expected_pfsc.size() / kBlockSize;
    require(payload_blocks_64 <= 12u + (kBlockSize / kRefSize),
            "payload exceeds this verifier's single-indirect limit");
    const uint32_t payload_blocks = static_cast<uint32_t>(payload_blocks_64);
    const bool has_indirect = payload_blocks > kDirectCount;
    const uint32_t indirect_block = has_indirect ? 5u : 0u;
    const uint32_t uroot_block = has_indirect ? 6u : 5u;
    const uint32_t payload_start = uroot_block + 1u;
    const uint32_t total_blocks = payload_start + payload_blocks;

    require(image.size() == static_cast<size_t>(total_blocks) * kBlockSize,
            "outer image length does not match independently calculated block layout");

    // Parse the PFS header directly from its documented byte offsets.
    require(get_i64(image, 0x00) == 1, "PFS version is not 1");
    require(get_i64(image, 0x08) == 20130315, "PFS magic/format value mismatch");
    require(get_i64(image, 0x10) == 0, "PFS id must be zero for this generated image");
    require(image[0x18] == 0 && image[0x19] == 0 && image[0x1A] == 1 && image[0x1B] == 0,
            "PFS fmode/clean/readonly/reserved bytes mismatch");
    require(get_u16(image, 0x1C) == 0x0D, "PFS mode flags must be signed + encrypted + flag 0x8");
    require(get_u32(image, 0x20) == kBlockSize, "PFS block size mismatch");
    require(get_u32(image, 0x24) == 0, "PFS backup count mismatch");
    require(get_u64(image, 0x28) == 1, "PFS nblock must remain 1 (not the total block count)");
    require(get_u64(image, 0x30) == 4, "PFS dinode count mismatch");
    require(get_u64(image, 0x38) == total_blocks, "PFS ndblock does not match image length");
    require(get_u64(image, 0x40) == 1, "PFS inode-block count mismatch");
    require(get_u64(image, 0x48) == 0, "PFS reserved qword must be zero");

    // The signed-64 inode embedded in the header describes the inode block.
    const size_t header_inode = 0x50;
    require(get_u16(image, header_inode) == 0, "header inode mode mismatch");
    require(get_u16(image, header_inode + 2) == 1, "header inode link count mismatch");
    require(get_u32(image, header_inode + 4) == 0, "header inode flags mismatch");
    require(get_u64(image, header_inode + 8) == kBlockSize,
            "header inode size mismatch");
    require(get_u64(image, header_inode + 16) == kBlockSize,
            "header inode compressed size mismatch");
    require(get_u32(image, header_inode + 0x60) == 1,
            "header inode block count mismatch");
    require(get_i64(image, header_inode + kDinodeS64DirectOffset + 32) == 1,
            "header inode-block pointer must reference block 1");
    require_zero(image, header_inode + kDinodeS64DirectOffset, 32,
                 "header inode-block signature");
    require(get_u32(image, 0x36C) == 1, "PFS unknown-index mismatch");
    require_zero(image, 0x370, 16, "PFS seed");
    require_zero(image, 0x380, 36, "PFS header HMAC reference");

    // The inode table contains four DinodeS32 records in block 1.
    validate_inode_record(image, 0, static_cast<uint16_t>(kDirectoryMode), 1,
                          kInternalFlags, kBlockSize, kBlockSize, 1, 2, "super-root");
    validate_inode_record(image, 1, static_cast<uint16_t>(kFileMode), 1,
                          kInternalFlags, 8, 8, 1, 3, "flat_path_table");
    validate_inode_record(image, 2, static_cast<uint16_t>(kDirectoryMode), 3,
                          kOrdinaryFlags, kBlockSize, kBlockSize, 1, uroot_block, "uroot");
    validate_inode_record(image, 3, static_cast<uint16_t>(kFileMode), 1,
                          kPayloadFlags, expected_pfsc.size(),
                          expected_pfsc.size() - kPfscHeaderSize,
                          payload_blocks, payload_start, "pfs_image.dat");

    // Signed outer PFS inode records use direct pointers for the first 12
    // blocks and a single-indirect block for all remaining payload blocks.
    const size_t payload_inode = static_cast<size_t>(kBlockSize) + 3u * kDinodeS32Size;
    for (uint32_t i = 0; i < kDirectCount; ++i) {
        const int32_t expected_block = i < payload_blocks
            ? static_cast<int32_t>(payload_start + i) : 0;
        require(get_i32(image, payload_inode + kDinodeS32DirectOffset +
                        i * kRefSize + 32) == expected_block,
                "payload inode direct block reference mismatch");
    }
    require(get_i32(image, payload_inode + kDinodeS32IndirectOffset + 32) ==
                static_cast<int32_t>(indirect_block),
            "payload inode single-indirect pointer mismatch");
    for (uint32_t i = 1; i < 5; ++i)
        require(get_i32(image, payload_inode + kDinodeS32IndirectOffset + i * kRefSize + 32) == 0,
                "unused payload indirect pointer must be zero");
    validate_inode_signature_slots_are_zero(image);
    require_zero(image, 0x50 + 0x68 + kRefSize, 11u * 40u,
                 "unused header inode direct references");

    // Super-root directory must expose flat_path_table and uroot.
    const auto super_entries = parse_dirents(image, 2, "super-root");
    require(super_entries.size() == 2, "super-root must contain exactly two entries");
    require_entry(super_entries[0], 1, 2, "flat_path_table", "super-root flat_path_table");
    require_entry(super_entries[1], 2, 3, "uroot", "super-root uroot");

    // The single FPT mapping follows LibOrbisPkg's FullPath() behavior:
    // the root-child file hashes as "/pfs_image.dat".
    const size_t fpt = 3u * kBlockSize;
    require(get_u32(image, fpt) == hash_liborbis_path("/pfs_image.dat"),
            "FPT path hash mismatch (expected LibOrbisPkg root-child path)");
    require(get_u32(image, fpt + 4) == 3, "FPT inode mapping must point to inode 3");
    require_zero(image, fpt + 8, kBlockSize - 8, "FPT unused block bytes");

    // Exactly one empty block follows the FPT. It is also LibOrbisPkg's
    // XTS-excluded emptyBlock; there is no second padding block.
    require_zero(image, 4u * kBlockSize, kBlockSize, "post-FPT empty block");

    if (has_indirect) {
        const size_t indirect_base = static_cast<size_t>(indirect_block) * kBlockSize;
        const uint32_t count = payload_blocks - kDirectCount;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t ref = indirect_base + static_cast<size_t>(i) * kRefSize;
            require_zero(image, ref, 32, "single-indirect data signature");
            require(get_i32(image, ref + 32) ==
                        static_cast<int32_t>(payload_start + kDirectCount + i),
                    "single-indirect data block number mismatch");
        }
        require_zero(image, indirect_base + static_cast<size_t>(count) * kRefSize,
                     kBlockSize - static_cast<size_t>(count) * kRefSize,
                     "single-indirect unused entries");
    }

    const auto uroot_entries = parse_dirents(image, uroot_block, "uroot");
    require(uroot_entries.size() == 3, "uroot must contain dot, dotdot, and pfs_image.dat");
    require_entry(uroot_entries[0], 2, 4, ".", "uroot dot");
    require_entry(uroot_entries[1], 2, 5, "..", "uroot dotdot");
    require_entry(uroot_entries[2], 3, 2, "pfs_image.dat", "uroot payload");

    const size_t payload_offset = static_cast<size_t>(payload_start) * kBlockSize;
    require(payload_offset <= image.size() && expected_pfsc.size() <= image.size() - payload_offset,
            "PFSC payload range exceeds outer image");
    require(std::equal(expected_pfsc.begin(), expected_pfsc.end(),
                       image.begin() + static_cast<std::ptrdiff_t>(payload_offset)),
            "PFSC payload bytes differ from the supplied source");

    // No final signatures are expected in this pre-signing intermediate.
    const size_t inode_table_tail = static_cast<size_t>(kBlockSize) + 4u * kDinodeS32Size;
    require_zero(image, inode_table_tail, kBlockSize - 4u * kDinodeS32Size,
                 "inode table tail");

    PfsImageValidationSummary result;
    result.total_blocks = total_blocks;
    result.payload_blocks = payload_blocks;
    result.indirect_entries = has_indirect ? payload_blocks - kDirectCount : 0;
    result.indirect_block = indirect_block;
    result.uroot_block = uroot_block;
    result.payload_start_block = payload_start;
    result.pfsc_size = expected_pfsc.size();
    result.inner_pfs_size = expected_pfsc.size() - kPfscHeaderSize;
    return result;
}

} // namespace themepkg::pfs
