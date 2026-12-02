#include "pfs_external_hmac.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace themepkg::pfs {
namespace {

constexpr uint64_t kCopyBufferSize = 64u * 1024u;
constexpr uint64_t kSignatureSize = 36u;

void write_le32(std::fstream& file, uint64_t offset, uint32_t value) {
    const uint8_t bytes[4] = {
        static_cast<uint8_t>(value),
        static_cast<uint8_t>(value >> 8),
        static_cast<uint8_t>(value >> 16),
        static_cast<uint8_t>(value >> 24)
    };
    file.clear();
    file.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!file) throw std::runtime_error("Cannot seek to PFS block-number slot.");
    file.write(reinterpret_cast<const char*>(bytes), 4);
    if (!file) throw std::runtime_error("Failed writing PFS block number.");
}

uint64_t file_size_or_throw(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open outer PFS image.");
    in.seekg(0, std::ios::end);
    const std::streamoff end = in.tellg();
    if (end < 0) throw std::runtime_error("Cannot determine outer PFS image size.");
    return static_cast<uint64_t>(end);
}

void copy_file_bounded(const std::string& source, const std::string& destination) {
    std::ifstream in(source, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open outer PFS source.");
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot create temporary signed PFS image.");
    std::array<char, kCopyBufferSize> buffer{};
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            out.write(buffer.data(), got);
            if (!out) throw std::runtime_error("Failed copying outer PFS to temporary image.");
        }
    }
    if (!in.eof()) throw std::runtime_error("Failed reading outer PFS source.");
    out.flush();
    if (!out) throw std::runtime_error("Failed finalizing temporary PFS image.");
}

void apply_job(std::fstream& file, const PfsSignatureJob& job,
               const crypto::Key256& sign_key, uint64_t image_size) {
    if (job.hash_size == 0 || job.hash_size > kPfsBlockSize ||
        job.source_offset > image_size ||
        image_size - job.source_offset < job.hash_size ||
        job.signature_offset > image_size ||
        image_size - job.signature_offset < kSignatureSize) {
        throw std::runtime_error("PFS HMAC job points outside the image.");
    }

    std::vector<uint8_t> block(job.hash_size);
    file.clear();
    file.seekg(static_cast<std::streamoff>(job.source_offset), std::ios::beg);
    if (!file) throw std::runtime_error("Cannot seek to PFS block for HMAC.");
    file.read(reinterpret_cast<char*>(block.data()),
              static_cast<std::streamsize>(block.size()));
    if (file.gcount() != static_cast<std::streamsize>(block.size()))
        throw std::runtime_error("Incomplete read while calculating PFS HMAC.");

    // Each signed block reference is 36 bytes: 32-byte HMAC + 4-byte
    // little-endian block number. The header's own complete reference is
    // inside its 0x5A0-byte authenticated range and is zero during hashing.
    if (job.kind == PfsSignatureKind::Header &&
        job.signature_offset >= job.source_offset &&
        job.signature_offset - job.source_offset <= block.size() &&
        block.size() - static_cast<size_t>(job.signature_offset - job.source_offset) >= kSignatureSize) {
        const size_t relative = static_cast<size_t>(job.signature_offset - job.source_offset);
        std::fill(block.begin() + static_cast<std::ptrdiff_t>(relative),
                  block.begin() + static_cast<std::ptrdiff_t>(relative + kSignatureSize), 0);
    }

    const crypto::Hash256 digest = crypto::hmac_sha256(
        sign_key.data(), sign_key.size(), block.data(), block.size());

    file.clear();
    file.seekp(static_cast<std::streamoff>(job.signature_offset), std::ios::beg);
    if (!file) throw std::runtime_error("Cannot seek to PFS HMAC signature slot.");
    file.write(reinterpret_cast<const char*>(digest.data()),
               static_cast<std::streamsize>(digest.size()));
    if (!file) throw std::runtime_error("Failed writing PFS HMAC signature.");
    write_le32(file, job.signature_offset + kSignatureSize - 4u, job.block_index);
}

} // namespace

void sign_outer_pfs_image_file(const std::string& image_path,
                               const PfsExternalLayout& layout,
                               const crypto::Key256& ekpfs) {
    if (image_path.empty()) throw std::invalid_argument("Outer PFS image path is empty.");
    if (layout.total_size == 0 || layout.total_size !=
        static_cast<uint64_t>(layout.total_blocks) * layout.block_size ||
        layout.block_size != kPfsBlockSize) {
        throw std::invalid_argument("Invalid outer PFS layout for HMAC signing.");
    }
    if (file_size_or_throw(image_path) != layout.total_size)
        throw std::runtime_error("Outer PFS file size does not match its layout.");

    const PfsExternalCryptoPlan plan = make_pfs_external_crypto_plan(layout);
    const crypto::Key256 sign_key = crypto::derive_pfs_sign_key(ekpfs, layout.header.seed);
    const std::string temporary_path = image_path + ".hmac-tmp";
    std::remove(temporary_path.c_str());

    try {
        copy_file_bounded(image_path, temporary_path);
        {
            std::fstream file(temporary_path,
                              std::ios::binary | std::ios::in | std::ios::out);
            if (!file) throw std::runtime_error("Cannot open temporary PFS image for signing.");

            // This order is dependency-sensitive: data blocks first, then
            // indirect/FPT/super-root/inode-table/header metadata.
            for (const auto& job : plan.data_signatures)
                apply_job(file, job, sign_key, layout.total_size);
            for (const auto& job : plan.final_signatures)
                apply_job(file, job, sign_key, layout.total_size);

            file.flush();
            if (!file) throw std::runtime_error("Failed flushing signed PFS image.");
        }

        if (file_size_or_throw(temporary_path) != layout.total_size)
            throw std::runtime_error("Signed PFS image size changed unexpectedly.");

        if (std::rename(temporary_path.c_str(), image_path.c_str()) != 0)
            throw std::runtime_error("Cannot atomically publish signed PFS image.");
    } catch (...) {
        std::remove(temporary_path.c_str());
        throw;
    }
}

} // namespace themepkg::pfs
