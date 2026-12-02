#include "pkg_engine_core.h"
#include "pkg_engine_crypto.h"
#include "pfs_external_pipeline.h"
#include "theme_semantic_validator.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <limits>
#include <sstream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <utility>

namespace fs = std::filesystem;

namespace themepkg {
namespace {

constexpr uint32_t kPsfMagic = 0x46535000u; // bytes: 00 50 53 46 (\0PSF)
constexpr uint32_t kPsfVersion = 0x00000101u;
constexpr uint16_t kPsfUtf8 = 0x0204u;
constexpr uint16_t kPsfInt = 0x0404u;
constexpr uint32_t kPubtoolVersion = 0x03380000u;

std::string xml_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '\"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c; break;
        }
    }
    return out;
}

bool valid_title_id(const std::string& id) {
    if (id.size() != 9) return false;
    for (size_t i = 0; i < 4; ++i) {
        const unsigned char c = static_cast<unsigned char>(id[i]);
        if (c < 'A' || c > 'Z') return false;
    }
    for (size_t i = 4; i < 9; ++i) {
        const unsigned char c = static_cast<unsigned char>(id[i]);
        if (c < '0' || c > '9') return false;
    }
    return true;
}

bool valid_content_id(const std::string& id, const std::string& title_id) {
    // XXXXXX-CUSA00000_00-ABCDEFGHIJKLMNOP (36 characters).
    if (id.size() != 36 || id[6] != '-' || id.substr(16, 3) != "_00" || id[19] != '-') return false;
    if (id.substr(7, 9) != title_id || !valid_title_id(title_id)) return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 6 || i == 19 || (i >= 16 && i <= 18)) continue;
        const unsigned char c = static_cast<unsigned char>(id[i]);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    }
    return true;
}

bool valid_metadata_text(const std::string& value, size_t max_bytes) {
    if (value.empty() || value.size() > max_bytes) return false;
    for (unsigned char c : value) {
        if (c == 0 || c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

std::string utc_date() {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char b[16]{};
    std::strftime(b, sizeof(b), "%Y%m%d", &tm);
    return b;
}

void put_u16(std::vector<uint8_t>& out, size_t at, uint16_t value) {
    if (at + 2 > out.size()) throw std::runtime_error("Desbordamiento al escribir campo SFO de 16 bits.");
    out[at] = static_cast<uint8_t>(value & 0xff);
    out[at + 1] = static_cast<uint8_t>((value >> 8) & 0xff);
}

void put_u32(std::vector<uint8_t>& out, size_t at, uint32_t value) {
    if (at + 4 > out.size()) throw std::runtime_error("Desbordamiento al escribir campo SFO de 32 bits.");
    out[at] = static_cast<uint8_t>(value & 0xff);
    out[at + 1] = static_cast<uint8_t>((value >> 8) & 0xff);
    out[at + 2] = static_cast<uint8_t>((value >> 16) & 0xff);
    out[at + 3] = static_cast<uint8_t>((value >> 24) & 0xff);
}

uint16_t get_u16(const std::vector<uint8_t>& in, size_t at) {
    if (at + 2 > in.size()) throw std::runtime_error("PARAM.SFO truncado (campo de 16 bits).");
    return static_cast<uint16_t>(in[at] | (static_cast<uint16_t>(in[at + 1]) << 8));
}

uint32_t get_u32(const std::vector<uint8_t>& in, size_t at) {
    if (at + 4 > in.size()) throw std::runtime_error("PARAM.SFO truncado (campo de 32 bits).");
    return static_cast<uint32_t>(in[at]) |
           (static_cast<uint32_t>(in[at + 1]) << 8) |
           (static_cast<uint32_t>(in[at + 2]) << 16) |
           (static_cast<uint32_t>(in[at + 3]) << 24);
}

struct SfoValue {
    std::string key;
    uint16_t format = 0;
    uint32_t max_length = 0;
    std::vector<uint8_t> data;
};

SfoValue string_value(const std::string& key, const std::string& value, uint32_t max_length) {
    SfoValue result;
    result.key = key;
    result.format = kPsfUtf8;
    result.max_length = max_length;
    result.data.assign(value.begin(), value.end());
    result.data.push_back(0);
    if (result.data.size() > max_length) throw std::runtime_error("El valor UTF-8 excede el máximo de " + key + ".");
    return result;
}

SfoValue int_value(const std::string& key, uint32_t value) {
    SfoValue result;
    result.key = key;
    result.format = kPsfInt;
    result.max_length = 4;
    result.data = {
        static_cast<uint8_t>(value & 0xff),
        static_cast<uint8_t>((value >> 8) & 0xff),
        static_cast<uint8_t>((value >> 16) & 0xff),
        static_cast<uint8_t>((value >> 24) & 0xff)
    };
    return result;
}

std::vector<uint8_t> serialize_sfo(std::vector<SfoValue> values) {
    std::sort(values.begin(), values.end(), [](const SfoValue& a, const SfoValue& b) { return a.key < b.key; });
    if (values.empty() || values.size() > 128) throw std::runtime_error("Cantidad de entradas PARAM.SFO no válida.");

    const uint32_t key_table_offset = 0x14u + static_cast<uint32_t>(values.size()) * 0x10u;
    uint32_t key_table_size = 0;
    for (const auto& value : values) key_table_size += static_cast<uint32_t>(value.key.size() + 1);
    uint32_t data_table_offset = key_table_offset + key_table_size;
    data_table_offset = (data_table_offset + 3u) & ~3u;

    uint32_t data_size = 0;
    for (const auto& value : values) data_size += std::max<uint32_t>(value.max_length, 1u);
    std::vector<uint8_t> out(static_cast<size_t>(data_table_offset) + data_size, 0);

    put_u32(out, 0x00, kPsfMagic);
    put_u32(out, 0x04, kPsfVersion);
    put_u32(out, 0x08, key_table_offset);
    put_u32(out, 0x0c, data_table_offset);
    put_u32(out, 0x10, static_cast<uint32_t>(values.size()));

    uint32_t key_offset = 0;
    uint32_t data_offset = 0;
    for (size_t i = 0; i < values.size(); ++i) {
        const SfoValue& value = values[i];
        const size_t entry = 0x14u + i * 0x10u;
        put_u16(out, entry, static_cast<uint16_t>(key_offset));
        put_u16(out, entry + 2, value.format);
        put_u32(out, entry + 4, static_cast<uint32_t>(value.data.size()));
        put_u32(out, entry + 8, value.max_length);
        put_u32(out, entry + 12, data_offset);

        const size_t key_at = static_cast<size_t>(key_table_offset) + key_offset;
        std::copy(value.key.begin(), value.key.end(), out.begin() + static_cast<std::ptrdiff_t>(key_at));
        out[key_at + value.key.size()] = 0;

        const size_t data_at = static_cast<size_t>(data_table_offset) + data_offset;
        std::copy(value.data.begin(), value.data.end(), out.begin() + static_cast<std::ptrdiff_t>(data_at));
        key_offset += static_cast<uint32_t>(value.key.size() + 1);
        data_offset += std::max<uint32_t>(value.max_length, 1u);
    }
    return out;
}

struct ParsedSfo {
    std::map<std::string, std::string> strings;
    std::map<std::string, uint32_t> integers;
};

ParsedSfo read_sfo(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("No se pudo abrir sce_sys/param.sfo.");
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 0x14) throw std::runtime_error("PARAM.SFO demasiado pequeño.");
    if (get_u32(bytes, 0) != kPsfMagic || get_u32(bytes, 4) != kPsfVersion)
        throw std::runtime_error("La cabecera PARAM.SFO no es PSF 1.1.");

    const uint32_t key_offset = get_u32(bytes, 8);
    const uint32_t data_offset = get_u32(bytes, 12);
    const uint32_t count = get_u32(bytes, 16);
    if (count == 0 || count > 128 || 0x14ull + static_cast<uint64_t>(count) * 0x10ull > bytes.size() ||
        key_offset < 0x14u + count * 0x10u || key_offset > data_offset || data_offset > bytes.size())
        throw std::runtime_error("Offsets/cantidad de entradas PARAM.SFO no válidos.");

    ParsedSfo parsed;
    for (uint32_t i = 0; i < count; ++i) {
        const size_t entry = 0x14u + static_cast<size_t>(i) * 0x10u;
        const uint16_t key_rel = get_u16(bytes, entry);
        const uint16_t fmt = get_u16(bytes, entry + 2);
        const uint32_t length = get_u32(bytes, entry + 4);
        const uint32_t max_length = get_u32(bytes, entry + 8);
        const uint32_t value_rel = get_u32(bytes, entry + 12);
        if (static_cast<uint64_t>(key_offset) + key_rel >= data_offset)
            throw std::runtime_error("Clave PARAM.SFO fuera de la tabla.");
        const size_t key_at = static_cast<size_t>(key_offset) + key_rel;
        size_t key_end = key_at;
        while (key_end < data_offset && bytes[key_end] != 0) ++key_end;
        if (key_end == data_offset) throw std::runtime_error("Clave PARAM.SFO sin terminador.");
        const std::string key(bytes.begin() + static_cast<std::ptrdiff_t>(key_at),
                              bytes.begin() + static_cast<std::ptrdiff_t>(key_end));
        if (length > max_length || static_cast<uint64_t>(data_offset) + value_rel + max_length > bytes.size())
            throw std::runtime_error("Valor PARAM.SFO fuera de la tabla de datos.");
        const size_t value_at = static_cast<size_t>(data_offset) + value_rel;

        if (fmt == kPsfUtf8) {
            if (length == 0 || bytes[value_at + length - 1] != 0)
                throw std::runtime_error("Cadena PARAM.SFO sin terminador nulo: " + key);
            parsed.strings[key] = std::string(bytes.begin() + static_cast<std::ptrdiff_t>(value_at),
                                              bytes.begin() + static_cast<std::ptrdiff_t>(value_at + length - 1));
        } else if (fmt == kPsfInt) {
            if (length != 4 || max_length != 4) throw std::runtime_error("Entero PARAM.SFO no válido: " + key);
            parsed.integers[key] = get_u32(bytes, value_at);
        } else {
            throw std::runtime_error("Formato PARAM.SFO no compatible en clave " + key + ".");
        }
    }
    return parsed;
}

void validate_theme_sfo(const fs::path& root, const std::string& expected_content_id) {
    const ParsedSfo sfo = read_sfo(root / "sce_sys" / "param.sfo");
    const auto string_field = [&](const std::string& key) -> const std::string& {
        const auto it = sfo.strings.find(key);
        if (it == sfo.strings.end()) throw std::runtime_error("PARAM.SFO no contiene la cadena requerida " + key + ".");
        return it->second;
    };
    const auto int_field = [&](const std::string& key) -> uint32_t {
        const auto it = sfo.integers.find(key);
        if (it == sfo.integers.end()) throw std::runtime_error("PARAM.SFO no contiene el entero requerido " + key + ".");
        return it->second;
    };

    const std::string& title_id = string_field("TITLE_ID");
    const std::string& content_id = string_field("CONTENT_ID");
    if (!valid_content_id(content_id, title_id)) throw std::runtime_error("TITLE_ID y CONTENT_ID de PARAM.SFO no coinciden o no tienen formato válido.");
    if (!expected_content_id.empty() && content_id != expected_content_id)
        throw std::runtime_error("El Content ID del GP4 no coincide con CONTENT_ID en PARAM.SFO.");
    if (string_field("CATEGORY") != "ac") throw std::runtime_error("El tema requiere CATEGORY=ac en PARAM.SFO.");
    if (string_field("FORMAT") != "obs") throw std::runtime_error("El tema requiere FORMAT=obs en PARAM.SFO.");
    if (string_field("TITLE").empty()) throw std::runtime_error("TITLE en PARAM.SFO no puede estar vacío.");
    if (string_field("PROVIDER").empty()) throw std::runtime_error("PROVIDER en PARAM.SFO no puede estar vacío.");
    if (string_field("CONTENT_VER") != "01.00") throw std::runtime_error("CONTENT_VER debe ser 01.00.");
    if (string_field("VERSION") != "01.00") throw std::runtime_error("VERSION debe ser 01.00.");
    if (int_field("ATTRIBUTE") != 0) throw std::runtime_error("ATTRIBUTE del tema debe ser 0.");
    if (int_field("IRO_TAG") != 2) throw std::runtime_error("El tema de sistema requiere IRO_TAG=2.");
    if (int_field("PUBTOOLVER") != kPubtoolVersion) throw std::runtime_error("PUBTOOLVER debe ser 0x03380000.");
    if (string_field("PUBTOOLINFO").rfind("c_date=", 0) != 0)
        throw std::runtime_error("PUBTOOLINFO no contiene c_date.");
}

bool excluded_path(const fs::path& relative) {
    if (relative.empty()) return true;
    auto it = relative.begin();
    if (it == relative.end()) return true;
    const std::string first = it->string();
    if (first == "GP4" || first == "imports" || first == ".app-settings" || first == ".git") return true;
    const std::string path = relative.generic_string();
    if (path == "project.json" || path.rfind("project.json.", 0) == 0) return true;
    if (relative.extension() == ".partial" || relative.extension() == ".tmp") return true;
    return false;
}

struct DirNode { std::map<std::string, DirNode> children; };

void add_directory_path(DirNode& tree, const fs::path& relative) {
    DirNode* node = &tree;
    for (const auto& part : relative) {
        const std::string name = part.string();
        if (!name.empty() && name != ".") node = &(node->children[name]);
    }
}

void render_dirs(std::ostringstream& out, const DirNode& tree, int depth) {
    const std::string pad(static_cast<size_t>(depth), ' ');
    for (const auto& item : tree.children) {
        if (item.second.children.empty()) {
            out << pad << "<dir targ_name=\"" << xml_escape(item.first) << "\"/>\n";
        } else {
            out << pad << "<dir targ_name=\"" << xml_escape(item.first) << "\">\n";
            render_dirs(out, item.second, depth + 2);
            out << pad << "</dir>\n";
        }
    }
}

std::string gp4_path(const fs::path& p) {
    std::string s = p.generic_string();
    std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}

// PS4 system themes require these exact target filenames for system backgrounds.
fs::path gp4_target_path(const fs::path& relative) {
    const std::string path = relative.generic_string();
    if (path == "texture/background/background_home.png")
        return fs::path("texture/background/homescreen.png");
    if (path == "texture/background/background_functions.png")
        return fs::path("texture/background/functionscreen.png");
    return relative;
}

void write_atomic(const fs::path& output, const std::vector<uint8_t>& bytes, const std::string& label) {
    fs::create_directories(output.parent_path());
    const fs::path temp = output.string() + ".partial";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("No se pudo crear el archivo temporal de " + label + ".");
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            fs::remove(temp);
            throw std::runtime_error("Error al escribir " + label + ".");
        }
    }
    std::error_code ec;
    fs::rename(temp, output, ec);
    if (ec) {
        fs::remove(output, ec);
        ec.clear();
        fs::rename(temp, output, ec);
    }
    if (ec) {
        fs::remove(temp);
        throw std::runtime_error("No se pudo finalizar " + label + ": " + ec.message());
    }
}


// -----------------------------------------------------------------------------
// Native PS4 inner-PFS builder (unsigned, unencrypted system-theme payload).
// Layout follows the documented LibOrbisPkg PFS builder model: 64 KiB blocks,
// 32-bit dinodes, superroot, flat_path_table, optional collision resolver, uroot.
// -----------------------------------------------------------------------------
constexpr uint32_t kPfsBlockSize = 0x10000u;
constexpr uint32_t kPfsDirentMaxSize = 280u;
constexpr uint32_t kPfsModeUnknownFlag = 0x0008u;
constexpr uint32_t kPfsInodeReadOnly = 0x00000010u;
constexpr uint32_t kPfsInodeInternal = 0x00020000u;
constexpr uint16_t kPfsRxOnly = 0x016du;
constexpr uint16_t kPfsModeDirectory = 0x4000u;
constexpr uint16_t kPfsModeFile = 0x8000u;

enum class PfsDirentKind : uint32_t { File = 2, Directory = 3, Dot = 4, DotDot = 5 };

void pfs_put_u16(std::vector<uint8_t>& out, size_t off, uint16_t v) {
    if (off + 2 > out.size()) throw std::runtime_error("PFS: escritura fuera de rango (u16).");
    out[off] = static_cast<uint8_t>(v);
    out[off + 1] = static_cast<uint8_t>(v >> 8);
}
void pfs_put_u32(std::vector<uint8_t>& out, size_t off, uint32_t v) {
    if (off + 4 > out.size()) throw std::runtime_error("PFS: escritura fuera de rango (u32).");
    for (unsigned i = 0; i < 4; ++i) out[off + i] = static_cast<uint8_t>(v >> (8 * i));
}
void pfs_put_i32(std::vector<uint8_t>& out, size_t off, int32_t v) {
    pfs_put_u32(out, off, static_cast<uint32_t>(v));
}
void pfs_put_u64(std::vector<uint8_t>& out, size_t off, uint64_t v) {
    if (off + 8 > out.size()) throw std::runtime_error("PFS: escritura fuera de rango (u64).");
    for (unsigned i = 0; i < 8; ++i) out[off + i] = static_cast<uint8_t>(v >> (8 * i));
}
uint64_t pfs_align(uint64_t value, uint64_t alignment) {
    if (!alignment) return value;
    const uint64_t rem = value % alignment;
    return rem ? value + alignment - rem : value;
}
uint64_t pfs_ceil_div(uint64_t value, uint64_t divisor) {
    if (!divisor) throw std::runtime_error("PFS: divisor de bloques igual a cero.");
    return value / divisor + (value % divisor ? 1u : 0u);
}

struct PfsDirentNative {
    uint32_t inode = 0;
    PfsDirentKind kind = PfsDirentKind::File;
    std::string name;
    uint32_t encoded_size() const {
        if (name.empty() || name.size() > 255) throw std::runtime_error("PFS: nombre de entrada vacío o demasiado largo.");
        return static_cast<uint32_t>(pfs_align(name.size() + 17u, 8u));
    }
};

void pfs_write_dirent(std::vector<uint8_t>& image, uint64_t& pos, const PfsDirentNative& d) {
    const uint32_t ent_size = d.encoded_size();
    if (pos + ent_size > image.size()) throw std::runtime_error("PFS: dirent fuera del tamaño de imagen.");
    pfs_put_u32(image, static_cast<size_t>(pos), d.inode);
    pfs_put_u32(image, static_cast<size_t>(pos + 4), static_cast<uint32_t>(d.kind));
    pfs_put_u32(image, static_cast<size_t>(pos + 8), static_cast<uint32_t>(d.name.size()));
    pfs_put_u32(image, static_cast<size_t>(pos + 12), ent_size);
    std::copy(d.name.begin(), d.name.end(), image.begin() + static_cast<std::ptrdiff_t>(pos + 16));
    pos += ent_size;
}

bool pfs_is_special_pkg_entry(const fs::path& rel) {
    if (rel.parent_path().generic_string() != "sce_sys") return false;
    const std::string name = rel.filename().string();
    static const std::set<std::string> names = {
        ".digests", ".entry_keys", ".image_key", ".general_digests", ".metas", ".entry_names",
        "license.dat", "license.info", "nptitle.dat", "npbind.dat", "selfinfo.dat", "imageinfo.dat",
        "target-deltainfo.dat", "origin-deltainfo.dat", "psreserved.dat", "param.sfo",
        "playgo-chunk.dat", "playgo-chunk.sha", "playgo-manifest.xml", "pronunciation.sig",
        "pronunciation.xml", "pic1.png", "pubtoolinfo.dat", "shareparam.json", "shareoverlayimage.png",
        "save_data.png", "shareprivacyguardimage.png", "icon0.png", "pic0.png", "snd0.at9",
        "icon0.dds", "pic0.dds", "pic1.dds"
    };
    if (names.find(name) != names.end()) return true;
    const auto numbered = [&](const std::string& prefix, const std::string& extension) {
        if (name.size() != prefix.size() + 2 + extension.size() || name.compare(0, prefix.size(), prefix) != 0 ||
            name.compare(name.size() - extension.size(), extension.size(), extension) != 0) return false;
        return name[prefix.size()] >= '0' && name[prefix.size()] <= '9' &&
               name[prefix.size() + 1] >= '0' && name[prefix.size() + 1] <= '9';
    };
    return numbered("icon0_", ".png") || numbered("icon0_", ".dds") ||
           numbered("pic1_", ".png") || numbered("pic1_", ".dds");
}

// A static PS4 theme also needs texture/preview.png inside the inner PFS.
// If the editor has not supplied a dedicated preview, reuse the home background
// as a deterministic fallback. Existing previews are preserved unchanged.
void ensure_theme_preview(const fs::path& root) {
    const fs::path preview = root / "texture" / "preview.png";
    if (fs::is_regular_file(preview)) {
        std::ifstream in(preview, std::ios::binary);
        std::array<uint8_t, 8> sig{};
        in.read(reinterpret_cast<char*>(sig.data()), static_cast<std::streamsize>(sig.size()));
        static constexpr std::array<uint8_t, 8> png_sig = {137, 80, 78, 71, 13, 10, 26, 10};
        if (in.gcount() != static_cast<std::streamsize>(sig.size()) || sig != png_sig)
            throw std::runtime_error("texture/preview.png existe, pero no es un PNG válido.");
        return;
    }

    fs::path source = root / "texture" / "background" / "background_home.png";
    if (!fs::is_regular_file(source))
        source = root / "texture" / "background" / "homescreen.png";
    if (!fs::is_regular_file(source))
        throw std::runtime_error("No se puede crear texture/preview.png: falta el fondo de inicio.");

    std::ifstream in(source, std::ios::binary);
    std::array<uint8_t, 8> sig{};
    in.read(reinterpret_cast<char*>(sig.data()), static_cast<std::streamsize>(sig.size()));
    static constexpr std::array<uint8_t, 8> png_sig = {137, 80, 78, 71, 13, 10, 26, 10};
    if (in.gcount() != static_cast<std::streamsize>(sig.size()) || sig != png_sig)
        throw std::runtime_error("El fondo de inicio no es un PNG válido; no se puede usar como preview.");

    std::error_code ec;
    fs::copy_file(source, preview, fs::copy_options::none, ec);
    if (ec) throw std::runtime_error("No se pudo crear texture/preview.png: " + ec.message());
}

bool pfs_excluded_path(const fs::path& rel) {
    if (rel.empty()) return true;
    auto it = rel.begin();
    if (it == rel.end()) return true;
    const std::string first = it->string();
    if (first == "GP4" || first == "imports" || first == ".app-settings" || first == ".git") return true;
    const std::string path = rel.generic_string();
    if (path == "project.json" || path.rfind("project.json.", 0) == 0) return true;
    if (rel.extension() == ".partial" || rel.extension() == ".tmp") return true;
    if (first == "__MACOSX" || first == ".DS_Store") return true;
    return false;
}

void pfs_validate_component(const std::string& name) {
    if (name.empty() || name == "." || name == ".." || name.size() > 255)
        throw std::runtime_error("PFS: nombre de archivo o carpeta no válido: " + name);
    for (unsigned char c : name) {
        if (c < 0x20 || c > 0x7e || c == '/' || c == '\\')
            throw std::runtime_error("PFS: por compatibilidad, los nombres deben usar ASCII imprimible: " + name);
    }
}

struct PfsNativeInode {
    uint16_t mode = 0;
    uint16_t nlink = 1;
    uint32_t flags = 0;
    uint64_t size = 0;
    uint64_t size_compressed = 0;
    int64_t timestamp = 0;
    uint32_t blocks = 0;
    std::array<int32_t, 12> db{};
    std::array<int32_t, 5> ib{};
};

struct PfsNativeFile {
    fs::path source;
    fs::path target_rel;
    std::string name;
    std::string full_path;
    struct PfsNativeDir* parent = nullptr;
    uint64_t size = 0;
    uint32_t inode = 0;
    uint32_t start_block = 0;
};

struct PfsNativeDir {
    std::string name;
    std::string full_path;
    PfsNativeDir* parent = nullptr;
    std::map<std::string, std::unique_ptr<PfsNativeDir>> dirs;
    std::vector<PfsNativeFile*> files;
    std::vector<PfsDirentNative> dirents;
    uint64_t raw_dirent_size = 0;
    uint64_t disk_size = 0;
    uint32_t inode = 0;
    uint32_t start_block = 0;
};

struct PfsNativeNodeRef {
    std::string path;
    uint32_t inode = 0;
    bool is_dir = false;
};

PfsNativeDir* pfs_ensure_dir(PfsNativeDir& root, const fs::path& rel) {
    PfsNativeDir* cur = &root;
    fs::path accumulated;
    for (const auto& part_path : rel) {
        const std::string part = part_path.string();
        if (part.empty() || part == ".") continue;
        pfs_validate_component(part);
        accumulated /= part_path;
        auto it = cur->dirs.find(part);
        if (it == cur->dirs.end()) {
            auto child = std::make_unique<PfsNativeDir>();
            child->name = part;
            child->parent = cur;
            child->full_path = "/" + accumulated.generic_string();
            it = cur->dirs.emplace(part, std::move(child)).first;
        }
        cur = it->second.get();
    }
    return cur;
}

void pfs_collect_dirs(PfsNativeDir& root, std::vector<PfsNativeDir*>& dirs) {
    for (auto& kv : root.dirs) {
        dirs.push_back(kv.second.get());
        pfs_collect_dirs(*kv.second, dirs);
    }
}

uint32_t pfs_path_hash(const std::string& path) {
    uint32_t hash = 0;
    for (unsigned char c : path) {
        const uint32_t upper = (c >= 'a' && c <= 'z') ? static_cast<uint32_t>(c - 'a' + 'A') : c;
        hash = upper + 31u * hash;
    }
    return hash;
}


void pfs_write_dinode32(std::vector<uint8_t>& image, uint64_t offset, const PfsNativeInode& ino) {
    if (offset + 0xA8u > image.size()) throw std::runtime_error("PFS: inode fuera de rango.");
    pfs_put_u16(image, static_cast<size_t>(offset), ino.mode);
    pfs_put_u16(image, static_cast<size_t>(offset + 2), ino.nlink);
    pfs_put_u32(image, static_cast<size_t>(offset + 4), ino.flags);
    pfs_put_u64(image, static_cast<size_t>(offset + 8), ino.size);
    pfs_put_u64(image, static_cast<size_t>(offset + 16), ino.size_compressed);
    for (unsigned i = 0; i < 4; ++i)
        pfs_put_u64(image, static_cast<size_t>(offset + 24 + i * 8), static_cast<uint64_t>(ino.timestamp));
    // Nanosecond timestamps, uid/gid, and unknown fields remain zero.
    pfs_put_u32(image, static_cast<size_t>(offset + 0x60), ino.blocks);
    for (unsigned i = 0; i < ino.db.size(); ++i)
        pfs_put_i32(image, static_cast<size_t>(offset + 0x64 + i * 4), ino.db[i]);
    for (unsigned i = 0; i < ino.ib.size(); ++i)
        pfs_put_i32(image, static_cast<size_t>(offset + 0x94 + i * 4), ino.ib[i]);
}

void pfs_write_header(std::vector<uint8_t>& image, uint64_t inode_count,
                      uint64_t data_blocks, uint64_t inode_blocks, int64_t timestamp) {
    if (image.size() < kPfsBlockSize) throw std::runtime_error("PFS: imagen menor que un bloque.");
    pfs_put_u64(image, 0x00, 1);                 // version
    pfs_put_u64(image, 0x08, 20130315);          // magic/date
    pfs_put_u64(image, 0x10, 0);                // id
    image[0x18] = 0;                            // fmode
    image[0x19] = 0;                            // clean
    image[0x1a] = 1;                            // read-only
    image[0x1b] = 0;
    pfs_put_u16(image, 0x1c, kPfsModeUnknownFlag);
    pfs_put_u16(image, 0x1e, 0);
    pfs_put_u32(image, 0x20, kPfsBlockSize);
    pfs_put_u32(image, 0x24, 0);
    pfs_put_u64(image, 0x28, 1);                // nblock
    pfs_put_u64(image, 0x30, inode_count);
    pfs_put_u64(image, 0x38, data_blocks);
    pfs_put_u64(image, 0x40, inode_blocks);
    pfs_put_u64(image, 0x48, 0);

    // PfsHeader embeds a 64-bit inode describing the inode blocks.
    PfsNativeInode inode_block;
    inode_block.mode = 0;
    inode_block.nlink = 1;
    inode_block.flags = kPfsInodeReadOnly;
    inode_block.size = inode_blocks * kPfsBlockSize;
    inode_block.size_compressed = inode_block.size;
    inode_block.timestamp = timestamp;
    inode_block.blocks = static_cast<uint32_t>(inode_blocks);
    inode_block.db[0] = 1;
    for (uint64_t i = 1; i < inode_blocks && i < inode_block.db.size(); ++i)
        inode_block.db[static_cast<size_t>(i)] = -1;

    const uint64_t off = 0x50;
    // DinodeS64: fixed 0x310 bytes, including 32-byte signatures + 64-bit block indexes.
    pfs_put_u16(image, off, inode_block.mode);
    pfs_put_u16(image, off + 2, inode_block.nlink);
    pfs_put_u32(image, off + 4, inode_block.flags);
    pfs_put_u64(image, off + 8, inode_block.size);
    pfs_put_u64(image, off + 16, inode_block.size_compressed);
    for (unsigned i = 0; i < 4; ++i)
        pfs_put_u64(image, off + 24 + i * 8, static_cast<uint64_t>(timestamp));
    pfs_put_u32(image, off + 0x60, inode_block.blocks);
    // 4-byte pad at 0x64.
    uint64_t ptr = off + 0x68;
    for (int32_t b : inode_block.db) {
        ptr += 32; // all-zero signature
        pfs_put_u64(image, static_cast<size_t>(ptr), static_cast<uint64_t>(static_cast<int64_t>(b)));
        ptr += 8;
    }
    for (int32_t b : inode_block.ib) {
        ptr += 32;
        pfs_put_u64(image, static_cast<size_t>(ptr), static_cast<uint64_t>(static_cast<int64_t>(b)));
        ptr += 8;
    }
    pfs_put_u32(image, 0x368, 1); // unknown index used by unsigned PFS images
}


std::vector<uint8_t> build_theme_inner_pfs_image(const fs::path& root) {
    if (!fs::is_regular_file(root / "theme.xml"))
        throw std::runtime_error("Falta theme.xml en la raíz del tema.");
    if (!fs::is_regular_file(root / "sce_sys" / "param.sfo"))
        throw std::runtime_error("Falta sce_sys/param.sfo.");
    if (!fs::is_directory(root / "texture"))
        throw std::runtime_error("El tema requiere la carpeta texture/.");
    const bool home_music_enabled =
        themepkg::semantic::home_bgm_enabled_from_project(root.string());
    if (home_music_enabled && !fs::is_directory(root / "sound"))
        throw std::runtime_error("homebgm-enable está activado, pero falta la carpeta sound/.");
    validate_theme_sfo(root, "");

    const fs::path home_a = root / "texture/background/background_home.png";
    const fs::path home_b = root / "texture/background/homescreen.png";
    const fs::path function_a = root / "texture/background/background_functions.png";
    const fs::path function_b = root / "texture/background/functionscreen.png";
    if (!fs::is_regular_file(home_a) && !fs::is_regular_file(home_b))
        throw std::runtime_error("Falta el fondo de inicio (background_home.png o homescreen.png).");
    if (!fs::is_regular_file(function_a) && !fs::is_regular_file(function_b))
        throw std::runtime_error("Falta el fondo de funciones (background_functions.png o functionscreen.png).");

    PfsNativeDir root_dir;
    std::vector<PfsNativeFile> files;
    std::set<std::string> seen_targets;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::none, ec), end;
         it != end; it.increment(ec)) {
        if (ec) throw std::runtime_error("No se pudo recorrer el proyecto del tema: " + ec.message());
        const fs::path rel = fs::relative(it->path(), root, ec);
        if (ec) throw std::runtime_error("No se pudo calcular una ruta relativa del tema: " + ec.message());
        if (pfs_excluded_path(rel) || pfs_is_special_pkg_entry(rel)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_symlink(ec)) {
            throw std::runtime_error("PFS: no se permiten enlaces simbólicos en el proyecto; recurso omitido: " + rel.generic_string());
        }
        if (it->is_directory(ec)) {
            // GP4 rootdir may intentionally contain empty folders such as sce_sys
            // after its PARAM.SFO has been moved to the PKG's dedicated entry.
            pfs_ensure_dir(root_dir, rel);
            continue;
        }
        if (!it->is_regular_file(ec)) continue;

        fs::path target = gp4_target_path(rel);
        const std::string target_key = target.generic_string();
        if (!seen_targets.insert(target_key).second)
            throw std::runtime_error("Dos archivos ocuparían la misma ruta PFS: " + target_key);
        for (const auto& part : target) pfs_validate_component(part.string());
        const uint64_t file_size = fs::file_size(it->path(), ec);
        if (ec) throw std::runtime_error("No se pudo consultar el tamaño de " + rel.generic_string());
        PfsNativeFile f;
        f.source = it->path();
        f.target_rel = target;
        f.name = target.filename().string();
        f.size = file_size;
        files.push_back(std::move(f));
    }
    std::sort(files.begin(), files.end(), [](const PfsNativeFile& a, const PfsNativeFile& b) {
        return a.target_rel.generic_string() < b.target_rel.generic_string();
    });
    if (files.empty()) throw std::runtime_error("No hay archivos de tema para incluir en el PFS.");

    for (auto& file : files) {
        file.parent = pfs_ensure_dir(root_dir, file.target_rel.parent_path());
        file.full_path = file.target_rel.generic_string().empty() ? "" : "/" + file.target_rel.generic_string();
        file.parent->files.push_back(&file);
    }

    std::vector<PfsNativeDir*> dirs;
    pfs_collect_dirs(root_dir, dirs); // map traversal gives stable lexical order
    std::sort(dirs.begin(), dirs.end(), [](const PfsNativeDir* a, const PfsNativeDir* b) {
        return a->full_path < b->full_path;
    });

    const int64_t timestamp = static_cast<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());

    // Set up the standard PFS superroot/flat-path-table/uroot inode numbering.
    const uint32_t super_inode_no = 0;
    const uint32_t fpt_inode_no = 1;
    const uint32_t root_inode_no = 2;

    root_dir.name = "uroot";
    root_dir.full_path.clear();
    root_dir.inode = root_inode_no;

    std::vector<PfsNativeNodeRef> nodes;
    nodes.push_back({"", root_inode_no, true});
    for (PfsNativeDir* dir : dirs) {
        dir->inode = root_inode_no + 1u + static_cast<uint32_t>(
            std::distance(dirs.begin(), std::find(dirs.begin(), dirs.end(), dir)));
        nodes.push_back({dir->full_path, dir->inode, true});
    }
    const uint32_t first_file_inode = root_inode_no + 1u + static_cast<uint32_t>(dirs.size());
    for (size_t i = 0; i < files.size(); ++i) {
        files[i].inode = first_file_inode + static_cast<uint32_t>(i);
        nodes.push_back({files[i].full_path, files[i].inode, false});
    }

    // Each directory has . and .. first. Directories are then linked before files,
    // matching the GP4/PFS builder's directory-first inode construction.
    root_dir.dirents.push_back({root_inode_no, PfsDirentKind::Dot, "."});
    root_dir.dirents.push_back({root_inode_no, PfsDirentKind::DotDot, ".."});
    for (PfsNativeDir* dir : dirs) {
        dir->dirents.push_back({dir->inode, PfsDirentKind::Dot, "."});
        dir->dirents.push_back({dir->parent ? dir->parent->inode : root_inode_no, PfsDirentKind::DotDot, ".."});
        if (dir->parent) {
            dir->parent->dirents.push_back({dir->inode, PfsDirentKind::Directory, dir->name});
        }
    }
    for (auto& file : files)
        file.parent->dirents.push_back({file.inode, PfsDirentKind::File, file.name});

    // Calculate directory byte sizes and flat-path table, including hash collisions.
    auto calc_dir_size = [](PfsNativeDir& dir) {
        dir.raw_dirent_size = 0;
        for (const auto& d : dir.dirents) dir.raw_dirent_size += d.encoded_size();
        dir.disk_size = pfs_align(dir.raw_dirent_size, kPfsBlockSize);
        if (dir.disk_size == 0) dir.disk_size = kPfsBlockSize;
    };
    calc_dir_size(root_dir);
    for (PfsNativeDir* dir : dirs) calc_dir_size(*dir);

    std::map<uint32_t, std::vector<PfsNativeNodeRef>> hashed;
    for (const auto& n : nodes) hashed[pfs_path_hash(n.path)].push_back(n);
    const bool has_collision = std::any_of(hashed.begin(), hashed.end(), [](const auto& kv) { return kv.second.size() > 1; });
    std::vector<uint8_t> fpt_bytes;
    std::vector<uint8_t> collision_bytes;
    uint32_t collision_inode_no = 0;
    if (has_collision) {
        collision_inode_no = 2;
    }
    const uint32_t actual_root_inode = has_collision ? 3u : 2u;
    if (has_collision) {
        // A collision is extraordinarily unlikely for ordinary theme assets; it
        // is still represented correctly rather than silently corrupting lookup.
        root_dir.inode += 1;
        for (PfsNativeDir* dir : dirs) dir->inode += 1;
        for (auto& file : files) file.inode += 1;
        for (auto& n : nodes) n.inode += 1;
        // Update inode numbers already copied into directory entries.
        for (auto& d : root_dir.dirents) {
            if (d.name == "." || d.name == "..") d.inode = actual_root_inode;
            else {
                auto found = root_dir.dirs.find(d.name);
                if (found != root_dir.dirs.end()) d.inode = found->second->inode;
            }
        }
        for (PfsNativeDir* dir : dirs) {
            for (auto& d : dir->dirents) {
                if (d.name == ".") d.inode = dir->inode;
                else if (d.name == "..") d.inode = dir->parent ? dir->parent->inode : actual_root_inode;
                else {
                    auto found = dir->dirs.find(d.name);
                    if (found != dir->dirs.end()) d.inode = found->second->inode;
                }
            }
        }
        for (auto& file : files) {
            for (auto& d : file.parent->dirents) if (d.name == file.name && d.kind == PfsDirentKind::File) d.inode = file.inode;
        }
        for (auto& n : nodes) if (n.path.empty()) n.inode = actual_root_inode;
    }

    // Build PFS inode records in the precise order: superroot, FPT, optional CR,
    // uroot, nested directories, files.
    const uint32_t inode_count = static_cast<uint32_t>(3u + (has_collision ? 1u : 0u) + dirs.size() + files.size());
    std::vector<PfsNativeInode> inodes(inode_count);
    auto init_inode = [&](uint32_t no, uint16_t mode, uint32_t flags, uint64_t size,
                          uint64_t size_comp, uint16_t nlink, uint64_t blocks) {
        if (no >= inodes.size()) throw std::runtime_error("PFS: número de inode fuera de rango.");
        PfsNativeInode& ino = inodes[no];
        ino.mode = mode;
        ino.nlink = nlink;
        ino.flags = flags;
        ino.size = size;
        ino.size_compressed = size_comp;
        ino.timestamp = timestamp;
        ino.blocks = static_cast<uint32_t>(blocks);
    };
    init_inode(super_inode_no, static_cast<uint16_t>(kPfsModeDirectory | kPfsRxOnly),
               kPfsInodeInternal | kPfsInodeReadOnly, kPfsBlockSize, kPfsBlockSize, 1, 1);
    init_inode(fpt_inode_no, static_cast<uint16_t>(kPfsModeFile | kPfsRxOnly),
               kPfsInodeInternal | kPfsInodeReadOnly, 0, 0, 1, 1);
    if (has_collision)
        init_inode(collision_inode_no, static_cast<uint16_t>(kPfsModeFile | kPfsRxOnly),
                   kPfsInodeInternal | kPfsInodeReadOnly, 0, 0, 1, 1);

    const uint16_t root_links = static_cast<uint16_t>(3u + root_dir.dirs.size());
    init_inode(actual_root_inode, static_cast<uint16_t>(kPfsModeDirectory | kPfsRxOnly),
               kPfsInodeReadOnly, kPfsBlockSize, kPfsBlockSize, root_links, 1);
    for (PfsNativeDir* dir : dirs) {
        const uint16_t links = static_cast<uint16_t>(2u + dir->dirs.size());
        init_inode(dir->inode, static_cast<uint16_t>(kPfsModeDirectory | kPfsRxOnly),
                   kPfsInodeReadOnly, kPfsBlockSize, kPfsBlockSize, links, 1);
    }
    for (auto& file : files) {
        const uint64_t blocks = pfs_ceil_div(file.size, kPfsBlockSize);
        init_inode(file.inode, static_cast<uint16_t>(kPfsModeFile | kPfsRxOnly),
                   kPfsInodeReadOnly, file.size, file.size, 1, blocks);
    }

    // Rebuild hash references after optional collision inode numbering shift.
    nodes.clear();
    nodes.push_back({"", actual_root_inode, true});
    for (PfsNativeDir* dir : dirs) nodes.push_back({dir->full_path, dir->inode, true});
    for (const auto& file : files) nodes.push_back({file.full_path, file.inode, false});
    hashed.clear();
    for (const auto& n : nodes) hashed[pfs_path_hash(n.path)].push_back(n);

    std::map<uint32_t, uint32_t> fpt_map;
    uint32_t collision_offset = 0;
    std::vector<std::vector<PfsDirentNative>> collision_groups;
    for (const auto& kv : hashed) {
        if (kv.second.size() == 1) {
            const auto& node = kv.second.front();
            fpt_map[kv.first] = node.inode | (node.is_dir ? 0x20000000u : 0u);
        } else {
            std::vector<PfsDirentNative> group;
            fpt_map[kv.first] = 0x80000000u | collision_offset;
            for (const auto& node : kv.second) {
                PfsDirentNative d;
                d.inode = node.inode;
                d.kind = node.is_dir ? PfsDirentKind::Directory : PfsDirentKind::File;
                d.name = node.path;
                group.push_back(d);
                collision_offset += d.encoded_size();
            }
            collision_offset += 0x18u;
            collision_groups.push_back(std::move(group));
        }
    }
    fpt_bytes.resize(fpt_map.size() * 8u, 0);
    size_t fpt_pos = 0;
    for (const auto& kv : fpt_map) {
        pfs_put_u32(fpt_bytes, fpt_pos, kv.first);
        pfs_put_u32(fpt_bytes, fpt_pos + 4, kv.second);
        fpt_pos += 8;
    }
    if (has_collision) {
        collision_bytes.assign(collision_offset, 0);
        uint64_t pos = 0;
        for (const auto& group : collision_groups) {
            for (const auto& d : group) pfs_write_dirent(collision_bytes, pos, d);
            pos += 0x18u;
        }
    }

    // Link the special entries beneath the superroot.
    std::vector<PfsDirentNative> super_dirents;
    super_dirents.push_back({fpt_inode_no, PfsDirentKind::File, "flat_path_table"});
    if (has_collision) super_dirents.push_back({collision_inode_no, PfsDirentKind::File, "collision_resolver"});
    super_dirents.push_back({actual_root_inode, PfsDirentKind::Directory, "uroot"});

    const uint64_t inode_block_count = pfs_ceil_div(inode_count, kPfsBlockSize / 0xA8u);
    uint64_t next_block = 1 + inode_block_count;
    const uint64_t super_root_block = next_block++;
    const uint64_t fpt_block = next_block;
    const uint64_t fpt_block_count = std::max<uint64_t>(1, pfs_ceil_div(fpt_bytes.size(), kPfsBlockSize));
    next_block += fpt_block_count;
    uint64_t collision_block = 0;
    uint64_t collision_block_count = 0;
    if (has_collision) {
        collision_block = next_block;
        collision_block_count = std::max<uint64_t>(1, pfs_ceil_div(collision_bytes.size(), kPfsBlockSize));
        next_block += collision_block_count;
    } else {
        ++next_block; // observed empty block after flat_path_table when no collisions
    }

    auto assign_contiguous = [&](PfsNativeInode& ino, uint64_t start, uint64_t blocks) {
        ino.db[0] = static_cast<int32_t>(start);
        for (uint64_t i = 1; i < blocks && i < ino.db.size(); ++i)
            ino.db[static_cast<size_t>(i)] = -1;
    };
    assign_contiguous(inodes[super_inode_no], super_root_block, 1);
    inodes[fpt_inode_no].db[0] = static_cast<int32_t>(fpt_block);
    for (uint64_t i = 1; i < fpt_block_count && i < inodes[fpt_inode_no].db.size(); ++i)
        inodes[fpt_inode_no].db[static_cast<size_t>(i)] = static_cast<int32_t>(fpt_block + i);
    inodes[fpt_inode_no].size = fpt_bytes.size();
    inodes[fpt_inode_no].size_compressed = fpt_bytes.size();
    inodes[fpt_inode_no].blocks = static_cast<uint32_t>(fpt_block_count);
    if (has_collision) {
        inodes[collision_inode_no].db[0] = static_cast<int32_t>(collision_block);
        for (uint64_t i = 1; i < collision_block_count && i < inodes[collision_inode_no].db.size(); ++i)
            inodes[collision_inode_no].db[static_cast<size_t>(i)] = static_cast<int32_t>(collision_block + i);
        inodes[collision_inode_no].size = collision_bytes.size();
        inodes[collision_inode_no].size_compressed = collision_bytes.size();
        inodes[collision_inode_no].blocks = static_cast<uint32_t>(collision_block_count);
    }

    root_dir.start_block = static_cast<uint32_t>(next_block);
    assign_contiguous(inodes[actual_root_inode], next_block, 1);
    ++next_block;
    for (PfsNativeDir* dir : dirs) {
        dir->start_block = static_cast<uint32_t>(next_block);
        const uint64_t blocks = std::max<uint64_t>(1, pfs_ceil_div(dir->raw_dirent_size, kPfsBlockSize));
        assign_contiguous(inodes[dir->inode], next_block, blocks);
        inodes[dir->inode].size = blocks * kPfsBlockSize;
        inodes[dir->inode].size_compressed = blocks * kPfsBlockSize;
        inodes[dir->inode].blocks = static_cast<uint32_t>(blocks);
        next_block += blocks;
    }
    for (auto& file : files) {
        file.start_block = static_cast<uint32_t>(next_block);
        const uint64_t blocks = pfs_ceil_div(file.size, kPfsBlockSize);
        assign_contiguous(inodes[file.inode], next_block, blocks);
        next_block += blocks;
    }

    // Construct the complete, zero-initialized PFS image.
    if (next_block > (static_cast<uint64_t>(std::numeric_limits<size_t>::max()) / kPfsBlockSize))
        throw std::runtime_error("PFS: el tema es demasiado grande para este dispositivo.");
    const uint64_t image_size = next_block * kPfsBlockSize;
    if (image_size > 0x7fffffffULL)
        throw std::runtime_error("PFS: esta versión limita la imagen interna a 2 GiB.");
    std::vector<uint8_t> image(static_cast<size_t>(image_size), 0);
    pfs_write_header(image, inode_count, next_block, inode_block_count, timestamp);

    // Write inode table in block 1, skipping a block tail if an inode would cross it.
    uint64_t inode_pos = kPfsBlockSize;
    for (const auto& ino : inodes) {
        if ((inode_pos % kPfsBlockSize) > (kPfsBlockSize - 0xA8u))
            inode_pos = pfs_ceil_div(inode_pos, kPfsBlockSize) * kPfsBlockSize;
        pfs_write_dinode32(image, inode_pos, ino);
        inode_pos += 0xA8u;
    }

    uint64_t super_pos = (inode_block_count + 1u) * kPfsBlockSize;
    for (const auto& d : super_dirents) pfs_write_dirent(image, super_pos, d);

    auto write_dir = [&](PfsNativeDir& dir) {
        const uint64_t cap = inodes[dir.inode].size;
        uint64_t pos = static_cast<uint64_t>(dir.start_block) * kPfsBlockSize;
        const uint64_t end = pos + cap;
        for (const auto& d : dir.dirents) {
            pfs_write_dirent(image, pos, d);
            if ((pos % kPfsBlockSize) > (kPfsBlockSize - kPfsDirentMaxSize))
                pos = pfs_ceil_div(pos, kPfsBlockSize) * kPfsBlockSize;
            if (pos > end) throw std::runtime_error("PFS: los directorios exceden el espacio reservado.");
        }
    };
    write_dir(root_dir);
    for (PfsNativeDir* dir : dirs) write_dir(*dir);

    auto write_blob = [&](const uint8_t* data, size_t size, uint64_t offset) {
        if (offset + size > image.size()) throw std::runtime_error("PFS: datos fuera de la imagen.");
        if (size) std::copy(data, data + size, image.begin() + static_cast<std::ptrdiff_t>(offset));
    };
    write_blob(fpt_bytes.data(), fpt_bytes.size(), fpt_block * kPfsBlockSize);
    if (has_collision) write_blob(collision_bytes.data(), collision_bytes.size(), collision_block * kPfsBlockSize);

    // Copy all user files into their contiguous data-block ranges.
    std::array<char, 64 * 1024> buffer{};
    for (const auto& file : files) {
        std::ifstream in(file.source, std::ios::binary);
        if (!in) throw std::runtime_error("No se pudo abrir para PFS: " + file.source.string());
        uint64_t out_pos = static_cast<uint64_t>(file.start_block) * kPfsBlockSize;
        uint64_t remaining = file.size;
        while (remaining) {
            const size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
            in.read(buffer.data(), static_cast<std::streamsize>(chunk));
            if (in.gcount() != static_cast<std::streamsize>(chunk))
                throw std::runtime_error("Lectura incompleta de archivo: " + file.source.string());
            write_blob(reinterpret_cast<const uint8_t*>(buffer.data()), chunk, out_pos);
            out_pos += chunk;
            remaining -= chunk;
        }
        // Detect files that changed after the directory scan. Silently packaging
        // only the old prefix would produce a valid-looking but incomplete PFS.
        char extra = 0;
        if (in.read(&extra, 1))
            throw std::runtime_error("PFS: el archivo cambió de tamaño durante la construcción: " + file.source.string());
        if (!in.eof())
            throw std::runtime_error("PFS: error al comprobar el final del archivo: " + file.source.string());
    }
    return image;
}

} // namespace

std::string generate_theme_param_sfo(const std::string& root_arg,
                                    const std::string& title,
                                    const std::string& title_id,
                                    const std::string& content_id,
                                    const std::string& provider) {
    try {
        if (!valid_title_id(title_id))
            throw std::runtime_error("Title ID no válido. Usa 4 letras y 5 números, por ejemplo CUSA12345.");
        if (!valid_content_id(content_id, title_id))
            throw std::runtime_error("Content ID no válido o no coincide con el Title ID.");
        if (!valid_metadata_text(title, 127))
            throw std::runtime_error("El nombre del tema debe ocupar entre 1 y 127 bytes UTF-8.");
        if (!valid_metadata_text(provider, 127))
            throw std::runtime_error("El nombre del creador debe ocupar entre 1 y 127 bytes UTF-8.");

        const fs::path root = fs::weakly_canonical(fs::path(root_arg));
        if (!fs::exists(root) || !fs::is_directory(root))
            throw std::runtime_error("La carpeta raíz del tema no existe.");
        const fs::path sce_sys = root / "sce_sys";
        fs::create_directories(sce_sys);

        std::vector<SfoValue> values;
        values.push_back(int_value("ATTRIBUTE", 0));
        values.push_back(string_value("CATEGORY", "ac", 4));
        values.push_back(string_value("CONTENT_ID", content_id, 48));
        values.push_back(string_value("CONTENT_VER", "01.00", 8));
        values.push_back(string_value("FORMAT", "obs", 4));
        values.push_back(int_value("IRO_TAG", 2));
        values.push_back(string_value("PROVIDER", provider, 128));
        values.push_back(string_value("PUBTOOLINFO", "c_date=" + utc_date(), 512));
        values.push_back(int_value("PUBTOOLVER", kPubtoolVersion));
        values.push_back(string_value("TITLE", title, 128));
        values.push_back(string_value("TITLE_ID", title_id, 12));
        values.push_back(string_value("VERSION", "01.00", 8));

        const std::vector<uint8_t> bytes = serialize_sfo(std::move(values));
        const fs::path output = sce_sys / "param.sfo";
        write_atomic(output, bytes, "PARAM.SFO");
        validate_theme_sfo(root, content_id);
        return "OK|PARAM.SFO generado|12 campos|" + std::to_string(bytes.size()) + " bytes|" + output.string();
    } catch (const std::exception& e) {
        return std::string("ERROR|") + e.what();
    } catch (...) {
        return "ERROR|Error nativo desconocido al generar PARAM.SFO.";
    }
}

std::string generate_theme_gp4(const std::string& root_arg,
                               const std::string& output_arg,
                               const std::string& content_id) {
    try {
        const fs::path root = fs::weakly_canonical(fs::path(root_arg));
        if (!fs::exists(root) || !fs::is_directory(root))
            throw std::runtime_error("La carpeta raíz del tema no existe.");
        ensure_theme_preview(root);
        const fs::path output = fs::absolute(fs::path(output_arg));
        const std::string root_name = root.filename().string();
        if (root_name.empty()) throw std::runtime_error("No se pudo determinar el nombre de la carpeta del tema.");

        if (!fs::is_regular_file(root / "theme.xml"))
            throw std::runtime_error("Falta theme.xml en la raíz del tema.");
        if (!fs::is_regular_file(root / "sce_sys" / "param.sfo"))
            throw std::runtime_error("Falta sce_sys/param.sfo. Genera primero los metadatos del tema.");
        // PIC1_PNG and ICON0_PNG are package-level metadata entries. Keep them
        // as explicit GP4 files under sce_sys; the PFS builder excludes them
        // from the inner theme filesystem by design.
        const auto validate_metadata_png = [&](const fs::path& path, const char* label) {
            if (!fs::is_regular_file(path))
                throw std::runtime_error(std::string("Falta ") + path.generic_string() +
                    " (entrada GP4 obligatoria " + label + ").");
            std::ifstream image(path, std::ios::binary);
            std::array<uint8_t, 8> signature{};
            image.read(reinterpret_cast<char*>(signature.data()),
                       static_cast<std::streamsize>(signature.size()));
            static constexpr std::array<uint8_t, 8> png_signature =
                {137, 80, 78, 71, 13, 10, 26, 10};
            if (image.gcount() != static_cast<std::streamsize>(signature.size()) ||
                signature != png_signature)
                throw std::runtime_error(path.generic_string() + " no contiene una cabecera PNG válida.");
        };
        validate_metadata_png(root / "sce_sys" / "pic1.png", "PIC1_PNG");
        validate_metadata_png(root / "sce_sys" / "icon0.png", "ICON0_PNG");
        if (!fs::is_directory(root / "texture"))
            throw std::runtime_error("Falta la carpeta texture/.");
        const bool home_music_enabled =
            themepkg::semantic::home_bgm_enabled_from_project(root.string());
        if (home_music_enabled && !fs::is_directory(root / "sound"))
            throw std::runtime_error("homebgm-enable está activado, pero falta la carpeta sound/.");
        validate_theme_sfo(root, content_id);

        // Both system backgrounds are mandatory. Accept either editable source
        // names or already-canonical PS4 target names.
        const fs::path home_source = root / "texture" / "background" / "background_home.png";
        const fs::path functions_source = root / "texture" / "background" / "background_functions.png";
        const fs::path home_target = root / "texture" / "background" / "homescreen.png";
        const fs::path functions_target = root / "texture" / "background" / "functionscreen.png";
        if (!fs::is_regular_file(home_source) && !fs::is_regular_file(home_target))
            throw std::runtime_error("Falta el fondo de inicio: agrega texture/background/background_home.png (o homescreen.png).");
        if (!fs::is_regular_file(functions_source) && !fs::is_regular_file(functions_target))
            throw std::runtime_error("Falta el fondo de funciones: agrega texture/background/background_functions.png (o functionscreen.png).");

        std::vector<fs::path> files;
        DirNode dirs;
        std::set<std::string> target_paths;
        for (const auto& entry : fs::recursive_directory_iterator(root)) {
            const fs::path rel = fs::relative(entry.path(), root);
            if (excluded_path(rel) || entry.is_directory()) continue;
            if (!entry.is_regular_file() || rel.empty()) continue;

            const fs::path target_rel = gp4_target_path(rel);
            const std::string target_key = target_rel.generic_string();
            if (!target_paths.insert(target_key).second)
                throw std::runtime_error("Dos archivos intentan ocupar la misma ruta del PKG: " + target_key);
            files.push_back(rel);
            add_directory_path(dirs, target_rel.parent_path());
        }
        std::sort(files.begin(), files.end());
        if (files.empty()) throw std::runtime_error("No hay archivos de tema para incluir en el GP4.");

        std::ostringstream xml;
        xml << "<?xml version=\"1.0\" encoding=\"utf-8\" standalone=\"yes\"?>\n";
        xml << "<psproject fmt=\"gp4\" version=\"1000\">\n";
        xml << " <volume>\n";
        xml << "  <volume_type>pkg_ps4_theme</volume_type>\n";
        xml << "  <volume_id></volume_id>\n";
        const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm tm{};
#if defined(_WIN32)
        gmtime_s(&tm, &now);
#else
        gmtime_r(&now, &tm);
#endif
        char timestamp[32]{};
        std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &tm);
        xml << "  <volume_ts>" << timestamp << "</volume_ts>\n";
        xml << "  <package content_id=\"" << xml_escape(content_id)
            << "\" passcode=\"00000000000000000000000000000000\"/>\n";
        // System Software themes have no application chunk_info/storage_type block.
        xml << " </volume>\n";
        xml << " <files img_no=\"0\">\n";
        for (const auto& rel : files) {
            const fs::path target_rel = gp4_target_path(rel);
            const std::string target = target_rel.generic_string();
            const std::string origin = root_name + "\\" + gp4_path(rel);
            xml << "  <file targ_path=\"" << xml_escape(target)
                << "\" orig_path=\"" << xml_escape(origin) << "\"/>\n";
        }
        xml << " </files>\n";
        xml << " <rootdir>\n";
        render_dirs(xml, dirs, 4);
        xml << " </rootdir>\n";
        xml << "</psproject>\n";

        const std::string data = xml.str();
        const std::vector<uint8_t> bytes(data.begin(), data.end());
        write_atomic(output, bytes, "GP4");
        return "OK|GP4 generado|" + std::to_string(files.size()) + " archivos|" + output.string();
    } catch (const std::exception& e) {
        return std::string("ERROR|") + e.what();
    } catch (...) {
        return "ERROR|Error nativo desconocido al generar GP4.";
    }
}

std::string build_theme_inner_pfs(const std::string& root_arg, const std::string& output_arg) {
    try {
        const fs::path root = fs::weakly_canonical(fs::path(root_arg));
        if (!fs::exists(root) || !fs::is_directory(root))
            throw std::runtime_error("La carpeta raíz del tema no existe.");
        ensure_theme_preview(root);
        const fs::path output = fs::absolute(fs::path(output_arg));
        if (output.parent_path().empty())
            throw std::runtime_error("No se pudo resolver la carpeta de salida del PFS.");
        const fs::path relative_output = output.lexically_normal().lexically_relative(root.lexically_normal());
        if (!relative_output.empty() && *relative_output.begin() != fs::path("..") &&
            *relative_output.begin() != fs::path("GP4"))
            throw std::runtime_error("Guarda el PFS dentro de GP4/ o fuera de la carpeta del tema.");
        const std::vector<uint8_t> image = build_theme_inner_pfs_image(root);
        write_atomic(output, image, "PFS interno");
        return "OK|PFS interno generado|" + std::to_string(image.size()) + " bytes|" + output.string();
    } catch (const std::exception& e) {
        return std::string("ERROR|") + e.what();
    } catch (...) {
        return "ERROR|Error nativo desconocido al generar PFS interno.";
    }
}
std::string build_theme_outer_pfs(const std::string& root_arg,
                                  const std::string& output_arg,
                                  const std::string& content_id) {
    fs::path pfsc_partial;
    try {
        const fs::path root = fs::weakly_canonical(fs::path(root_arg));
        if (!fs::exists(root) || !fs::is_directory(root))
            throw std::runtime_error("La carpeta raíz del tema no existe.");
        if (output_arg.empty()) throw std::runtime_error("La ruta de salida del PFS externo está vacía.");
        if (content_id.empty()) throw std::runtime_error("El Content ID está vacío.");
        validate_theme_sfo(root, content_id);

        const fs::path output = fs::absolute(fs::path(output_arg));
        if (output.parent_path().empty())
            throw std::runtime_error("No se pudo resolver la carpeta de salida del PFS externo.");
        fs::create_directories(output.parent_path());

        const std::string raw_name = root.filename().string();
        std::string safe_name;
        bool previous_was_replacement = false;
        for (unsigned char u : raw_name) {
            const bool allowed = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') ||
                                 (u >= '0' && u <= '9') || u == '_' || u == '-';
            if (allowed) {
                safe_name.push_back(static_cast<char>(u));
                previous_was_replacement = false;
            } else if (!previous_was_replacement) {
                safe_name.push_back('_');
                previous_was_replacement = true;
            }
        }
        while (!safe_name.empty() && safe_name.front() == '_') safe_name.erase(safe_name.begin());
        while (!safe_name.empty() && safe_name.back() == '_') safe_name.pop_back();
        if (safe_name.empty()) safe_name = "Theme";
        const fs::path inner_path = output.parent_path() / (safe_name + "_inner.pfs");
        const fs::path pfsc_path = output.parent_path() / (safe_name + "_inner.pfsc");
        if (output.lexically_normal() == inner_path.lexically_normal() ||
            output.lexically_normal() == pfsc_path.lexically_normal())
            throw std::runtime_error("La salida externa no puede sobrescribir el PFS interno ni el PFSC.");
        pfsc_partial = pfsc_path.string() + ".partial";
        if (fs::exists(pfsc_partial))
            throw std::runtime_error("Ya existe un PFSC parcial; inspecciónalo o elimínalo antes de reintentar.");

        const std::string inner_result = build_theme_inner_pfs(root.string(), inner_path.string());
        if (inner_result.rfind("OK|", 0) != 0)
            throw std::runtime_error("No se pudo construir el PFS interno: " + inner_result);

        crypto::write_pfsc_wrapper(inner_path.string(), pfsc_partial.string());
        if (!fs::is_regular_file(pfsc_partial))
            throw std::runtime_error("El archivo PFSC generado está incompleto.");
        const uint64_t inner_size = fs::file_size(inner_path);
        const uint64_t pfsc_size = fs::file_size(pfsc_partial);
        std::ifstream pfsc_check(pfsc_partial, std::ios::binary);
        std::array<uint8_t, 0x30> pfsc_header{};
        pfsc_check.read(reinterpret_cast<char*>(pfsc_header.data()),
                        static_cast<std::streamsize>(pfsc_header.size()));
        if (pfsc_check.gcount() != static_cast<std::streamsize>(pfsc_header.size()) ||
            pfsc_header[0] != 'P' || pfsc_header[1] != 'F' ||
            pfsc_header[2] != 'S' || pfsc_header[3] != 'C')
            throw std::runtime_error("La cabecera del archivo PFSC no es válida.");
        const auto read_le32 = [&](size_t offset) -> uint32_t {
            return static_cast<uint32_t>(pfsc_header[offset]) |
                   (static_cast<uint32_t>(pfsc_header[offset + 1]) << 8u) |
                   (static_cast<uint32_t>(pfsc_header[offset + 2]) << 16u) |
                   (static_cast<uint32_t>(pfsc_header[offset + 3]) << 24u);
        };
        const auto read_le64 = [&](size_t offset) -> uint64_t {
            uint64_t value = 0;
            for (unsigned i = 0; i < 8; ++i)
                value |= static_cast<uint64_t>(pfsc_header[offset + i]) << (8u * i);
            return value;
        };
        const uint64_t pfsc_header_size = read_le64(0x20);
        if (read_le32(0x0c) != 0x10000u || read_le64(0x28) != inner_size ||
            pfsc_header_size < 0x10000u || (pfsc_header_size % 0x10000u) != 0 ||
            pfsc_size != pfsc_header_size + inner_size)
            throw std::runtime_error("El tamaño o los campos de la cabecera PFSC no coinciden con el PFS interno.");
        pfsc_check.close();
        if (std::rename(pfsc_partial.string().c_str(), pfsc_path.string().c_str()) != 0)
            throw std::runtime_error("No se pudo publicar el PFSC intermedio.");
        pfsc_partial.clear();

        // System-theme GP4 manifests use a 32-character zero passcode. The
        // PFS header seed is currently zero-initialized by the validated layout.
        const crypto::Key256 ekpfs = crypto::derive_content_key(
            content_id, std::string(32, '0'), 1);
        const pfs::PfsExternalBuildResult result =
            pfs::build_signed_encrypted_outer_pfs_image_from_file(
                output.string(), pfsc_path.string(), ekpfs);
        if (!result.hmac_signed || !result.aes_xts_encrypted ||
            result.bytes_written != result.layout.total_size ||
            !fs::is_regular_file(output) || fs::file_size(output) != result.layout.total_size)
            throw std::runtime_error("La imagen PFS externa no superó las comprobaciones finales de tamaño/cripto.");

        return "OK|PFS externo generado (intermedio)|HMAC=OK|AES-XTS=OK|PFSC=" +
               std::to_string(result.pfsc_source_size) + " bytes|PFS externo=" +
               std::to_string(result.bytes_written) + " bytes|" + output.string();
    } catch (const std::exception& e) {
        if (!pfsc_partial.empty()) {
            std::error_code ignored;
            fs::remove(pfsc_partial, ignored);
        }
        return std::string("ERROR|") + e.what();
    } catch (...) {
        if (!pfsc_partial.empty()) {
            std::error_code ignored;
            fs::remove(pfsc_partial, ignored);
        }
        return "ERROR|Error nativo desconocido al generar PFS externo.";
    }
}
} // namespace themepkg
