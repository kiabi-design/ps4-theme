#include "pfs_external_structs.h"

#include <limits>
#include <stdexcept>

namespace themepkg::pfs {
namespace {

void put_u16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
}

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        out.push_back(static_cast<uint8_t>((value >> (8u * i)) & 0xFFu));
    }
}

void put_i32(std::vector<uint8_t>& out, int32_t value) {
    put_u32(out, static_cast<uint32_t>(value));
}

void put_u64(std::vector<uint8_t>& out, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
        out.push_back(static_cast<uint8_t>((value >> (8u * i)) & 0xFFu));
    }
}

void put_i64(std::vector<uint8_t>& out, int64_t value) {
    put_u64(out, static_cast<uint64_t>(value));
}


void put_block_ref64(std::vector<uint8_t>& out, const SignedBlockRef64& ref) {
    out.insert(out.end(), ref.signature.begin(), ref.signature.end());
    put_i64(out, ref.block);
}

void check_size(const std::vector<uint8_t>& bytes, size_t expected, const char* what) {
    if (bytes.size() != expected) {
        throw std::logic_error(std::string(what) + " serializer emitted an unexpected size");
    }
}

void validate_ascii_name(const std::string& name) {
    if (name.empty()) {
        throw std::invalid_argument("PFS dirent name cannot be empty");
    }
    for (unsigned char ch : name) {
        if (ch == 0 || ch > 0x7Fu || ch == '/' || ch == '\\') {
            throw std::invalid_argument("PFS dirent name must be a single ASCII path component");
        }
    }
}

} // namespace

std::vector<uint8_t> serialize_dinode_s32(const DinodeS32& inode) {
    std::vector<uint8_t> out;
    out.reserve(kDinodeS32Size);
    put_u16(out, inode.mode);
    put_u16(out, inode.nlink);
    put_u32(out, inode.flags);
    put_i64(out, inode.size);
    put_i64(out, inode.size_compressed);
    put_i64(out, inode.time1_sec);
    put_i64(out, inode.time2_sec);
    put_i64(out, inode.time3_sec);
    put_i64(out, inode.time4_sec);
    put_u32(out, inode.time1_nsec);
    put_u32(out, inode.time2_nsec);
    put_u32(out, inode.time3_nsec);
    put_u32(out, inode.time4_nsec);
    put_u32(out, inode.uid);
    put_u32(out, inode.gid);
    put_u64(out, inode.unknown1);
    put_u64(out, inode.unknown2);
    put_u32(out, inode.blocks);
    for (const auto& ref : inode.direct) {
        out.insert(out.end(), ref.signature.begin(), ref.signature.end());
        put_i32(out, ref.block);
    }
    for (const auto& ref : inode.indirect) {
        out.insert(out.end(), ref.signature.begin(), ref.signature.end());
        put_i32(out, ref.block);
    }
    check_size(out, kDinodeS32Size, "DinodeS32");
    return out;
}

std::vector<uint8_t> serialize_dinode_s64(const DinodeS64& inode) {
    std::vector<uint8_t> out;
    out.reserve(kDinodeS64Size);
    put_u16(out, inode.mode);
    put_u16(out, inode.nlink);
    put_u32(out, inode.flags);
    put_i64(out, inode.size);
    put_i64(out, inode.size_compressed);
    put_i64(out, inode.time1_sec);
    put_i64(out, inode.time2_sec);
    put_i64(out, inode.time3_sec);
    put_i64(out, inode.time4_sec);
    put_u32(out, inode.time1_nsec);
    put_u32(out, inode.time2_nsec);
    put_u32(out, inode.time3_nsec);
    put_u32(out, inode.time4_nsec);
    put_u32(out, inode.uid);
    put_u32(out, inode.gid);
    put_u64(out, inode.unknown1);
    put_u64(out, inode.unknown2);
    put_u32(out, inode.blocks);
    put_u32(out, 0); // Explicit 32-bit padding in LibOrbisPkg DinodeS64.
    for (const auto& ref : inode.direct) put_block_ref64(out, ref);
    for (const auto& ref : inode.indirect) put_block_ref64(out, ref);
    check_size(out, kDinodeS64Size, "DinodeS64");
    return out;
}

std::vector<uint8_t> serialize_pfs_header_block(const PfsHeader& header) {
    if (header.block_size != kPfsBlockSize) {
        throw std::invalid_argument("PS4 outer PFS currently requires a 0x10000-byte block size");
    }
    if (header.version != 1 || header.magic != 20130315) {
        throw std::invalid_argument("Unsupported PFS header version or magic");
    }

    std::vector<uint8_t> out;
    out.reserve(header.block_size);
    put_i64(out, header.version);                  // 0x000
    put_i64(out, header.magic);                    // 0x008
    put_i64(out, header.id);                       // 0x010
    out.push_back(header.fmode);                   // 0x018
    out.push_back(header.clean);
    out.push_back(header.read_only);
    out.push_back(header.reserved);
    put_u16(out, header.mode);                     // 0x01C
    put_u16(out, header.unknown1);
    put_u32(out, header.block_size);               // 0x020
    put_u32(out, header.backup_count);
    put_i64(out, header.nblock);                   // 0x028
    put_i64(out, header.dinode_count);             // 0x030
    put_i64(out, header.data_block_count);         // 0x038
    put_i64(out, header.dinode_block_count);       // 0x040
    put_i64(out, 0);                               // 0x048 reserved qword

    const auto inode_sig = serialize_dinode_s64(header.inode_block_signature);
    if (out.size() != kPfsHeaderInodeSigOffset) {
        throw std::logic_error("PFS header inode-signature offset mismatch");
    }
    out.insert(out.end(), inode_sig.begin(), inode_sig.end()); // 0x050..0x35F
    if (out.size() > kPfsHeaderUnknownIndexOffset) {
        throw std::logic_error("PFS header metadata overlaps reserved fields");
    }
    out.resize(kPfsHeaderUnknownIndexOffset, 0);
    put_i32(out, header.unknown_index);            // 0x36C
    out.insert(out.end(), header.seed.begin(), header.seed.end()); // 0x370
    if (out.size() > header.block_size) {
        throw std::logic_error("PFS header exceeds one block");
    }
    out.resize(header.block_size, 0);
    return out;
}

size_t calculate_dirent_size(const std::string& ascii_name) {
    validate_ascii_name(ascii_name);
    const size_t unaligned = ascii_name.size() + 17u;
    const size_t aligned = (unaligned + 7u) & ~static_cast<size_t>(7u);
    if (aligned > kPfsDirentMaxSize) {
        throw std::invalid_argument("PFS dirent name is too long (maximum encoded entry is 280 bytes)");
    }
    return aligned;
}

std::vector<uint8_t> serialize_dirent(const PfsDirent& dirent) {
    const size_t entry_size = calculate_dirent_size(dirent.name);
    std::vector<uint8_t> out;
    out.reserve(entry_size);
    put_u32(out, dirent.inode_number);
    put_i32(out, static_cast<int32_t>(dirent.type));
    put_i32(out, static_cast<int32_t>(dirent.name.size()));
    put_i32(out, static_cast<int32_t>(entry_size));
    out.insert(out.end(), dirent.name.begin(), dirent.name.end());
    out.resize(entry_size, 0);
    check_size(out, entry_size, "PfsDirent");
    return out;
}

} // namespace themepkg::pfs
