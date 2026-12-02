#include "pfs_external_file.h"

#include "pfs_external_image.h"

#include <fstream>
#include <limits>
#include <stdexcept>

namespace themepkg::pfs {

uint64_t write_outer_pfs_image_file(
    const std::string& output_path,
    const PfsExternalLayout& layout,
    const std::vector<uint8_t>& pfsc_payload) {
    if (output_path.empty()) {
        throw std::invalid_argument("Output path must not be empty");
    }

    // Build first: malformed layout/payload must never truncate an existing file.
    const std::vector<uint8_t> image =
        build_outer_pfs_image(layout, pfsc_payload);

    if (image.empty()) {
        throw std::invalid_argument("Refusing to write an empty PFS image");
    }
    if (image.size() > static_cast<size_t>(
            std::numeric_limits<std::streamsize>::max())) {
        throw std::length_error("PFS image exceeds stream write limit");
    }

    std::ofstream output(output_path, std::ios::binary | std::ios::out | std::ios::trunc);
    if (!output.is_open()) {
        throw std::runtime_error("Could not open PFS image output file");
    }

    output.write(reinterpret_cast<const char*>(image.data()),
                 static_cast<std::streamsize>(image.size()));
    output.flush();
    if (!output.good()) {
        output.close();
        throw std::runtime_error("Failed while writing PFS image output file");
    }

    output.close();
    if (output.fail()) {
        throw std::runtime_error("Failed to close PFS image output file");
    }

    return static_cast<uint64_t>(image.size());
}

} // namespace themepkg::pfs
