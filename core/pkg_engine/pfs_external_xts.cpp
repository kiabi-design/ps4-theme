#include "pfs_external_xts.h"

#include "pfs_external_crypto_plan.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace themepkg::pfs {
namespace {

constexpr uint64_t kCopyBufferSize = 64u * 1024u;
constexpr uint64_t kXtsSectorSize = 0x1000u;

uint64_t file_size_or_throw(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open outer PFS image for XTS encryption.");
    in.seekg(0, std::ios::end);
    const std::streamoff end = in.tellg();
    if (end < 0) throw std::runtime_error("Cannot determine outer PFS image size.");
    return static_cast<uint64_t>(end);
}

void copy_file_bounded(const std::string& source, const std::string& destination) {
    std::ifstream in(source, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open outer PFS source for XTS encryption.");
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot create temporary XTS image.");

    std::array<char, kCopyBufferSize> buffer{};
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            out.write(buffer.data(), got);
            if (!out) throw std::runtime_error("Failed copying outer PFS to temporary XTS image.");
        }
    }
    if (!in.eof()) throw std::runtime_error("Failed reading outer PFS source for XTS encryption.");
    out.flush();
    if (!out) throw std::runtime_error("Failed finalizing temporary XTS image.");
}

void encrypt_sector(std::fstream& file, uint64_t offset, uint64_t sector_index,
                    const crypto::XtsKeys& keys, uint64_t image_size,
                    std::vector<uint8_t>& sector) {
    if (offset % kXtsSectorSize != 0 || offset > image_size ||
        image_size - offset < kXtsSectorSize || sector.size() != kXtsSectorSize) {
        throw std::runtime_error("AES-XTS sector job lies outside or is misaligned in the PFS image.");
    }

    file.clear();
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!file) throw std::runtime_error("Cannot seek to outer PFS sector for XTS read.");
    file.read(reinterpret_cast<char*>(sector.data()),
              static_cast<std::streamsize>(sector.size()));
    if (file.gcount() != static_cast<std::streamsize>(sector.size()))
        throw std::runtime_error("Incomplete read of outer PFS XTS sector.");

    crypto::aes128_xts_crypt_sector(sector, sector_index, keys, true);

    file.clear();
    file.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!file) throw std::runtime_error("Cannot seek to outer PFS sector for XTS write.");
    file.write(reinterpret_cast<const char*>(sector.data()),
               static_cast<std::streamsize>(sector.size()));
    if (!file) throw std::runtime_error("Failed writing encrypted outer PFS sector.");
}

} // namespace

void encrypt_outer_pfs_image_file(const std::string& image_path,
                                  const PfsExternalLayout& layout,
                                  const crypto::Key256& ekpfs) {
    if (image_path.empty()) throw std::invalid_argument("Outer PFS image path is empty.");
    if (layout.block_size != kPfsBlockSize || layout.total_size == 0 ||
        layout.total_size != static_cast<uint64_t>(layout.total_blocks) * layout.block_size ||
        (layout.total_size % kXtsSectorSize) != 0) {
        throw std::invalid_argument("Invalid outer PFS layout for AES-XTS encryption.");
    }
    if (file_size_or_throw(image_path) != layout.total_size)
        throw std::runtime_error("Outer PFS file size does not match its XTS layout.");

    const PfsExternalCryptoPlan plan = make_pfs_external_crypto_plan(layout);
    if (plan.xts_sector_size != kXtsSectorSize || plan.xts_sectors.empty())
        throw std::invalid_argument("PFS crypto plan has no supported AES-XTS sector schedule.");

    const crypto::XtsKeys keys = crypto::derive_pfs_xts_keys(ekpfs, layout.header.seed);
    const std::string temporary_path = image_path + ".xts-tmp";
    std::remove(temporary_path.c_str());

    try {
        copy_file_bounded(image_path, temporary_path);
        {
            std::fstream file(temporary_path,
                              std::ios::binary | std::ios::in | std::ios::out);
            if (!file) throw std::runtime_error("Cannot open temporary PFS image for AES-XTS.");

            // The planner follows LibOrbisPkg: start at sector 16, skip the
            // complete reserved empty block, and use the sector index as tweak.
            std::vector<uint8_t> sector(static_cast<size_t>(kXtsSectorSize));
            uint64_t previous_sector = 0;
            bool first = true;
            for (const auto& job : plan.xts_sectors) {
                if (job.byte_offset != job.sector_index * kXtsSectorSize ||
                    (!first && job.sector_index <= previous_sector)) {
                    throw std::runtime_error("PFS XTS plan contains an unordered or inconsistent sector job.");
                }
                encrypt_sector(file, job.byte_offset, job.sector_index,
                               keys, layout.total_size, sector);
                previous_sector = job.sector_index;
                first = false;
            }
            file.flush();
            if (!file) throw std::runtime_error("Failed flushing encrypted outer PFS image.");
        }

        if (file_size_or_throw(temporary_path) != layout.total_size)
            throw std::runtime_error("Encrypted outer PFS image size changed unexpectedly.");
        if (std::rename(temporary_path.c_str(), image_path.c_str()) != 0)
            throw std::runtime_error("Cannot atomically publish encrypted outer PFS image.");
    } catch (...) {
        std::remove(temporary_path.c_str());
        throw;
    }
}

} // namespace themepkg::pfs
