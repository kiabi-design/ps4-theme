#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pfs {

constexpr uint32_t kPfsBlockSize = 0x10000;
constexpr size_t kPfsHeaderInodeSigOffset = 0x50;
constexpr size_t kPfsHeaderUnknownIndexOffset = 0x36C;
constexpr size_t kPfsHeaderSeedOffset = 0x370;
constexpr size_t kPfsHeaderBlockSignatureOffset = 0x380;
constexpr size_t kDinodeS32Size = 0x2C8;
constexpr size_t kDinodeS64Size = 0x310;
constexpr size_t kPfsDirentMaxSize = 280;

// Values mirror LibOrbisPkg 0.5 PFS/PfsStructs.cs.
enum PfsMode : uint16_t {
    PfsModeNone = 0,
    PfsModeSigned = 0x1,
    PfsModeIs64Bit = 0x2,
    PfsModeEncrypted = 0x4,
    PfsModeUnknownFlagAlwaysSet = 0x8,
};

enum InodeMode : uint16_t {
    InodeOtherRead = 1,
    InodeOtherWrite = 2,
    InodeOtherExecute = 4,
    InodeGroupRead = 8,
    InodeGroupWrite = 16,
    InodeGroupExecute = 32,
    InodeUserRead = 64,
    InodeUserWrite = 128,
    InodeUserExecute = 256,
    InodeDirectory = 16384,
    InodeFile = 32768,
};

enum InodeFlags : uint32_t {
    InodeFlagCompressed = 0x1,
    InodeFlagReadOnly = 0x10,
    InodeFlagInternal = 0x20000,
    InodeFlagUnknown2 = 0x4,
    InodeFlagUnknown3 = 0x8,
};

enum class DirentType : int32_t {
    File = 2,
    Directory = 3,
    Dot = 4,
    DotDot = 5,
};

struct SignedBlockRef64 {
    std::array<uint8_t, 32> signature{};
    int64_t block = 0;
};

// The signed 64-bit inode stored in the PFS superblock's inode-block signature slot.
// This is NOT the format used for ordinary filesystem inodes (those are DinodeS32).
struct DinodeS64 {
    uint16_t mode = 0;
    uint16_t nlink = 1;
    uint32_t flags = InodeFlagReadOnly;
    int64_t size = kPfsBlockSize;
    int64_t size_compressed = kPfsBlockSize;
    int64_t time1_sec = 0;
    int64_t time2_sec = 0;
    int64_t time3_sec = 0;
    int64_t time4_sec = 0;
    uint32_t time1_nsec = 0;
    uint32_t time2_nsec = 0;
    uint32_t time3_nsec = 0;
    uint32_t time4_nsec = 0;
    uint32_t uid = 0;
    uint32_t gid = 0;
    uint64_t unknown1 = 0;
    uint64_t unknown2 = 0;
    uint32_t blocks = 1;
    std::array<SignedBlockRef64, 12> direct{};
    std::array<SignedBlockRef64, 5> indirect{};
};

struct PfsHeader {
    int64_t version = 1;
    int64_t magic = 20130315;
    int64_t id = 0;
    uint8_t fmode = 0;
    uint8_t clean = 0;
    uint8_t read_only = 1;
    uint8_t reserved = 0;
    uint16_t mode = PfsModeSigned | PfsModeEncrypted | PfsModeUnknownFlagAlwaysSet;
    uint16_t unknown1 = 0;
    uint32_t block_size = kPfsBlockSize;
    uint32_t backup_count = 0;
    int64_t nblock = 1;
    int64_t dinode_count = 0;
    int64_t data_block_count = 0;
    int64_t dinode_block_count = 0;
    DinodeS64 inode_block_signature{};
    int32_t unknown_index = 1;
    std::array<uint8_t, 16> seed{};
};

// Ordinary signed 32-bit inode used by PfsBuilder when Sign=true.
struct DinodeS32 {
    uint16_t mode = 0;
    uint16_t nlink = 1;
    uint32_t flags = InodeFlagUnknown2 | InodeFlagUnknown3;
    int64_t size = 0;
    int64_t size_compressed = 0;
    int64_t time1_sec = 0;
    int64_t time2_sec = 0;
    int64_t time3_sec = 0;
    int64_t time4_sec = 0;
    uint32_t time1_nsec = 0;
    uint32_t time2_nsec = 0;
    uint32_t time3_nsec = 0;
    uint32_t time4_nsec = 0;
    uint32_t uid = 0;
    uint32_t gid = 0;
    uint64_t unknown1 = 0;
    uint64_t unknown2 = 0;
    uint32_t blocks = 0;
    struct BlockRef {
        std::array<uint8_t, 32> signature{};
        int32_t block = 0;
    };
    std::array<BlockRef, 12> direct{};
    std::array<BlockRef, 5> indirect{};
};

struct PfsDirent {
    uint32_t inode_number = 0;
    DirentType type = DirentType::File;
    std::string name;
};

// All serializers return explicitly little-endian byte buffers; no compiler struct packing is used.
std::vector<uint8_t> serialize_dinode_s32(const DinodeS32& inode);
std::vector<uint8_t> serialize_dinode_s64(const DinodeS64& inode);
std::vector<uint8_t> serialize_pfs_header_block(const PfsHeader& header);
std::vector<uint8_t> serialize_dirent(const PfsDirent& dirent);
size_t calculate_dirent_size(const std::string& ascii_name);

} // namespace themepkg::pfs
