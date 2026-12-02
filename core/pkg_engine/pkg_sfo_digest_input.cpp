#include "pkg_sfo_digest_input.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ps4theme::pkg {
namespace {

constexpr std::uint32_t kPkgParamSfoEntryId = 0x00001000U;
constexpr std::uint32_t kEncryptedFlag = 0x80000000U;
constexpr std::size_t kPkgHeaderMinimum = 0x1100U;
constexpr std::size_t kMetaRecordSize = 0x20U;
constexpr std::size_t kSfoHeaderSize = 0x14U;
constexpr std::size_t kSfoIndexSize = 0x10U;
constexpr std::uint32_t kSfoVersion = 0x00000101U;
constexpr std::uint16_t kSfoUtf8Special = 0x0004U;
constexpr std::uint16_t kSfoUtf8 = 0x0204U;
constexpr std::uint16_t kSfoInteger = 0x0404U;

bool range_ok(std::uint64_t offset, std::uint64_t length, std::size_t total) {
    return offset <= static_cast<std::uint64_t>(total) &&
           length <= static_cast<std::uint64_t>(total) - offset;
}

std::uint16_t read_le16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8U);
}

std::uint32_t read_le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8U) |
           (static_cast<std::uint32_t>(p[2]) << 16U) |
           (static_cast<std::uint32_t>(p[3]) << 24U);
}

std::uint32_t read_be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24U) |
           (static_cast<std::uint32_t>(p[1]) << 16U) |
           (static_cast<std::uint32_t>(p[2]) << 8U) |
           static_cast<std::uint32_t>(p[3]);
}

std::uint64_t read_be64(const std::uint8_t* p) {
    return (static_cast<std::uint64_t>(read_be32(p)) << 32U) | read_be32(p + 4U);
}

void write_le16(std::vector<std::uint8_t>& out, std::size_t offset, std::uint16_t value) {
    out[offset] = static_cast<std::uint8_t>(value);
    out[offset + 1U] = static_cast<std::uint8_t>(value >> 8U);
}

void write_le32(std::vector<std::uint8_t>& out, std::size_t offset, std::uint32_t value) {
    out[offset] = static_cast<std::uint8_t>(value);
    out[offset + 1U] = static_cast<std::uint8_t>(value >> 8U);
    out[offset + 2U] = static_cast<std::uint8_t>(value >> 16U);
    out[offset + 3U] = static_cast<std::uint8_t>(value >> 24U);
}

bool valid_utf8(const std::uint8_t* data, std::size_t size) {
    std::size_t i = 0;
    while (i < size) {
        const std::uint8_t c = data[i];
        if (c <= 0x7FU) {
            ++i;
            continue;
        }
        std::uint32_t codepoint = 0;
        std::size_t continuation = 0;
        if (c >= 0xC2U && c <= 0xDFU) {
            codepoint = c & 0x1FU;
            continuation = 1U;
        } else if (c >= 0xE0U && c <= 0xEFU) {
            codepoint = c & 0x0FU;
            continuation = 2U;
        } else if (c >= 0xF0U && c <= 0xF4U) {
            codepoint = c & 0x07U;
            continuation = 3U;
        } else {
            return false;
        }
        if (continuation > size - i - 1U) return false;
        for (std::size_t j = 1U; j <= continuation; ++j) {
            const std::uint8_t next = data[i + j];
            if ((next & 0xC0U) != 0x80U) return false;
            codepoint = (codepoint << 6U) | (next & 0x3FU);
        }
        if ((continuation == 1U && codepoint < 0x80U) ||
            (continuation == 2U && codepoint < 0x800U) ||
            (continuation == 3U && codepoint < 0x10000U) ||
            (codepoint >= 0xD800U && codepoint <= 0xDFFFU) ||
            codepoint > 0x10FFFFU) {
            return false;
        }
        i += continuation + 1U;
    }
    return true;
}

struct SfoValue {
    std::string name;
    std::uint16_t format = 0;
    std::uint32_t max_length = 0;
    std::vector<std::uint8_t> encoded_value;
    std::string text_value;
    std::uint32_t integer_value = 0;
};

struct ParsedSfo {
    std::vector<SfoValue> values;
};

std::string read_ascii_key(const std::uint8_t* bytes, std::size_t begin, std::size_t limit) {
    if (begin >= limit) throw std::runtime_error("SFO key offset points outside the key table.");
    std::size_t end = begin;
    while (end < limit && bytes[end] != 0U) {
        if (bytes[end] > 0x7FU) throw std::runtime_error("SFO key contains non-ASCII bytes.");
        ++end;
    }
    if (end == limit) throw std::runtime_error("SFO key is not NUL-terminated inside the key table.");
    if (end == begin) throw std::runtime_error("SFO contains an empty key name.");
    return std::string(reinterpret_cast<const char*>(bytes + begin), end - begin);
}

ParsedSfo parse_sfo(const std::uint8_t* bytes, std::size_t size) {
    if (bytes == nullptr || size < kSfoHeaderSize) throw std::runtime_error("param.sfo is truncated before its header.");
    static constexpr std::uint8_t kSfoMagic[4] = {0x00U, 'P', 'S', 'F'};
    if (std::memcmp(bytes, kSfoMagic, sizeof(kSfoMagic)) != 0) throw std::runtime_error("param.sfo has an invalid 00 50 53 46 magic.");

    const std::uint32_t version = read_le32(bytes + 4U);
    const std::uint32_t key_table_offset = read_le32(bytes + 8U);
    const std::uint32_t data_table_offset = read_le32(bytes + 12U);
    const std::uint32_t count = read_le32(bytes + 16U);
    if (version != kSfoVersion) throw std::runtime_error("Unsupported param.sfo version; expected 0x00000101.");
    if (count == 0U || count > 1024U) throw std::runtime_error("param.sfo has an invalid entry count.");
    const std::uint64_t index_bytes = static_cast<std::uint64_t>(count) * kSfoIndexSize;
    if (!range_ok(kSfoHeaderSize, index_bytes, size)) throw std::runtime_error("param.sfo index table is truncated.");
    if (key_table_offset < kSfoHeaderSize + index_bytes || key_table_offset >= size ||
        data_table_offset < key_table_offset || data_table_offset > size) {
        throw std::runtime_error("param.sfo key/data table offsets are invalid.");
    }

    ParsedSfo parsed;
    parsed.values.reserve(count);
    std::unordered_map<std::string, bool> seen_names;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t index_offset = kSfoHeaderSize + static_cast<std::size_t>(i) * kSfoIndexSize;
        const std::uint16_t key_offset = read_le16(bytes + index_offset);
        const std::uint16_t format = read_le16(bytes + index_offset + 2U);
        const std::uint32_t length = read_le32(bytes + index_offset + 4U);
        const std::uint32_t max_length = read_le32(bytes + index_offset + 8U);
        const std::uint32_t data_offset = read_le32(bytes + index_offset + 12U);
        const std::size_t key_begin = static_cast<std::size_t>(key_table_offset) + key_offset;
        const std::string name = read_ascii_key(bytes, key_begin, data_table_offset);
        if (!seen_names.emplace(name, true).second) throw std::runtime_error("param.sfo contains a duplicate key: " + name);
        if (max_length < length) throw std::runtime_error("SFO value max length is smaller than its serialized length: " + name);
        if (!range_ok(static_cast<std::uint64_t>(data_table_offset) + data_offset, max_length, size)) {
            throw std::runtime_error("SFO value data range is out of bounds: " + name);
        }

        SfoValue value;
        value.name = name;
        value.format = format;
        value.max_length = max_length;
        const std::size_t value_offset = static_cast<std::size_t>(data_table_offset) + data_offset;
        const std::uint8_t* value_bytes = bytes + value_offset;
        if (format == kSfoInteger) {
            if (length != 4U || max_length != 4U) throw std::runtime_error("Integer SFO value must have length/max length 4: " + name);
            value.integer_value = read_le32(value_bytes);
            value.encoded_value.assign(value_bytes, value_bytes + 4U);
        } else if (format == kSfoUtf8) {
            if (length == 0U || value_bytes[length - 1U] != 0U) throw std::runtime_error("UTF-8 SFO value is not NUL-terminated: " + name);
            const std::size_t text_length = static_cast<std::size_t>(length - 1U);
            if (!valid_utf8(value_bytes, text_length)) throw std::runtime_error("UTF-8 SFO value contains malformed UTF-8: " + name);
            value.text_value.assign(reinterpret_cast<const char*>(value_bytes), text_length);
            value.encoded_value.assign(value_bytes, value_bytes + length);
        } else if (format == kSfoUtf8Special) {
            if (!valid_utf8(value_bytes, length)) throw std::runtime_error("Special UTF-8 SFO value contains malformed UTF-8: " + name);
            value.text_value.assign(reinterpret_cast<const char*>(value_bytes), length);
            value.encoded_value.assign(value_bytes, value_bytes + length);
        } else {
            throw std::runtime_error("Unsupported SFO value format for key " + name + ": " + std::to_string(format));
        }
        parsed.values.push_back(std::move(value));
    }
    return parsed;
}

std::vector<std::uint8_t> serialize_sfo_like_liborbis(ParsedSfo parsed) {
    std::sort(parsed.values.begin(), parsed.values.end(), [](const SfoValue& a, const SfoValue& b) {
        return a.name < b.name;
    });

    std::uint64_t key_table_size = 0;
    std::uint64_t data_table_size = 0;
    for (const SfoValue& value : parsed.values) {
        key_table_size += value.name.size() + 1U;
        data_table_size += value.max_length;
    }
    const std::uint64_t key_table_offset = kSfoHeaderSize + parsed.values.size() * kSfoIndexSize;
    std::uint64_t data_table_offset = key_table_offset + key_table_size;
    data_table_offset = (data_table_offset + 3U) & ~std::uint64_t(3U);
    const std::uint64_t file_size = data_table_offset + data_table_size;
    if (file_size > std::numeric_limits<std::size_t>::max() || file_size > 16U * 1024U * 1024U) {
        throw std::runtime_error("Serialized param.sfo would exceed the 16 MiB safety limit.");
    }

    std::vector<std::uint8_t> out(static_cast<std::size_t>(file_size), 0U);
    // LibOrbisPkg writes 0x00505346 as a big-endian magic, then LE fields.
    out[0] = 0x00U; out[1] = 'P'; out[2] = 'S'; out[3] = 'F';
    write_le32(out, 4U, kSfoVersion);
    write_le32(out, 8U, static_cast<std::uint32_t>(key_table_offset));
    write_le32(out, 12U, static_cast<std::uint32_t>(data_table_offset));
    write_le32(out, 16U, static_cast<std::uint32_t>(parsed.values.size()));

    std::uint32_t key_offset = 0U;
    std::uint32_t data_offset = 0U;
    for (std::size_t i = 0; i < parsed.values.size(); ++i) {
        const SfoValue& value = parsed.values[i];
        std::vector<std::uint8_t> encoded;
        if (value.format == kSfoInteger) {
            encoded.resize(4U);
            write_le32(encoded, 0U, value.integer_value);
        } else {
            encoded.assign(value.text_value.begin(), value.text_value.end());
            if (value.format == kSfoUtf8) encoded.push_back(0U);
        }
        if (encoded.size() > value.max_length) throw std::runtime_error("Serialized value exceeds max length: " + value.name);

        const std::size_t index_offset = kSfoHeaderSize + i * kSfoIndexSize;
        write_le16(out, index_offset, static_cast<std::uint16_t>(key_offset));
        write_le16(out, index_offset + 2U, value.format);
        write_le32(out, index_offset + 4U, static_cast<std::uint32_t>(encoded.size()));
        write_le32(out, index_offset + 8U, value.max_length);
        write_le32(out, index_offset + 12U, data_offset);

        const std::size_t key_write_offset = static_cast<std::size_t>(key_table_offset) + key_offset;
        std::copy(value.name.begin(), value.name.end(), out.begin() + static_cast<std::ptrdiff_t>(key_write_offset));
        out[key_write_offset + value.name.size()] = 0U;
        const std::size_t data_write_offset = static_cast<std::size_t>(data_table_offset) + data_offset;
        std::copy(encoded.begin(), encoded.end(), out.begin() + static_cast<std::ptrdiff_t>(data_write_offset));

        key_offset += static_cast<std::uint32_t>(value.name.size() + 1U);
        data_offset += value.max_length;
    }
    return out;
}

const SfoValue* find_value(const ParsedSfo& sfo, const std::string& key) {
    const auto it = std::find_if(sfo.values.begin(), sfo.values.end(), [&](const SfoValue& value) {
        return value.name == key;
    });
    return it == sfo.values.end() ? nullptr : &*it;
}

std::string format_sfo_value(const SfoValue& value) {
    if (value.format == kSfoInteger) {
        static constexpr char kHex[] = "0123456789abcdef";
        std::string result = "0x00000000";
        std::uint32_t n = value.integer_value;
        for (int i = 9; i >= 2; --i) {
            result[static_cast<std::size_t>(i)] = kHex[n & 0x0FU];
            n >>= 4U;
        }
        return result;
    }
    return value.text_value;
}

std::string create_major_param_string(const ParsedSfo& sfo) {
    const SfoValue* attribute = find_value(sfo, "ATTRIBUTE");
    const SfoValue* category = find_value(sfo, "CATEGORY");
    const SfoValue* format = find_value(sfo, "FORMAT");
    const SfoValue* pubtoolver = find_value(sfo, "PUBTOOLVER");
    if (attribute == nullptr || category == nullptr || format == nullptr || pubtoolver == nullptr) {
        throw std::runtime_error("param.sfo is missing one of the required major-param keys: ATTRIBUTE, CATEGORY, FORMAT or PUBTOOLVER.");
    }

    std::string result = "ATTRIBUTE" + format_sfo_value(*attribute);
    if (const SfoValue* attribute2 = find_value(sfo, "ATTRIBUTE2")) {
        result += "ATTRIBUTE2" + format_sfo_value(*attribute2);
    }
    result += "CATEGORY" + format_sfo_value(*category);
    result += "FORMAT" + format_sfo_value(*format);
    result += "PUBTOOLVER" + format_sfo_value(*pubtoolver);
    for (unsigned char c : result) {
        if (c > 0x7FU) throw std::runtime_error("CreateMajorParamString produced non-ASCII bytes; LibOrbisPkg hashes it as ASCII.");
    }
    return result;
}

} // namespace

bool read_param_sfo_string_field(
    const std::uint8_t* sfo_data,
    std::size_t sfo_size,
    const std::string& field_name,
    std::string* value,
    std::string* error) {
    if (value == nullptr || error == nullptr) return false;
    value->clear();
    error->clear();
    try {
        if (field_name.empty())
            throw std::runtime_error("PARAM.SFO field name is empty.");
        const ParsedSfo parsed = parse_sfo(sfo_data, sfo_size);
        const SfoValue* field = find_value(parsed, field_name);
        if (field == nullptr)
            throw std::runtime_error("PARAM.SFO is missing required field: " + field_name);
        if (field->format != kSfoUtf8 && field->format != kSfoUtf8Special)
            throw std::runtime_error("PARAM.SFO field is not a UTF-8 string: " + field_name);
        *value = field->text_value;
        if (value->empty())
            throw std::runtime_error("PARAM.SFO string field is empty: " + field_name);
        return true;
    } catch (const std::exception& ex) {
        *value = std::string();
        *error = ex.what();
        return false;
    } catch (...) {
        *value = std::string();
        *error = "Unknown error while reading a PARAM.SFO string field.";
        return false;
    }
}

bool build_param_sfo_digest_inputs_from_plaintext(
    const std::uint8_t* sfo_data,
    std::size_t sfo_size,
    DigestInputs* digest_inputs,
    ParamSfoDigestInfo* info,
    std::string* error) {
    if (digest_inputs == nullptr || info == nullptr || error == nullptr) return false;
    *digest_inputs = DigestInputs{};
    *info = ParamSfoDigestInfo{};
    error->clear();
    try {
        if (sfo_data == nullptr || sfo_size == 0U)
            throw std::runtime_error("Plaintext project param.sfo is null or empty.");
        const ParsedSfo parsed = parse_sfo(sfo_data, sfo_size);
        std::vector<std::uint8_t> serialized = serialize_sfo_like_liborbis(parsed);
        if (serialized.size() != sfo_size ||
            std::memcmp(serialized.data(), sfo_data, sfo_size) != 0)
            throw std::runtime_error("LibOrbisPkg-compatible serialization differs from the project's source param.sfo bytes.");
        const std::string major = create_major_param_string(parsed);
        digest_inputs->param_sfo_plain = std::move(serialized);
        digest_inputs->major_param_string = major;
        info->serialized_size = digest_inputs->param_sfo_plain.size();
        info->serialized_matches_entry = true;
        info->major_param_string = major;
        return true;
    } catch (const std::exception& ex) {
        *error = ex.what();
        *digest_inputs = DigestInputs{};
        *info = ParamSfoDigestInfo{};
        return false;
    }
}

bool extract_param_sfo_digest_inputs(
    const std::uint8_t* pkg_data,
    std::size_t pkg_size,
    DigestInputs* digest_inputs,
    ParamSfoDigestInfo* info,
    std::string* error) {
    if (digest_inputs == nullptr || info == nullptr || error == nullptr) return false;
    *digest_inputs = DigestInputs{};
    *info = ParamSfoDigestInfo{};
    error->clear();

    try {
        if (pkg_data == nullptr || pkg_size < kPkgHeaderMinimum) throw std::runtime_error("PKG is null or too short to contain the header and digest area.");
        static constexpr std::uint8_t kPkgMagic[4] = {0x7FU, 'C', 'N', 'T'};
        if (std::memcmp(pkg_data, kPkgMagic, sizeof(kPkgMagic)) != 0) throw std::runtime_error("Invalid PKG magic.");

        const std::uint32_t entry_count = read_be32(pkg_data + 0x10U);
        const std::uint32_t meta_offset = read_be32(pkg_data + 0x18U);
        const std::uint32_t meta_size = read_be32(pkg_data + 0x1CU);
        const std::uint64_t body_offset = read_be64(pkg_data + 0x20U);
        const std::uint64_t body_size = read_be64(pkg_data + 0x28U);
        if (entry_count == 0U || entry_count > 4096U || meta_size < static_cast<std::uint64_t>(entry_count) * kMetaRecordSize ||
            !range_ok(meta_offset, static_cast<std::uint64_t>(entry_count) * kMetaRecordSize, pkg_size)) {
            throw std::runtime_error("PKG metadata table is invalid or truncated.");
        }
        if (!range_ok(body_offset, body_size, pkg_size)) throw std::runtime_error("PKG body range is invalid.");
        const std::uint64_t body_end = static_cast<std::uint64_t>(body_offset) + body_size;

        bool found = false;
        std::uint32_t flags1 = 0U;
        std::uint32_t entry_offset = 0U;
        std::uint32_t entry_size = 0U;
        for (std::uint32_t i = 0; i < entry_count; ++i) {
            const std::size_t record = static_cast<std::size_t>(meta_offset) + static_cast<std::size_t>(i) * kMetaRecordSize;
            const std::uint32_t id = read_be32(pkg_data + record);
            if (id != kPkgParamSfoEntryId) continue;
            if (found) throw std::runtime_error("PKG contains duplicate PARAM_SFO metadata entries.");
            found = true;
            flags1 = read_be32(pkg_data + record + 8U);
            entry_offset = read_be32(pkg_data + record + 16U);
            entry_size = read_be32(pkg_data + record + 20U);
        }
        if (!found) throw std::runtime_error("PKG metadata does not contain PARAM_SFO entry ID 0x1000.");
        if ((flags1 & kEncryptedFlag) != 0U) throw std::runtime_error("PARAM_SFO entry is encrypted; this stage only parses an unencrypted SFO.");
        if (entry_offset < body_offset || static_cast<std::uint64_t>(entry_offset) + entry_size > body_end ||
            !range_ok(entry_offset, entry_size, pkg_size)) {
            throw std::runtime_error("PARAM_SFO entry is outside the PKG body or file.");
        }

        const ParsedSfo parsed = parse_sfo(pkg_data + entry_offset, entry_size);
        std::vector<std::uint8_t> serialized = serialize_sfo_like_liborbis(parsed);
        const std::string major = create_major_param_string(parsed);
        const bool raw_match = serialized.size() == entry_size &&
            std::memcmp(serialized.data(), pkg_data + entry_offset, entry_size) == 0;

        digest_inputs->param_sfo_plain = std::move(serialized);
        digest_inputs->major_param_string = major;
        info->entry_id = kPkgParamSfoEntryId;
        info->entry_flags1 = flags1;
        info->entry_offset = entry_offset;
        info->entry_size = entry_size;
        info->serialized_size = digest_inputs->param_sfo_plain.size();
        info->serialized_matches_entry = raw_match;
        info->major_param_string = major;
        return true;
    } catch (const std::exception& ex) {
        *error = ex.what();
        *digest_inputs = DigestInputs{};
        *info = ParamSfoDigestInfo{};
        return false;
    }
}

} // namespace ps4theme::pkg
