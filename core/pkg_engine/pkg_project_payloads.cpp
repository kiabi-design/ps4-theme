#include "pkg_project_payloads.h"

#include "pkg_container_writer.h"
#include "pkg_project_source.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace themepkg::pkgformat {
namespace fs = std::filesystem;
namespace {

constexpr std::uint64_t kMaxIndividualPayload = 128ull * 1024ull * 1024ull;
constexpr std::uint64_t kPfsBlockSize = 0x10000ull;
constexpr std::array<std::uint8_t, 4> kSfoMagic{{0x00, 0x50, 0x53, 0x46}};
constexpr std::array<std::uint8_t, 8> kPngMagic{{137, 80, 78, 71, 13, 10, 26, 10}};

std::vector<std::uint8_t> read_file(const fs::path& path, const char* label) {
    std::error_code ec;
    const std::uint64_t size = fs::file_size(path, ec);
    if (ec || size == 0)
        throw std::runtime_error(std::string(label) + " is missing, inaccessible, or empty.");
    if (size > kMaxIndividualPayload || size > std::numeric_limits<std::size_t>::max())
        throw std::runtime_error(std::string(label) + " exceeds the Q17 payload safety limit.");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error(std::string("Cannot open ") + label + ".");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input || input.gcount() != static_cast<std::streamsize>(bytes.size()))
        throw std::runtime_error(std::string("Short read while loading ") + label + ".");
    return bytes;
}

bool has_prefix(const std::vector<std::uint8_t>& bytes,
                const std::uint8_t* expected, std::size_t count) {
    return bytes.size() >= count &&
        std::equal(expected, expected + count, bytes.begin());
}

fs::path find_single_named_file(const fs::path& gp4_dir, const std::string& suffix) {
    std::error_code ec;
    if (!fs::is_directory(gp4_dir, ec) || ec)
        throw std::runtime_error("The project's GP4 directory is missing.");
    fs::path found;
    std::uint32_t count = 0;
    for (fs::directory_iterator it(gp4_dir, ec), end; it != end; it.increment(ec)) {
        if (ec) throw std::runtime_error("Cannot enumerate GP4 output files: " + ec.message());
        const auto status = it->symlink_status(ec);
        if (ec) throw std::runtime_error("Cannot inspect a GP4 output file.");
        if (fs::is_symlink(status) || !fs::is_regular_file(status)) continue;
        const std::string name = it->path().filename().string();
        if (name.size() >= suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            found = it->path();
            ++count;
        }
    }
    if (count != 1u)
        throw std::runtime_error("GP4 must contain exactly one " + suffix + " file.");
    return found;
}

} // namespace

ThemeProjectPkgPayloadReport load_theme_project_pkg_payloads(
        const std::string& theme_root,
        const std::string& gp4_directory) {
    ThemeProjectPkgPayloadReport report;
    try {
        const ProjectSourceReport source = inspect_theme_project_source(theme_root);
        if (!source.valid || !source.semantic_validation_passed)
            throw std::runtime_error("Q15/Q14 source preflight rejected payload mapping: " +
                (source.error.empty() ? std::string("semantic gate did not pass.") : source.error));

        std::error_code ec;
        const fs::path root = fs::weakly_canonical(fs::path(theme_root), ec);
        if (ec) throw std::runtime_error("Cannot canonicalize the theme project root.");

        auto sfo = read_file(root / "sce_sys/param.sfo", "sce_sys/param.sfo");
        auto icon = read_file(root / "sce_sys/icon0.png", "sce_sys/icon0.png");
        auto pic = read_file(root / "sce_sys/pic1.png", "sce_sys/pic1.png");
        if (!has_prefix(sfo, kSfoMagic.data(), kSfoMagic.size()))
            throw std::runtime_error("PARAM.SFO lost its PSF signature during payload loading.");
        if (!has_prefix(icon, kPngMagic.data(), kPngMagic.size()) ||
            !has_prefix(pic, kPngMagic.data(), kPngMagic.size()))
            throw std::runtime_error("ICON0/PIC1 lost their PNG signatures during payload loading.");
        fs::path gp4 = root / "GP4";
        if (!gp4_directory.empty()) {
            ec.clear();
            gp4 = fs::weakly_canonical(fs::path(gp4_directory), ec);
            if (ec)
                throw std::runtime_error("Cannot resolve the external GP4 output directory.");
        }
        const fs::path outer_path = find_single_named_file(gp4, "_outer.pfs");
        const fs::path pfsc_path = find_single_named_file(gp4, "_inner.pfsc");
        auto outer = read_file(outer_path, "GP4 outer PFS image");
        std::error_code size_ec;
        const std::uint64_t pfsc_size = fs::file_size(pfsc_path, size_ec);
        if (size_ec || pfsc_size < kPfsBlockSize || (pfsc_size % kPfsBlockSize) != 0)
            throw std::runtime_error("GP4 inner PFSC is missing or has an invalid block-aligned size.");
        if ((outer.size() % kPfsBlockSize) != 0)
            throw std::runtime_error("GP4 outer PFS size is not aligned to 0x10000-byte blocks.");

        report.param_sfo_bytes = sfo.size();
        report.icon0_bytes = icon.size();
        report.pic1_bytes = pic.size();
        report.outer_pfs_bytes = outer.size();
        report.inner_pfsc_bytes = pfsc_size;
        report.outer_pfs_path = outer_path.string();
        report.inner_pfsc_path = pfsc_path.string();
        report.outer_pfs_image = std::move(outer);
        report.body_payloads.push_back({kEntryParamSfo, std::move(sfo)});
        report.body_payloads.push_back({kEntryIcon0Png, std::move(icon)});
        report.body_payloads.push_back({kEntryPic1Png, std::move(pic)});
        report.valid = true;
    } catch (const std::exception& e) {
        report.error = e.what();
        report.valid = false;
        report.body_payloads.clear();
        report.outer_pfs_image.clear();
        report.param_sfo_bytes = 0;
        report.icon0_bytes = 0;
        report.pic1_bytes = 0;
        report.outer_pfs_bytes = 0;
        report.inner_pfsc_bytes = 0;
    } catch (...) {
        report.error = "Unknown native error while mapping real project PKG payloads.";
        report.valid = false;
        report.body_payloads.clear();
        report.outer_pfs_image.clear();
    }
    return report;
}

} // namespace themepkg::pkgformat
