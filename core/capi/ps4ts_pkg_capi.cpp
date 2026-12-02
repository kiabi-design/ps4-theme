// C API for the PKG engine (replaces pkg_engine_jni.cpp).
#include "ps4ts_capi.h"
#include "pkg_engine_core.h"
#include "pkg_real_theme_project_pipeline.h"
#include <cstdlib>
#include <cstring>
#include <string>
#include <cstdint>
#include <vector>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace {
char* dup_str(const std::string& v) {
    char* p = static_cast<char*>(std::malloc(v.size() + 1));
    if (!p) return nullptr;
    std::memcpy(p, v.c_str(), v.size() + 1);
    return p;
}
std::string S(const char* p) { return p ? std::string(p) : std::string(); }

bool write_pkg_without_overwrite(const std::string& output_path,
                                 const std::vector<std::uint8_t>& bytes,
                                 std::string* error) {
    namespace fs = std::filesystem;
    if (output_path.empty() || bytes.empty()) {
        if (error) *error = "La ruta de salida o el PKG generado está vacío.";
        return false;
    }
    const fs::path output(output_path);
    const fs::path parent = output.parent_path();
    std::error_code ec;
    if (parent.empty() || !fs::is_directory(parent, ec) || ec) {
        if (error) *error = "La carpeta de salida del PKG no existe o no es accesible.";
        return false;
    }
    const auto output_status = fs::symlink_status(output, ec);
    if (!ec && fs::exists(output_status)) {
        if (error) *error = "El archivo de salida ya existe; cambia el nombre para evitar sobrescribirlo.";
        return false;
    }
    ec.clear();
    const fs::path temporary(output_path + ".q27.partial");
    const auto temp_status = fs::symlink_status(temporary, ec);
    if (!ec && fs::exists(temp_status)) {
        if (error) *error = "Existe un archivo temporal anterior; revísalo antes de continuar.";
        return false;
    }
    ec.clear();
    std::ofstream stream(temporary, std::ios::binary | std::ios::out | std::ios::trunc);
    if (!stream) {
        if (error) *error = "No se pudo crear el archivo temporal del PKG.";
        return false;
    }
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    stream.flush();
    if (!stream.good()) {
        stream.close();
        fs::remove(temporary, ec);
        if (error) *error = "Falló la escritura completa del PKG; se eliminó el temporal.";
        return false;
    }
    stream.close();
    ec.clear();
    const auto written = fs::file_size(temporary, ec);
    if (ec || written != bytes.size()) {
        fs::remove(temporary, ec);
        if (error) *error = "El tamaño escrito no coincide con el PKG generado.";
        return false;
    }
    ec.clear();
    fs::rename(temporary, output, ec);
    if (ec) {
        fs::remove(temporary, ec);
        if (error) *error = "No se pudo publicar el PKG final de forma atómica.";
        return false;
    }
    return true;
}
}

extern "C" {

void ps4ts_free(char* s) { std::free(s); }
int ps4ts_pkg_engine_version(void) { return static_cast<int>(themepkg::kEngineVersion); }

char* ps4ts_generate_param_sfo(const char* theme_root, const char* title, const char* title_id,
                               const char* content_id, const char* provider) {
    try {
        const std::string root = S(theme_root), t = S(title), tid = S(title_id),
                          cid = S(content_id), creator = S(provider);
        if (root.empty() || t.empty() || tid.empty() || cid.empty() || creator.empty())
            return dup_str("ERROR|Faltan datos para generar PARAM.SFO.");
        return dup_str(themepkg::generate_theme_param_sfo(root, t, tid, cid, creator));
    } catch (...) { return dup_str("ERROR|Fallo inesperado al generar PARAM.SFO."); }
}

char* ps4ts_generate_gp4(const char* theme_root, const char* gp4_output, const char* content_id) {
    try {
        const std::string root = S(theme_root), out = S(gp4_output), cid = S(content_id);
        if (root.empty() || out.empty() || cid.empty()) return dup_str("ERROR|Ruta o Content ID vacío.");
        return dup_str(themepkg::generate_theme_gp4(root, out, cid));
    } catch (...) { return dup_str("ERROR|Fallo inesperado al generar GP4."); }
}

char* ps4ts_build_inner_pfs(const char* theme_root, const char* pfs_output) {
    try {
        const std::string root = S(theme_root), out = S(pfs_output);
        if (root.empty() || out.empty()) return dup_str("ERROR|Falta la ruta del proyecto o del PFS de salida.");
        return dup_str(themepkg::build_theme_inner_pfs(root, out));
    } catch (...) { return dup_str("ERROR|Fallo inesperado al generar el PFS interno."); }
}

char* ps4ts_build_outer_pfs(const char* theme_root, const char* pfs_output, const char* content_id) {
    try {
        const std::string root = S(theme_root), out = S(pfs_output), cid = S(content_id);
        if (root.empty() || out.empty() || cid.empty())
            return dup_str("ERROR|Falta la ruta del proyecto, la salida o el Content ID.");
        return dup_str(themepkg::build_theme_outer_pfs(root, out, cid));
    } catch (...) { return dup_str("ERROR|Fallo inesperado al generar el PFS externo."); }
}

char* ps4ts_build_pkg_candidate(const char* theme_root, const char* outer_pfs_path,
                                const char* output_pkg_path, const char* content_id) {
    try {
        const std::string root = S(theme_root), outer = S(outer_pfs_path),
                          output = S(output_pkg_path), cid = S(content_id);
        if (root.empty() || outer.empty() || output.empty() || cid.empty())
            return dup_str("ERROR|Faltan rutas o Content ID para generar el PKG.");
        themepkg::special::RealThemeProjectBuildOptions options;
        options.theme_root = root;
        options.outer_pfs_path = outer;
        options.content_id = cid;
        options.passcode = std::string(32, '0');
        // Empty entitlement key selects the documented deterministic debug/fPKG profile.
        std::vector<std::uint8_t> candidate;
        const auto report = themepkg::special::build_finalize_verify_real_theme_project_pkg(
            options, candidate);
        if (!report.success || candidate.empty())
            return dup_str("ERROR|" + (report.error.empty() ?
                std::string("El pipeline no produjo un candidato PKG.") : report.error));

        std::string write_error;
        if (!write_pkg_without_overwrite(output, candidate, &write_error))
            return dup_str("ERROR|" + write_error);

        std::string result = "OK|DEBUG_CANDIDATE|BYTES=" + std::to_string(candidate.size()) +
            "|PFS_OFFSET=" + std::to_string(report.pfs_offset) +
            "|PFS_BYTES=" + std::to_string(report.pfs_bytes) +
            "|DIGEST_PASS=" + std::to_string(report.pipeline.digest_checks_passed) +
            "|DIGEST_FAIL=" + std::to_string(report.pipeline.digest_checks_failed) +
            "|DIGEST_SKIP=" + std::to_string(report.pipeline.digest_checks_skipped) +
            "|HEADER_REPRODUCED=" +
                (report.pipeline.header_signature_verification_passed ? "YES" : "NO") +
            "|OUTPUT=" + output;
        return dup_str(result);
    } catch (const std::exception& e) {
        return dup_str(std::string("ERROR|") + e.what());
    } catch (...) { return dup_str("ERROR|Fallo inesperado al generar el candidato PKG."); }
}

}  // extern "C"
