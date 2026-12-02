#include "pfs_external_pipeline.h"

#include "pfs_external_hmac.h"
#include "pfs_external_source_stream.h"
#include "pfs_external_xts.h"

#include <cstdio>
#include <stdexcept>
#include <string>
#include <sys/stat.h>

namespace themepkg::pfs {
namespace {

uint64_t inspect_regular_file_size(const std::string& path, const char* label) {
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) {
        throw std::runtime_error(std::string("Could not inspect ") + label);
    }
    if (!S_ISREG(info.st_mode) || info.st_size < 0) {
        throw std::invalid_argument(std::string(label) + " must be a regular file");
    }
    return static_cast<uint64_t>(info.st_size);
}

void reject_same_existing_file(const std::string& output_path,
                               const std::string& input_path) {
    struct stat output_info {};
    struct stat input_info {};
    if (::stat(output_path.c_str(), &output_info) == 0 &&
        ::stat(input_path.c_str(), &input_info) == 0 &&
        output_info.st_dev == input_info.st_dev &&
        output_info.st_ino == input_info.st_ino) {
        throw std::invalid_argument("Outer-PFS output must not be the PFSC input file");
    }
}

PfsExternalBuildResult inspect_input_and_layout(const std::string& input_pfsc_path) {
    PfsExternalBuildResult result;
    result.pfsc_source_size = inspect_regular_file_size(input_pfsc_path, "PFSC input");
    result.layout = calculate_outer_pfs_layout(result.pfsc_source_size);
    return result;
}

} // namespace

PfsExternalBuildResult build_outer_pfs_image_from_file(
    const std::string& output_path,
    const std::string& input_pfsc_path) {
    if (output_path.empty()) {
        throw std::invalid_argument("Outer-PFS output path must not be empty");
    }
    if (input_pfsc_path.empty()) {
        throw std::invalid_argument("PFSC input path must not be empty");
    }

    reject_same_existing_file(output_path, input_pfsc_path);
    PfsExternalBuildResult result = inspect_input_and_layout(input_pfsc_path);

    // The lower-level writer reopens the source, verifies its measured size,
    // rejects aliases, and publishes output only after the temporary image is complete.
    result.bytes_written = write_outer_pfs_image_file_streaming_from_file(
        output_path, input_pfsc_path, result.layout);

    const uint64_t actual_output_size = inspect_regular_file_size(
        output_path, "completed outer-PFS output");
    if (result.bytes_written != result.layout.total_size ||
        actual_output_size != result.layout.total_size) {
        throw std::runtime_error("Completed outer-PFS output size differs from planned size");
    }
    return result;
}

PfsExternalBuildResult build_signed_encrypted_outer_pfs_image_from_file(
    const std::string& output_path,
    const std::string& input_pfsc_path,
    const crypto::Key256& ekpfs) {
    if (output_path.empty()) {
        throw std::invalid_argument("Outer-PFS output path must not be empty");
    }
    if (input_pfsc_path.empty()) {
        throw std::invalid_argument("PFSC input path must not be empty");
    }
    reject_same_existing_file(output_path, input_pfsc_path);

    PfsExternalBuildResult result = inspect_input_and_layout(input_pfsc_path);
    const std::string staging_path = output_path + ".pfs-crypto-stage";
    struct stat staging_info {};
    if (::lstat(staging_path.c_str(), &staging_info) == 0) {
        throw std::runtime_error("PFS crypto staging path already exists; inspect or remove it before retrying");
    }

    try {
        result.bytes_written = write_outer_pfs_image_file_streaming_from_file(
            staging_path, input_pfsc_path, result.layout);
        if (result.bytes_written != result.layout.total_size ||
            inspect_regular_file_size(staging_path, "staged outer-PFS image") != result.layout.total_size) {
            throw std::runtime_error("Staged outer-PFS image size differs from planned size");
        }

        // LibOrbisPkg signs the plaintext block contents first. AES-XTS then
        // encrypts the planned sectors, leaving the 64 KiB header and emptyBlock untouched.
        sign_outer_pfs_image_file(staging_path, result.layout, ekpfs);
        result.hmac_signed = true;
        encrypt_outer_pfs_image_file(staging_path, result.layout, ekpfs);
        result.aes_xts_encrypted = true;

        if (inspect_regular_file_size(staging_path, "encrypted outer-PFS image") != result.layout.total_size) {
            throw std::runtime_error("Encrypted outer-PFS image size differs from planned size");
        }
        if (std::rename(staging_path.c_str(), output_path.c_str()) != 0) {
            throw std::runtime_error("Could not atomically publish completed encrypted outer-PFS image");
        }
    } catch (...) {
        std::remove(staging_path.c_str());
        throw;
    }

    return result;
}

} // namespace themepkg::pfs
