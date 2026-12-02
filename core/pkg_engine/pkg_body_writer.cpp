#include "pkg_body_writer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace themepkg {
namespace pkgformat {
namespace {

constexpr uint32_t kGeneratedMetasId = kEntryMetas;
constexpr uint32_t kGeneratedNamesId = kEntryNames;
constexpr uint32_t kDigestTableId = kEntryDigests;
constexpr size_t kZeroChunkSize = 64u * 1024u;

void validate_plan(const PkgLayoutPlan& plan) {
    if (plan.records.empty())
        throw std::runtime_error("PKG body plan contains no metadata records.");
    if (plan.body_size == 0 || plan.body_offset > std::numeric_limits<uint64_t>::max() - plan.body_size)
        throw std::runtime_error("PKG body range is empty or overflows 64-bit offsets.");
    const uint64_t body_end = plan.body_offset + plan.body_size;
    if (plan.pfs_image_offset != body_end)
        throw std::runtime_error("PKG PFS offset does not immediately follow the planned body.");
    if (plan.pfs_image_size == 0 ||
        plan.pfs_image_offset > std::numeric_limits<uint64_t>::max() - plan.pfs_image_size ||
        plan.package_size != plan.pfs_image_offset + plan.pfs_image_size)
        throw std::runtime_error("PKG package/PFS size fields are inconsistent or overflow 64-bit offsets.");
    if (plan.records.size() > std::numeric_limits<uint32_t>::max() / kPkgMetaRecordSize)
        throw std::runtime_error("PKG metadata record count overflows its serialized size.");
    if (plan.meta_table_bytes.size() != plan.records.size() * kPkgMetaRecordSize)
        throw std::runtime_error("Serialized METAS bytes do not match the metadata record count.");
    if (plan.name_table_bytes.empty() || plan.name_table_bytes.front() != 0)
        throw std::runtime_error("ENTRY_NAMES must begin with the empty filename at offset zero.");

    std::set<uint32_t> ids;
    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    ranges.reserve(plan.records.size());
    const PkgMetaRecord* metas = nullptr;
    const PkgMetaRecord* names = nullptr;
    const PkgMetaRecord* digests = nullptr;

    for (const auto& record : plan.records) {
        if (!ids.insert(record.id).second)
            throw std::runtime_error("PKG layout contains duplicate metadata entry IDs.");
        if (record.data_offset < plan.body_offset)
            throw std::runtime_error("PKG entry starts before the body offset.");
        const uint64_t start = record.data_offset;
        const uint64_t size = record.data_size;
        if (start > std::numeric_limits<uint64_t>::max() - size)
            throw std::runtime_error("PKG entry range overflows 64-bit offsets.");
        const uint64_t end = start + size;
        if (end > body_end)
            throw std::runtime_error("PKG entry extends beyond the planned body.");
        if (size != 0) ranges.emplace_back(start, end);
        if (record.id == kGeneratedMetasId) metas = &record;
        if (record.id == kGeneratedNamesId) names = &record;
        if (record.id == kDigestTableId) digests = &record;
    }

    if (!metas || !names || !digests)
        throw std::runtime_error("PKG layout must contain METAS, ENTRY_NAMES, and DIGESTS.");
    if (metas->data_offset != plan.meta_table_offset || metas->data_size != plan.meta_table_bytes.size())
        throw std::runtime_error("METAS metadata does not match the generated table bytes.");
    if (names->data_size != plan.name_table_bytes.size())
        throw std::runtime_error("ENTRY_NAMES metadata does not match the generated name table bytes.");
    if (digests->data_size != plan.records.size() * 32u)
        throw std::runtime_error("DIGESTS metadata must reserve one 32-byte hash per PKG entry.");

    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i) {
        if (ranges[i].first < ranges[i - 1].second)
            throw std::runtime_error("PKG entry payload ranges overlap.");
    }
}

void write_at(std::ostream& output, uint64_t offset, const uint8_t* data, size_t size) {
    if (offset > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()))
        throw std::runtime_error("PKG output offset exceeds the stream implementation limit.");
    if (size > static_cast<size_t>(std::numeric_limits<std::streamsize>::max()))
        throw std::runtime_error("PKG payload chunk exceeds the stream write limit.");
    if (!output)
        throw std::runtime_error("PKG output stream was already in a failed state before seeking.");
    output.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!output)
        throw std::runtime_error("Could not seek to requested PKG body offset " + std::to_string(offset) + ".");
    if (size != 0) {
        output.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        if (!output)
            throw std::runtime_error("Failed while writing PKG body bytes.");
    }
}

void write_zero_range(std::ostream& output, uint64_t start, uint64_t size) {
    const std::array<uint8_t, kZeroChunkSize> zeros{};
    uint64_t written = 0;
    while (written < size) {
        const size_t chunk = static_cast<size_t>(std::min<uint64_t>(zeros.size(), size - written));
        write_at(output, start + written, zeros.data(), chunk);
        written += chunk;
    }
}

} // namespace

PkgBodyWriteReport write_theme_pkg_body(
        std::ostream& output,
        const PkgLayoutPlan& plan,
        const std::vector<PkgBodyPayload>& payloads,
        const PkgBodyWriteOptions& options) {
    validate_plan(plan);

    std::map<uint32_t, const std::vector<uint8_t>*> payload_by_id;
    for (const auto& payload : payloads) {
        if (payload.id == kGeneratedMetasId || payload.id == kGeneratedNamesId)
            throw std::runtime_error("METAS and ENTRY_NAMES are generated from the layout; do not pass overrides.");
        if (!payload_by_id.emplace(payload.id, &payload.bytes).second)
            throw std::runtime_error("Duplicate PKG payload supplied for one entry ID.");
    }

    std::map<uint32_t, std::vector<uint8_t>> generated;
    generated.emplace(kGeneratedMetasId, plan.meta_table_bytes);
    generated.emplace(kGeneratedNamesId, plan.name_table_bytes);

    const auto digest_record = std::find_if(plan.records.begin(), plan.records.end(), [](const PkgMetaRecord& record) {
        return record.id == kDigestTableId;
    });
    if (digest_record == plan.records.end())
        throw std::runtime_error("DIGESTS record disappeared after layout validation.");

    const auto supplied_digests = payload_by_id.find(kDigestTableId);
    if (supplied_digests == payload_by_id.end() && options.zero_initialize_missing_digest_table) {
        generated.emplace(kDigestTableId, std::vector<uint8_t>(digest_record->data_size, 0));
    }

    // Validate every required payload and its size before changing the output stream.
    std::set<uint32_t> known_ids;
    for (const auto& record : plan.records) {
        known_ids.insert(record.id);
        if (generated.find(record.id) != generated.end()) continue;
        const auto it = payload_by_id.find(record.id);
        if (it == payload_by_id.end())
            throw std::runtime_error("Missing payload for PKG entry ID " + std::to_string(record.id) + ".");
        if (it->second->size() != record.data_size)
            throw std::runtime_error("Payload size does not match metadata for PKG entry ID " + std::to_string(record.id) + ".");
    }
    for (const auto& item : payload_by_id) {
        if (known_ids.find(item.first) == known_ids.end())
            throw std::runtime_error("Payload supplied for an unknown PKG entry ID.");
    }
    if (supplied_digests != payload_by_id.end() && supplied_digests->second->size() != digest_record->data_size)
        throw std::runtime_error("DIGESTS payload size does not match its metadata reservation.");

    PkgBodyWriteReport report;
    report.entries_written = static_cast<uint32_t>(plan.records.size());
    report.body_offset = plan.body_offset;
    report.body_size = plan.body_size;
    report.body_end = plan.body_offset + plan.body_size;

    if (options.clear_body_region) {
        write_zero_range(output, plan.body_offset, plan.body_size);
        uint64_t occupied = 0;
        for (const auto& record : plan.records) occupied += record.data_size;
        if (occupied > plan.body_size)
            throw std::runtime_error("PKG entry bytes exceed the planned body size.");
        report.body_padding_bytes = plan.body_size - occupied;
    }

    for (const auto& record : plan.records) {
        const std::vector<uint8_t>* bytes = nullptr;
        const auto generated_it = generated.find(record.id);
        if (generated_it != generated.end()) {
            bytes = &generated_it->second;
        } else {
            bytes = payload_by_id.at(record.id);
        }
        write_at(output, record.data_offset, bytes->data(), bytes->size());
        report.payload_bytes_written += bytes->size();
    }

    output.flush();
    if (!output)
        throw std::runtime_error("Failed to flush the completed PKG body to the output stream.");
    return report;
}

} // namespace pkgformat
} // namespace themepkg
