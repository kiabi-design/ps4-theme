// Reverse of the PKG builder: PKG -> outer PFS (AES-XTS) -> PFSC -> inner PFS -> files.
// Supports fake/debug PKGs protected with a known passcode (default: 32 zeros), the same
// scheme used by the builder. Retail/RSA-protected PKGs are rejected with a clear message.
#include "pkg_import.h"

#include "pkg_container_format.h"
#include "pkg_engine_crypto.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace themepkg::import_pkg {
namespace {

constexpr uint64_t kMaxImageBytes = 512ull * 1024 * 1024;
constexpr uint64_t kMaxTotalBytes = 1024ull * 1024 * 1024;
constexpr uint32_t kMaxFiles = 20000;
constexpr uint16_t kModeSigned = 0x1, kModeIs64 = 0x2, kModeEncrypted = 0x4;

[[noreturn]] void fail(const std::string& m) { throw std::runtime_error(m); }

uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | (uint64_t(le32(p + 4)) << 32); }

using Bytes = std::vector<uint8_t>;

Bytes read_range(const std::string& path, uint64_t off, uint64_t size) {
    if (size > kMaxImageBytes) fail("El PKG es demasiado grande para importarlo en el teléfono.");
    std::ifstream in(path, std::ios::binary);
    if (!in) fail("No se pudo abrir el archivo PKG.");
    in.seekg(static_cast<std::streamoff>(off), std::ios::beg);
    Bytes out(static_cast<size_t>(size));
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size));
    if (static_cast<uint64_t>(in.gcount()) != size) fail("El PKG está truncado.");
    return out;
}

// ------------------------------------------------------------------ PFS reader
struct Inode {
    uint16_t mode = 0;
    uint32_t flags = 0;
    int64_t size = 0;
    uint32_t blocks = 0;
    std::array<uint32_t, 12> direct{};
    std::array<uint32_t, 5> indirect{};
};

struct DirEntry { uint32_t ino; int32_t type; std::string name; };
struct FileRef { std::string path; uint32_t ino; };

class Pfs {
public:
    explicit Pfs(const Bytes& image) : img_(image) {
        if (img_.size() < 0x10000) fail("Imagen PFS demasiado pequeña.");
        const uint8_t* h = img_.data();
        if (le64(h) != 1 || le64(h + 8) != 20130315) fail("Cabecera PFS no válida (¿PKG cifrado con otra clave?).");
        mode_ = le16(h + 0x1C);
        block_ = le32(h + 0x20);
        if (block_ < 0x1000 || block_ > 0x100000 || (block_ & (block_ - 1))) fail("Tamaño de bloque PFS no válido.");
        if (mode_ & kModeIs64) fail("PFS de 64 bits no soportado.");
        signed_ = (mode_ & kModeSigned) != 0;
        inode_size_ = signed_ ? 0x2C8 : 0xA8;
        ref_size_ = signed_ ? 36 : 4;
        ref_off_ = signed_ ? 32 : 0;
        ninode_ = static_cast<uint64_t>(static_cast<int64_t>(le64(h + 0x30)));
    }

    uint16_t mode() const { return mode_; }
    std::array<uint8_t, 16> seed() const { std::array<uint8_t, 16> s{}; std::memcpy(s.data(), img_.data() + 0x370, 16); return s; }

    Inode inode(uint64_t n) const {
        if (n >= ninode_) fail("Número de inodo fuera de rango.");
        const uint64_t per = block_ / inode_size_;
        const uint64_t off = (1 + n / per) * block_ + (n % per) * inode_size_;
        if (off + inode_size_ > img_.size()) fail("Inodo fuera de la imagen.");
        const uint8_t* p = img_.data() + off;
        Inode r;
        r.mode = le16(p); r.flags = le32(p + 4);
        r.size = static_cast<int64_t>(le64(p + 8));
        r.blocks = le32(p + 0x60);
        for (int i = 0; i < 12; ++i) r.direct[i] = le32(p + 0x64 + i * ref_size_ + ref_off_);
        for (int i = 0; i < 5; ++i) r.indirect[i] = le32(p + 0x64 + 12 * ref_size_ + i * ref_size_ + ref_off_);
        return r;
    }

    Bytes read(const Inode& n) const {
        // The "compressed" inode flag marks the PFSC-wrapped pfs_image.dat; it is decoded by decode_pfsc().
        if (n.size < 0 || static_cast<uint64_t>(n.size) > kMaxImageBytes) fail("Tamaño de archivo PFS no válido.");
        const uint64_t size = static_cast<uint64_t>(n.size);
        uint64_t blocks = n.blocks ? n.blocks : (size + block_ - 1) / block_;
        std::vector<uint32_t> list;
        if (blocks > 1 && n.direct[1] == 0xFFFFFFFFu) {
            // Unsigned (inner) PFS stores contiguous files as direct[0]=first block, remaining pointers = -1.
            for (uint64_t i = 0; i < blocks; ++i) list.push_back(static_cast<uint32_t>(n.direct[0] + i));
        } else {
            for (uint64_t i = 0; i < blocks && i < 12; ++i) list.push_back(n.direct[i]);
        }
        if (blocks > 12 && !(n.direct[1] == 0xFFFFFFFFu)) {
            const uint64_t per = block_ / ref_size_;
            if (blocks - 12 > per) fail("Archivo demasiado grande (doble indirección no soportada).");
            const uint64_t base = static_cast<uint64_t>(n.indirect[0]) * block_;
            if (base + (blocks - 12) * ref_size_ > img_.size()) fail("Bloque indirecto fuera de la imagen.");
            for (uint64_t i = 0; i < blocks - 12; ++i) list.push_back(le32(img_.data() + base + i * ref_size_ + ref_off_));
        }
        Bytes out;
        out.reserve(static_cast<size_t>(std::min<uint64_t>(size, kMaxImageBytes)));
        for (uint32_t b : list) {
            const uint64_t off = static_cast<uint64_t>(b) * block_;
            if (off + block_ > img_.size()) fail("Bloque de datos fuera de la imagen.");
            out.insert(out.end(), img_.begin() + off, img_.begin() + off + block_);
            if (out.size() >= size) break;
        }
        if (out.size() < size) fail("Archivo PFS incompleto.");
        out.resize(static_cast<size_t>(size));
        return out;
    }

    std::vector<DirEntry> list_dir(uint32_t ino) const {
        const Inode n = inode(ino);
        if (!(n.mode & 16384)) fail("Se esperaba un directorio PFS.");
        const Bytes data = read(n);
        std::vector<DirEntry> out;
        size_t pos = 0;
        while (pos + 16 <= data.size()) {
            const uint32_t e_ino = le32(&data[pos]), e_type = le32(&data[pos + 4]);
            const uint32_t nlen = le32(&data[pos + 8]), ent = le32(&data[pos + 12]);
            if (ent == 0) { pos = (pos / block_ + 1) * block_; continue; }
            if (ent < 16 + nlen || pos + ent > data.size()) fail("Entrada de directorio PFS dañada.");
            out.push_back({e_ino, static_cast<int32_t>(e_type), std::string(reinterpret_cast<const char*>(&data[pos + 16]), nlen)});
            pos += ent;
        }
        return out;
    }

    void walk(uint32_t ino, const std::string& prefix, std::vector<FileRef>& files, int depth = 0) const {
        if (depth > 32) fail("Árbol PFS demasiado profundo.");
        for (const auto& e : list_dir(ino)) {
            if (e.type == 4 || e.type == 5 || e.name == "." || e.name == "..") continue;
            const std::string path = prefix.empty() ? e.name : prefix + "/" + e.name;
            if (e.type == 3) walk(e.ino, path, files, depth + 1);
            else if (e.type == 2) {
                files.push_back({path, e.ino});
                if (files.size() > kMaxFiles) fail("Demasiados archivos en el PKG.");
            }
        }
    }

private:
    const Bytes& img_;
    uint16_t mode_ = 0;
    uint32_t block_ = 0;
    bool signed_ = false;
    size_t inode_size_ = 0, ref_size_ = 0, ref_off_ = 0;
    uint64_t ninode_ = 0;
};

// ------------------------------------------------------------------ PFSC
Bytes decode_pfsc(const Bytes& c) {
    if (c.size() < 0x430 || std::memcmp(c.data(), "PFSC", 4) != 0) fail("Contenedor PFSC no válido.");
    const uint32_t bs = le32(&c[0x0C]);
    const uint64_t table = le64(&c[0x18]);
    const uint64_t length = le64(&c[0x28]);
    if (bs < 0x1000 || bs > 0x100000 || length > kMaxImageBytes) fail("Parámetros PFSC no válidos.");
    const uint64_t nblocks = (length + bs - 1) / bs;
    if (table + (nblocks + 1) * 8 > c.size()) fail("Tabla de bloques PFSC fuera del archivo.");
    Bytes out(static_cast<size_t>(nblocks * bs), 0);
    for (uint64_t i = 0; i < nblocks; ++i) {
        const uint64_t a = le64(&c[table + i * 8]), b = le64(&c[table + (i + 1) * 8]);
        if (b < a || b > c.size()) fail("Bloque PFSC fuera del archivo.");
        const uint64_t sz = b - a;
        uint8_t* dst = out.data() + i * bs;
        if (sz == 0) continue;                                   // sparse block
        if (sz == bs) { std::memcpy(dst, &c[a], bs); continue; } // stored
        uLongf dlen = bs;
        if (sz > bs || uncompress(dst, &dlen, &c[a], static_cast<uLong>(sz)) != Z_OK)
            fail("No se pudo descomprimir un bloque PFSC.");
    }
    out.resize(static_cast<size_t>(length));
    return out;
}

// ------------------------------------------------------------------ SFO
std::map<std::string, std::string> parse_sfo(const Bytes& s) {
    std::map<std::string, std::string> r;
    if (s.size() < 0x14 || std::memcmp(s.data(), "\0PSF", 4) != 0) return r;
    const uint32_t kt = le32(&s[8]), dt = le32(&s[12]), n = le32(&s[16]);
    for (uint32_t i = 0; i < n && 0x14 + (i + 1) * 16 <= s.size(); ++i) {
        const uint8_t* e = &s[0x14 + i * 16];
        const uint16_t ko = le16(e), fmt = le16(e + 2);
        const uint32_t len = le32(e + 4), doff = le32(e + 12);
        if (kt + ko >= s.size() || dt + doff + len > s.size()) continue;
        const std::string key(reinterpret_cast<const char*>(&s[kt + ko]));
        if (fmt == 0x0004 || fmt == 0x0204) {                    // utf-8 string
            std::string v(reinterpret_cast<const char*>(&s[dt + doff]), len);
            v.erase(std::find(v.begin(), v.end(), '\0'), v.end());
            r[key] = v;
        }
    }
    return r;
}

bool safe_rel(const std::string& p) {
    if (p.empty() || p[0] == '/' || p.find('\\') != std::string::npos || p.find('\0') != std::string::npos) return false;
    size_t i = 0;
    while (i <= p.size()) {
        size_t j = p.find('/', i); if (j == std::string::npos) j = p.size();
        const std::string seg = p.substr(i, j - i);
        if (seg.empty() || seg == "." || seg == "..") return false;
        i = j + 1;
    }
    return true;
}

void write_file(const fs::path& root, const std::string& rel, const Bytes& data) {
    const fs::path dest = root / rel;
    fs::create_directories(dest.parent_path());
    std::ofstream o(dest, std::ios::binary | std::ios::trunc);
    if (!o) fail("No se pudo escribir " + rel);
    o.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!o) fail("Error de escritura en " + rel);
}

} // namespace

Summary import_theme_pkg(const std::string& pkg_path, const std::string& dest_dir, const std::string& passcode) {
    if (passcode.size() != 32) fail("El passcode debe tener 32 caracteres.");
    pkg::Inspection info;
    try { info = pkg::inspect_pkg_file(pkg_path); }
    catch (const std::exception&) { fail("El archivo no es un PKG de PS4 válido."); }
    const auto& h = info.header;
    if (!info.has_pfs_image || h.pfs_image_size == 0) fail("El PKG no contiene imagen PFS.");

    // 1. outer PFS image (header block is plain, sectors >= 16 are AES-XTS encrypted)
    Bytes outer = read_range(pkg_path, h.pfs_image_offset, h.pfs_image_size);
    {
        if (outer.size() < 0x10000 || le64(outer.data() + 8) != 20130315) fail("Imagen PFS externa no válida.");
        const uint16_t mode = le16(outer.data() + 0x1C);
        if (mode & kModeEncrypted) {
            std::array<uint8_t, 16> seed{};
            std::memcpy(seed.data(), outer.data() + 0x370, 16);
            const auto ekpfs = crypto::derive_content_key(h.content_id, passcode, 1);
            const auto keys = crypto::derive_pfs_xts_keys(ekpfs, seed);
            std::vector<uint8_t> sector(0x1000);
            for (uint64_t s = 16; (s + 1) * 0x1000 <= outer.size(); ++s) {
                std::memcpy(sector.data(), outer.data() + s * 0x1000, 0x1000);
                crypto::aes128_xts_crypt_sector(sector, s, keys, false);
                std::memcpy(outer.data() + s * 0x1000, sector.data(), 0x1000);
            }
        }
    }

    Pfs outer_fs(outer);
    std::vector<FileRef> outer_files;
    try { outer_fs.walk(0, "", outer_files); }
    catch (const std::exception&) {
        fail("No se pudo leer el PKG: probablemente está cifrado con una clave distinta (solo se admiten PKG de tema con passcode por defecto).");
    }
    const FileRef* image = nullptr;
    for (const auto& f : outer_files) if (f.path == "uroot/pfs_image.dat") image = &f;
    if (!image) for (const auto& f : outer_files) if (f.path.size() >= 13 && f.path.compare(f.path.size() - 13, 13, "pfs_image.dat") == 0) image = &f;
    if (!image) fail("El PKG no contiene pfs_image.dat.");

    // 2. PFSC -> inner PFS
    const Bytes inner_img = decode_pfsc(outer_fs.read(outer_fs.inode(image->ino)));
    Pfs inner(inner_img);
    std::vector<FileRef> inner_files;
    inner.walk(0, "", inner_files);

    // 3. collect files under uroot/
    std::vector<std::pair<std::string, uint32_t>> items;
    for (const auto& f : inner_files) {
        std::string rel = f.path;
        if (rel.rfind("uroot/", 0) == 0) rel = rel.substr(6);
        else if (rel == "flat_path_table") continue;
        items.emplace_back(rel, f.ino);
    }
    // Some PKGs wrap everything in one extra directory: hoist it when theme.xml lives there.
    bool root_theme = false;
    for (const auto& it : items) if (it.first == "theme.xml") root_theme = true;
    if (!root_theme) {
        std::string prefix;
        for (const auto& it : items) {
            const auto pos = it.first.rfind("/theme.xml");
            if (pos != std::string::npos && it.first.find('/') == pos) { prefix = it.first.substr(0, pos + 1); break; }
        }
        if (!prefix.empty()) {
            std::vector<std::pair<std::string, uint32_t>> hoisted;
            for (auto& it : items) if (it.first.rfind(prefix, 0) == 0) hoisted.emplace_back(it.first.substr(prefix.size()), it.second);
            items.swap(hoisted);
        }
    }

    Summary sum;
    const fs::path root(dest_dir);
    fs::create_directories(root);
    for (const auto& it : items) {
        if (!safe_rel(it.first)) continue;
        const Bytes data = inner.read(inner.inode(it.second));
        sum.bytes += data.size();
        if (sum.bytes > kMaxTotalBytes) fail("El contenido del PKG es demasiado grande.");
        write_file(root, it.first, data);
        ++sum.files;
        if (it.first == "theme.xml") sum.has_theme_xml = true;
    }

    // 4. package-level entries (PARAM.SFO / icon0 / pic1) when stored unencrypted
    sum.content_id = h.content_id;
    for (const auto& e : info.entries) {
        const bool encrypted = (e.flags1 & 0x80000000u) != 0;
        const char* rel = e.id == pkg::kEntryParamSfo ? "sce_sys/param.sfo"
                        : e.id == pkg::kEntryIcon0Png ? "sce_sys/icon0.png"
                        : e.id == pkg::kEntryPic1Png ? "sce_sys/pic1.png" : nullptr;
        if (!rel || encrypted || e.data_size == 0 || e.data_size > 64u * 1024 * 1024) continue;
        Bytes data;
        try { data = read_range(pkg_path, e.data_offset, e.data_size); } catch (...) { continue; }
        write_file(root, rel, data);
        if (e.id == pkg::kEntryParamSfo) {
            const auto sfo = parse_sfo(data);
            auto get = [&](const char* k) { auto f = sfo.find(k); return f == sfo.end() ? std::string() : f->second; };
            sum.title = get("TITLE");
            sum.title_id = get("TITLE_ID");
            const std::string cid = get("CONTENT_ID");
            if (!cid.empty()) sum.content_id = cid;
        }
    }
    return sum;
}

} // namespace themepkg::import_pkg
