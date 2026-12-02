#include "theme_semantic_validator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace themepkg::semantic {
namespace {
namespace fs = std::filesystem;

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::vector<uint8_t> read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) fail("cannot open: " + path.string());
    file.seekg(0, std::ios::end);
    const auto end = file.tellg();
    if (end < 0 || static_cast<uint64_t>(end) > 0x7fffffffULL)
        fail("invalid file size: " + path.string());
    file.seekg(0);
    std::vector<uint8_t> bytes(static_cast<size_t>(end));
    if (!bytes.empty())
        file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file || static_cast<size_t>(file.gcount()) != bytes.size())
        fail("short read: " + path.string());
    return bytes;
}

uint16_t u16(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset > bytes.size() || bytes.size() - offset < 2) fail("truncated u16");
    return static_cast<uint16_t>(bytes[offset]) |
           static_cast<uint16_t>(bytes[offset + 1]) << 8;
}

uint32_t u32(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset > bytes.size() || bytes.size() - offset < 4) fail("truncated u32");
    return static_cast<uint32_t>(bytes[offset]) |
           static_cast<uint32_t>(bytes[offset + 1]) << 8 |
           static_cast<uint32_t>(bytes[offset + 2]) << 16 |
           static_cast<uint32_t>(bytes[offset + 3]) << 24;
}

uint32_t be32(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset > bytes.size() || bytes.size() - offset < 4)
        fail("truncated PNG integer");
    return static_cast<uint32_t>(bytes[offset]) << 24 |
           static_cast<uint32_t>(bytes[offset + 1]) << 16 |
           static_cast<uint32_t>(bytes[offset + 2]) << 8 |
           static_cast<uint32_t>(bytes[offset + 3]);
}

uint32_t crc32(const uint8_t* data, size_t size) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u)));
    }
    return crc ^ 0xffffffffu;
}

struct PngInfo {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t chunks = 0;
};

void validate_function_icon_dimensions(const std::string& relative, const PngInfo& info) {
    constexpr const char* folder = "texture/function_icon/";
    if (relative.rfind(folder, 0) != 0) return;

    const std::string filename = fs::path(relative).filename().string();
    const std::string glow_suffix = "_glow.png";
    const bool glow = filename.size() > glow_suffix.size() &&
        filename.compare(filename.size() - glow_suffix.size(), glow_suffix.size(), glow_suffix) == 0;
    const std::string base = glow
        ? filename.substr(0, filename.size() - glow_suffix.size())
        : (filename.size() > 4 ? filename.substr(0, filename.size() - 4) : filename);

    static const std::array<const char*, 9> slots = {{
        "notification", "community", "friend", "event", "message",
        "party", "trophy", "setting", "power"
    }};
    const bool known = std::find_if(slots.begin(), slots.end(), [&](const char* slot) {
        return base == slot;
    }) != slots.end();
    if (!known) return; // Extra/custom PNGs are validated structurally, not as a known PS4 slot.

    const uint32_t expected = glow ? 152u : 128u;
    if (info.width != expected || info.height != expected) {
        fail(std::string("function icon ") + (glow ? "glow" : "base") +
             " PNG must be " + std::to_string(expected) + "x" + std::to_string(expected) +
             ": " + relative);
    }
}

bool is_known_content_icon(const std::string& filename, bool& is_4k) {
    static const std::array<const char*, 10> names = {{
        "browser", "disc", "discoverlay", "folder", "gallery", "library",
        "livefromps", "shareplay", "tvvideo", "usbmusic"
    }};
    is_4k = false;
    std::string base = filename;
    constexpr const char* suffix_4k = "_4k.png";
    constexpr size_t suffix_4k_size = 7;
    if (base.size() > suffix_4k_size &&
        base.compare(base.size() - suffix_4k_size, suffix_4k_size, suffix_4k) == 0) {
        is_4k = true;
        base.resize(base.size() - suffix_4k_size);
    } else if (base.size() > 4 && base.compare(base.size() - 4, 4, ".png") == 0) {
        base.resize(base.size() - 4);
    } else {
        return false;
    }
    return std::find_if(names.begin(), names.end(), [&](const char* name) {
        return base == name;
    }) != names.end();
}

void validate_known_theme_image_dimensions(const std::string& relative, const PngInfo& info) {
    if (relative == "texture/background/homescreen.png" ||
        relative == "texture/background/background_home.png" ||
        relative == "texture/background/functionscreen.png" ||
        relative == "texture/background/background_functions.png") {
        if (info.width != 1920 || info.height != 1080)
            fail("main theme background PNG must be 1920x1080: " + relative);
        return;
    }

    constexpr const char* content_folder = "texture/content_icon/";
    if (relative.rfind(content_folder, 0) == 0) {
        const std::string filename = fs::path(relative).filename().string();
        bool is_4k = false;
        if (is_known_content_icon(filename, is_4k)) {
            const uint32_t expected = is_4k ? 660u : 512u;
            if (info.width != expected || info.height != expected) {
                fail(std::string(is_4k ? "4K" : "standard") +
                     " content icon must be " + std::to_string(expected) + "x" +
                     std::to_string(expected) + ": " + relative);
            }
        }
        return;
    }

    validate_function_icon_dimensions(relative, info);
}

PngInfo validate_png(const fs::path& path) {
    const auto bytes = read_file(path);
    static constexpr uint8_t signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (bytes.size() < 8 || !std::equal(signature, signature + 8, bytes.begin()))
        fail("invalid PNG signature: " + path.string());

    size_t position = 8;
    bool ihdr = false;
    bool idat = false;
    bool iend = false;
    PngInfo info;

    while (position < bytes.size()) {
        if (bytes.size() - position < 12) fail("truncated PNG chunk: " + path.string());
        const uint32_t length = be32(bytes, position);
        if (static_cast<uint64_t>(length) + 12 > bytes.size() - position)
            fail("PNG chunk exceeds file: " + path.string());

        const uint8_t* type = bytes.data() + position + 4;
        const std::string name(reinterpret_cast<const char*>(type), 4);
        if (!ihdr && name != "IHDR") fail("PNG IHDR is not first: " + path.string());

        const uint32_t expected_crc = be32(bytes, position + 8 + length);
        const uint32_t actual_crc = crc32(bytes.data() + position + 4,
                                          static_cast<size_t>(length) + 4);
        if (expected_crc != actual_crc) fail("PNG CRC mismatch in " + name + ": " + path.string());

        if (name == "IHDR") {
            if (ihdr || length != 13) fail("invalid PNG IHDR: " + path.string());
            ihdr = true;
            info.width = be32(bytes, position + 8);
            info.height = be32(bytes, position + 12);
            const uint8_t depth = bytes[position + 16];
            const uint8_t color = bytes[position + 17];
            const uint8_t compression = bytes[position + 18];
            const uint8_t filter = bytes[position + 19];
            const uint8_t interlace = bytes[position + 20];
            if (!info.width || !info.height || info.width > 8192 || info.height > 8192)
                fail("PNG dimensions out of range: " + path.string());
            const bool valid_profile =
                (color == 6 && (depth == 8 || depth == 16)) ||
                (color == 2 && (depth == 8 || depth == 16)) ||
                (color == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8)) ||
                (color == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) ||
                (color == 4 && (depth == 8 || depth == 16));
            if (!valid_profile || compression != 0 || filter != 0 || interlace > 1)
                fail("unsupported PNG IHDR profile: " + path.string());
        } else if (name == "IDAT") {
            if (!ihdr || iend) fail("misordered PNG IDAT: " + path.string());
            idat = true;
        } else if (name == "IEND") {
            if (length != 0 || !idat || iend) fail("invalid PNG IEND: " + path.string());
            iend = true;
            if (position + 12 != bytes.size()) fail("trailing bytes after PNG IEND: " + path.string());
        } else if ((type[0] & 0x20u) == 0 && name != "PLTE") {
            fail("unknown critical PNG chunk " + name + ": " + path.string());
        }

        position += static_cast<size_t>(length) + 12;
        ++info.chunks;
        if (iend) break;
    }

    if (!ihdr || !idat || !iend) fail("PNG missing required chunks: " + path.string());
    return info;
}

void append_utf8(std::string& output, uint32_t codepoint) {
    if (codepoint == 0 || codepoint > 0x10ffff ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff) ||
        (codepoint < 0x20 && codepoint != 0x09 && codepoint != 0x0a && codepoint != 0x0d) ||
        (codepoint >= 0x7f && codepoint <= 0x9f)) {
        fail("invalid XML character reference");
    }
    if (codepoint <= 0x7f) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7ff) {
        output.push_back(static_cast<char>(0xc0 | (codepoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    } else if (codepoint <= 0xffff) {
        output.push_back(static_cast<char>(0xe0 | (codepoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    } else {
        output.push_back(static_cast<char>(0xf0 | (codepoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
}

std::string decode_xml_entities(const std::string& text) {
    std::string decoded;
    decoded.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        if (text[i] != '&') {
            decoded.push_back(text[i++]);
            continue;
        }

        const size_t end = text.find(';', i + 1);
        if (end == std::string::npos) fail("unterminated XML entity in theme.xml");
        const std::string entity = text.substr(i + 1, end - i - 1);
        if (entity == "amp") decoded.push_back('&');
        else if (entity == "lt") decoded.push_back('<');
        else if (entity == "gt") decoded.push_back('>');
        else if (entity == "quot") decoded.push_back('"');
        else if (entity == "apos") decoded.push_back('\'');
        else if (!entity.empty() && entity[0] == '#') {
            uint32_t codepoint = 0;
            size_t start = 1;
            int base = 10;
            if (start < entity.size() && (entity[start] == 'x' || entity[start] == 'X')) {
                ++start;
                base = 16;
            }
            if (start >= entity.size()) fail("empty numeric XML character reference");
            for (size_t j = start; j < entity.size(); ++j) {
                const unsigned char c = static_cast<unsigned char>(entity[j]);
                unsigned digit = 0;
                if (c >= '0' && c <= '9') digit = c - '0';
                else if (base == 16 && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
                else if (base == 16 && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
                else fail("invalid numeric XML character reference");
                if (digit >= static_cast<unsigned>(base) ||
                    codepoint > (0x10ffffu - digit) / static_cast<unsigned>(base))
                    fail("XML character reference out of range");
                codepoint = codepoint * static_cast<unsigned>(base) + digit;
            }
            append_utf8(decoded, codepoint);
        } else {
            fail("unsupported XML entity in theme.xml: &" + entity + ";");
        }
        i = end + 1;
    }
    return decoded;
}

std::string trim(std::string value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::map<std::string, std::string> parse_theme_xml(const std::vector<uint8_t>& bytes) {
    std::string xml(bytes.begin(), bytes.end());
    if (xml.size() > 1024 * 1024) fail("theme.xml exceeds size limit");
    if (xml.find("<!DOCTYPE") != std::string::npos ||
        xml.find("<!ENTITY") != std::string::npos ||
        xml.find("<script") != std::string::npos)
        fail("unsafe XML construct in theme.xml");

    std::map<std::string, std::string> values;
    size_t position = 0;
    while ((position = xml.find('<', position)) != std::string::npos) {
        if (position + 1 >= xml.size() || xml[position + 1] == '?' ||
            xml[position + 1] == '!' || xml[position + 1] == '/') {
            ++position;
            continue;
        }
        const size_t open_end = xml.find('>', position + 1);
        if (open_end == std::string::npos) fail("malformed opening XML tag");
        const std::string tag = xml.substr(position + 1, open_end - position - 1);
        if (tag == "theme") {
            position = open_end + 1;
            continue;
        }
        if (tag.empty() || tag.find_first_of(" \t\r\n/=") != std::string::npos)
            fail("unsupported XML tag syntax");
        const std::string closing_tag = "</" + tag + ">";
        const size_t close = xml.find(closing_tag, open_end + 1);
        if (close == std::string::npos) fail("missing XML closing tag: " + tag);
        std::string value = trim(xml.substr(open_end + 1, close - open_end - 1));
        if (value.find('<') != std::string::npos)
            fail("nested markup not allowed in theme tag: " + tag);
        value = decode_xml_entities(value);
        if (!values.emplace(tag, value).second)
            fail("duplicate theme XML field: " + tag);
        position = close + closing_tag.size();
    }

    if (xml.find("<theme>") == std::string::npos || xml.find("</theme>") == std::string::npos)
        fail("theme.xml root element missing");

    static const std::array<const char*, 10> required = {{
        "format-version", "themecolor", "label", "fontcolor", "fontshadowcolor",
        "focuscolor", "homescreen-dimmer", "functionscreen-dimmer", "titlename-dimmer",
        "homebgm-enable"
    }};
    for (const char* field : required) {
        if (!values.count(field)) fail(std::string("theme.xml missing field: ") + field);
    }

    if (values["label"].empty() || values["label"].size() > 64)
        fail("theme.xml label invalid");

    const auto valid_color = [](const std::string& value) {
        if (value.size() != 9 || value[0] != '#') return false;
        for (size_t i = 1; i < value.size(); ++i) {
            if (!std::isxdigit(static_cast<unsigned char>(value[i]))) return false;
        }
        return true;
    };
    for (const char* field : {"fontcolor", "fontshadowcolor", "focuscolor",
                              "homescreen-dimmer", "functionscreen-dimmer", "titlename-dimmer"}) {
        if (!valid_color(values[field]))
            fail(std::string("theme.xml invalid ARGB color: ") + field);
    }

    const std::string& music = values["homebgm-enable"];
    if (music != "True" && music != "False" && music != "true" && music != "false")
        fail("theme.xml homebgm-enable must be boolean");
    return values;
}

bool parse_bool(const std::string& value) {
    return value == "True" || value == "true";
}

void validate_at9(const fs::path& path, ThemeSemanticReport& report) {
    const auto bytes = read_file(path);
    if (bytes.size() < 160 || std::string(bytes.begin(), bytes.begin() + 4) != "RIFF" ||
        std::string(bytes.begin() + 8, bytes.begin() + 12) != "WAVE")
        fail("bgm_home.at9 is not RIFF/WAVE");
    if (static_cast<uint64_t>(u32(bytes, 4)) + 8 != bytes.size())
        fail("AT9 RIFF declared size differs from file size");

    size_t position = 12;
    bool fmt = false;
    bool data = false;
    uint16_t expected_block_alignment = 0;

    while (position + 8 <= bytes.size()) {
        const std::string id(reinterpret_cast<const char*>(bytes.data() + position), 4);
        const uint32_t length = u32(bytes, position + 4);
        if (static_cast<uint64_t>(length) + 8 > bytes.size() - position)
            fail("AT9 chunk exceeds file: " + id);
        const size_t payload = position + 8;

        if (id == "fmt ") {
            if (fmt || length < 52) fail("AT9 fmt chunk invalid or truncated (ATRAC9 extension requires at least 52 bytes)");
            fmt = true;
            if (u16(bytes, payload) != 0xfffe || u16(bytes, payload + 2) != 2 ||
                u32(bytes, payload + 4) != 48000 || u16(bytes, payload + 14) != 0 ||
                u16(bytes, payload + 16) != 34 || u16(bytes, payload + 18) != 1024 ||
                u32(bytes, payload + 20) != 3)
                fail("AT9 format profile mismatch (expected stereo ATRAC9 48 kHz)");

            static constexpr uint8_t atrac9_guid[16] = {
                0xd2, 0x42, 0xe1, 0x47, 0xba, 0x36, 0x8d, 0x4d,
                0x88, 0xfc, 0x61, 0x65, 0x4f, 0x8c, 0x83, 0x6c
            };
            if (!std::equal(atrac9_guid, atrac9_guid + 16,
                            bytes.begin() + static_cast<std::ptrdiff_t>(payload + 24)))
                fail("AT9 extensible subtype GUID is not ATRAC9");
            if (u32(bytes, payload + 40) != 1 || bytes[payload + 48] != 0 ||
                bytes[payload + 49] != 0 || bytes[payload + 50] != 0 || bytes[payload + 51] != 0)
                fail("AT9 ATRAC9 codec extension mismatch");

            const uint32_t config = static_cast<uint32_t>(bytes[payload + 44]) << 24 |
                static_cast<uint32_t>(bytes[payload + 45]) << 16 |
                static_cast<uint32_t>(bytes[payload + 46]) << 8 |
                static_cast<uint32_t>(bytes[payload + 47]);
            static constexpr std::array<uint32_t, 4> supported_bitrates = {{72, 96, 120, 144}};
            bool supported_profile = false;
            for (uint32_t bitrate : supported_bitrates) {
                const uint32_t frame_bytes = bitrate * 1000u * 256u / (8u * 48000u);
                const uint32_t superframe_bytes = frame_bytes * 4u;
                const uint32_t expected_config = (0xfeu << 24) | (7u << 20) | (2u << 17) |
                    ((frame_bytes - 1u) << 5) | (2u << 3);
                const uint32_t expected_byte_rate = superframe_bytes * 48000u / 1024u;
                if (config == expected_config && u16(bytes, payload + 12) == superframe_bytes &&
                    u32(bytes, payload + 8) == expected_byte_rate) {
                    supported_profile = true;
                    expected_block_alignment = static_cast<uint16_t>(superframe_bytes);
                    break;
                }
            }
            if (!supported_profile)
                fail("AT9 format profile mismatch (supported stereo bitrates: 72, 96, 120, 144 kbps)");
        } else if (id == "data") {
            if (!fmt) fail("AT9 data chunk appears before fmt chunk");
            if (data || length == 0 || expected_block_alignment == 0 ||
                length % expected_block_alignment != 0)
                fail("AT9 data chunk invalid or not aligned to its selected ATRAC9 profile");
            data = true;
            ++report.at9_data_chunks;
        }

        position += 8 + static_cast<size_t>(length) + (length & 1u);
    }

    if (position != bytes.size() || !fmt || !data)
        fail("AT9 missing fmt/data chunk or has trailing partial chunk");
    report.at9_bytes = bytes.size();
}

} // namespace

bool home_bgm_enabled_from_project(const std::string& project_root) {
    const fs::path root = fs::weakly_canonical(fs::path(project_root));
    if (!fs::is_directory(root)) fail("project root is not a directory");
    const auto fields = parse_theme_xml(read_file(root / "theme.xml"));
    return parse_bool(fields.at("homebgm-enable"));
}

ThemeSemanticReport validate_static_theme_project(const std::string& project_root) {
    ThemeSemanticReport report;
    try {
        const fs::path root = fs::weakly_canonical(project_root);
        if (!fs::is_directory(root)) fail("project root is not a directory");

        const auto fields = parse_theme_xml(read_file(root / "theme.xml"));
        const fs::path texture = root / "texture";
        if (!fs::is_directory(texture)) fail("texture directory missing");

        for (fs::recursive_directory_iterator it(texture), end; it != end; ++it) {
            if (it->is_symlink()) fail("symlink in texture tree");
            if (!it->is_regular_file() || it->path().extension() != ".png") continue;

            const std::string relative = fs::relative(it->path(), root).generic_string();
            const PngInfo info = validate_png(it->path());
            validate_known_theme_image_dimensions(relative, info);
            ++report.png_count;
            report.png_chunks_checked += info.chunks;
            report.png_bytes_checked += fs::file_size(it->path());
        }

        for (const char* name : {"icon0.png", "pic1.png"}) {
            const fs::path path = root / "sce_sys" / name;
            if (!fs::is_regular_file(path)) fail(std::string("missing sce_sys/") + name);
            const PngInfo info = validate_png(path);
            if (std::string(name) == "icon0.png" && (info.width != 512 || info.height != 512))
                fail("sce_sys/icon0.png must be 512x512");
            if (std::string(name) == "pic1.png" && (info.width != 1920 || info.height != 1080))
                fail("sce_sys/pic1.png must be 1920x1080");
            ++report.png_count;
            report.png_chunks_checked += info.chunks;
            report.png_bytes_checked += fs::file_size(path);
        }

        const bool music_enabled = parse_bool(fields.at("homebgm-enable"));
        if (music_enabled) {
            const fs::path at9 = root / "sound" / "bgm_home.at9";
            if (!fs::is_regular_file(at9))
                fail("homebgm-enable is True but sound/bgm_home.at9 is missing");
            validate_at9(at9, report);
        }

        report.valid = true;
    } catch (const std::exception& error) {
        report.error = error.what();
    }
    return report;
}

} // namespace themepkg::semantic
