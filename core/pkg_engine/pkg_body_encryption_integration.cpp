#include "pkg_body_encryption_integration.h"
#include "pkg_entry_encryption.h"

#include <map>
#include <set>
#include <stdexcept>

namespace themepkg::pkgformat {

PkgBodyWriteReport write_theme_pkg_body_with_encryption(
        std::ostream& output,
        const PkgLayoutPlan& plan,
        const std::vector<PkgBodyPayload>& plaintext_payloads,
        const PkgEncryptedBodyOptions& options) {
    if (options.content_id.size() != 36)
        throw std::invalid_argument("PKG content ID must contain exactly 36 ASCII characters.");
    if (options.passcode.size() != 32)
        throw std::invalid_argument("PKG passcode must contain exactly 32 ASCII characters.");

    std::map<uint32_t, const PkgMetaRecord*> metadata;
    for (const auto& record : plan.records) {
        if (!metadata.emplace(record.id, &record).second)
            throw std::invalid_argument("Duplicate PKG metadata ID in body plan.");
    }

    std::vector<PkgBodyPayload> on_disk_payloads;
    on_disk_payloads.reserve(plaintext_payloads.size());
    std::set<uint32_t> seen;
    for (const auto& payload : plaintext_payloads) {
        if (!seen.insert(payload.id).second)
            throw std::invalid_argument("Duplicate plaintext payload ID.");
        const auto found = metadata.find(payload.id);
        if (found == metadata.end())
            throw std::invalid_argument("Plaintext payload ID is absent from PKG metadata.");
        const auto& meta = *found->second;
        if (payload.bytes.size() != meta.data_size)
            throw std::invalid_argument("Plaintext payload size differs from PKG metadata.");

        PkgBodyPayload disk_payload;
        disk_payload.id = payload.id;
        if ((meta.flags1 & 0x80000000u) != 0) {
            if (payload.id == kEntryMetas || payload.id == kEntryNames || payload.id == kEntryDigests)
                throw std::invalid_argument("Generated metadata/name/digest tables cannot be encrypted by this wrapper.");
            ps4theme::pkg::EntryMetaForEncryption enc_meta;
            enc_meta.id = meta.id;
            enc_meta.name_table_offset = meta.name_table_offset;
            enc_meta.flags1 = meta.flags1;
            enc_meta.flags2 = meta.flags2;
            enc_meta.data_offset = meta.data_offset;
            enc_meta.data_size = meta.data_size;
            disk_payload.bytes = ps4theme::pkg::encrypt_pkg_entry(
                payload.bytes, enc_meta, options.content_id, options.passcode);
        } else {
            disk_payload.bytes = payload.bytes;
        }
        on_disk_payloads.push_back(std::move(disk_payload));
    }

    PkgBodyWriteOptions body_options;
    body_options.clear_body_region = options.clear_body_region;
    body_options.zero_initialize_missing_digest_table = options.zero_initialize_missing_digest_table;
    return write_theme_pkg_body(output, plan, on_disk_payloads, body_options);
}

} // namespace themepkg::pkgformat
