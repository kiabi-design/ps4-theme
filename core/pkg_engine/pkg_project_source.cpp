#include "pkg_project_source.h"
#include "theme_semantic_validator.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <stdexcept>

namespace themepkg::pkgformat {
namespace fs = std::filesystem;
namespace {

constexpr std::array<unsigned char, 8> kPngSignature =
    {137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::array<unsigned char, 4> kSfoMagic = {0x00, 0x50, 0x53, 0x46};

bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

bool excluded(const fs::path& rel) {
    if (rel.empty()) return true;
    const std::string first = rel.begin()->string();
    const std::string path = rel.generic_string();
    if (first == "GP4" || first == "imports" || first == ".app-settings" ||
        first == ".git" || first == "__MACOSX") return true;
    if (path == "project.json" || starts_with(path, "project.json.")) return true;
    return rel.extension() == ".partial" || rel.extension() == ".tmp" ||
           path == ".DS_Store";
}

bool has_signature(const fs::path& path, const unsigned char* expected,
                   std::size_t length) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::array<unsigned char, 8> bytes{};
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length));
    return in.gcount() == static_cast<std::streamsize>(length) &&
           std::equal(expected, expected + length, bytes.begin());
}

ProjectFileRole role_for(const std::string& path) {
    if (path == "sce_sys/param.sfo") return ProjectFileRole::ParamSfo;
    if (path == "sce_sys/icon0.png") return ProjectFileRole::Icon0Png;
    if (path == "sce_sys/pic1.png") return ProjectFileRole::Pic1Png;
    if (path == "theme.xml") return ProjectFileRole::ThemeXml;
    return ProjectFileRole::InnerPfs;
}

void require_file(const fs::path& root, const std::string& relative,
                  const std::string& message) {
    std::error_code ec;
    if (!fs::is_regular_file(root / relative, ec) || ec)
        throw std::runtime_error(message);
}

bool exists_any(const fs::path& root, const char* a, const char* b) {
    std::error_code ec;
    const bool first = fs::is_regular_file(root / a, ec) && !ec;
    ec.clear();
    const bool second = fs::is_regular_file(root / b, ec) && !ec;
    return first || second;
}

void validate_nonempty(const fs::path& path, const std::string& message) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size == 0) throw std::runtime_error(message);
}

} // namespace

ProjectSourceReport inspect_theme_project_source(const std::string& theme_root) {
    ProjectSourceReport report;
    try {
        if (theme_root.empty()) throw std::runtime_error("La ruta del proyecto está vacía.");
        std::error_code ec;
        const fs::path root = fs::weakly_canonical(fs::path(theme_root), ec);
        if (ec || !fs::is_directory(root))
            throw std::runtime_error("La carpeta raíz del proyecto no existe o no es accesible.");

        require_file(root, "theme.xml", "Falta theme.xml en la raíz del proyecto.");
        require_file(root, "sce_sys/param.sfo", "Falta sce_sys/param.sfo.");
        require_file(root, "sce_sys/icon0.png", "Falta sce_sys/icon0.png.");
        require_file(root, "sce_sys/pic1.png", "Falta sce_sys/pic1.png.");
        if (!has_signature(root / "sce_sys/param.sfo", kSfoMagic.data(), kSfoMagic.size()))
            throw std::runtime_error("sce_sys/param.sfo no tiene la firma PSF 00 50 53 46.");
        if (!has_signature(root / "sce_sys/icon0.png", kPngSignature.data(), kPngSignature.size()))
            throw std::runtime_error("sce_sys/icon0.png no contiene una cabecera PNG válida.");
        if (!has_signature(root / "sce_sys/pic1.png", kPngSignature.data(), kPngSignature.size()))
            throw std::runtime_error("sce_sys/pic1.png no contiene una cabecera PNG válida.");
        validate_nonempty(root / "theme.xml", "theme.xml está vacío.");
        validate_nonempty(root / "sce_sys/param.sfo", "sce_sys/param.sfo está vacío.");

        if (!fs::is_directory(root / "texture"))
            throw std::runtime_error("El proyecto requiere la carpeta texture/.");
        const bool home_music_enabled =
            themepkg::semantic::home_bgm_enabled_from_project(root.string());
        if (home_music_enabled && !fs::is_directory(root / "sound"))
            throw std::runtime_error("homebgm-enable está activado, pero falta la carpeta sound/.");
        if (!exists_any(root, "texture/background/background_home.png",
                        "texture/background/homescreen.png"))
            throw std::runtime_error("Falta el fondo de inicio (background_home.png o homescreen.png).");
        if (!exists_any(root, "texture/background/background_functions.png",
                        "texture/background/functionscreen.png"))
            throw std::runtime_error("Falta el fondo de funciones (background_functions.png o functionscreen.png).");

        std::set<std::string> seen;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::none, ec), end;
             it != end; it.increment(ec)) {
            if (ec) throw std::runtime_error("No se pudo recorrer el proyecto: " + ec.message());
            const fs::file_status status = it->symlink_status(ec);
            if (ec) throw std::runtime_error("No se pudo consultar un recurso del proyecto.");
            if (fs::is_symlink(status))
                throw std::runtime_error("No se permiten enlaces simbólicos en el proyecto: " +
                                         fs::relative(it->path(), root).generic_string());
            const fs::path rel = fs::relative(it->path(), root, ec);
            if (ec) throw std::runtime_error("No se pudo resolver una ruta relativa del proyecto.");
            if (excluded(rel)) {
                if (fs::is_directory(status)) it.disable_recursion_pending();
                continue;
            }
            if (fs::is_directory(status)) continue;
            if (!fs::is_regular_file(status)) continue;

            const std::string relative = rel.generic_string();
            if (!seen.insert(relative).second)
                throw std::runtime_error("Ruta de recurso duplicada: " + relative);
            const std::uint64_t size = fs::file_size(it->path(), ec);
            if (ec) throw std::runtime_error("No se pudo leer el tamaño de " + relative);
            if (size > std::numeric_limits<std::uint64_t>::max() - report.total_bytes)
                throw std::runtime_error("El tamaño total del proyecto excede el límite permitido.");
            report.total_bytes += size;
            ProjectSourceFile file;
            file.relative_path = relative;
            file.size = size;
            file.role = role_for(relative);
            if (file.role == ProjectFileRole::InnerPfs) {
                if (size > std::numeric_limits<std::uint64_t>::max() - report.inner_pfs_bytes)
                    throw std::runtime_error("El tamaño del PFS interno excede el límite permitido.");
                report.inner_pfs_bytes += size;
            }
            report.files.push_back(std::move(file));
        }
        if (ec) throw std::runtime_error("Error al terminar el recorrido del proyecto: " + ec.message());
        std::sort(report.files.begin(), report.files.end(),
                  [](const ProjectSourceFile& a, const ProjectSourceFile& b) {
                      return a.relative_path < b.relative_path;
                  });
        if (report.files.empty()) throw std::runtime_error("El proyecto no contiene archivos empaquetables.");

        // Q15: make Q14 semantic checks mandatory for every project accepted by
        // the real PKG source preflight. This remains read-only and runs before
        // any GP4/PFS/PKG output is created.
        const auto semantic = themepkg::semantic::validate_static_theme_project(root.string());
        if (!semantic.valid)
            throw std::runtime_error("Validación semántica Q14 rechazada: " + semantic.error);
        report.semantic_validation_passed = true;
        report.semantic_png_count = semantic.png_count;
        report.semantic_png_chunks_checked = semantic.png_chunks_checked;
        report.semantic_png_bytes_checked = semantic.png_bytes_checked;
        report.semantic_at9_bytes = semantic.at9_bytes;

        if (report.files.size() > std::numeric_limits<std::uint32_t>::max())
            throw std::runtime_error("El proyecto contiene demasiados archivos.");
        report.file_count = static_cast<std::uint32_t>(report.files.size());
        report.valid = true;
    } catch (const std::exception& e) {
        report.error = e.what();
        report.valid = false;
        report.files.clear();
        report.total_bytes = 0;
        report.inner_pfs_bytes = 0;
        report.file_count = 0;
        report.semantic_validation_passed = false;
        report.semantic_png_count = 0;
        report.semantic_png_chunks_checked = 0;
        report.semantic_png_bytes_checked = 0;
        report.semantic_at9_bytes = 0;
    } catch (...) {
        report.error = "Error nativo desconocido al inspeccionar el proyecto.";
        report.valid = false;
        report.files.clear();
    }
    return report;
}

} // namespace themepkg::pkgformat
