// C API for PKG import.
#include "ps4ts_capi.h"
#include "pkg_import.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace {
char* dup_str(const std::string& v) {
    char* p = static_cast<char*>(std::malloc(v.size() + 1));
    if (p) std::memcpy(p, v.c_str(), v.size() + 1);
    return p;
}
std::string clean(std::string v) {  // keep the "|"-separated protocol intact
    for (auto& c : v) if (c == '|' || c == '\n' || c == '\r') c = ' ';
    return v;
}
}

extern "C" char* ps4ts_import_pkg(const char* pkg_path, const char* dest_dir, const char* passcode) {
    try {
        if (!pkg_path || !*pkg_path || !dest_dir || !*dest_dir) return dup_str("ERROR|Ruta vacía.");
        const std::string pass = (passcode && *passcode) ? std::string(passcode) : std::string(32, '0');
        const auto s = themepkg::import_pkg::import_theme_pkg(pkg_path, dest_dir, pass);
        return dup_str("OK|files=" + std::to_string(s.files) + "|bytes=" + std::to_string(s.bytes) +
                       "|themexml=" + (s.has_theme_xml ? "1" : "0") +
                       "|title=" + clean(s.title) + "|titleId=" + clean(s.title_id) +
                       "|contentId=" + clean(s.content_id));
    } catch (const std::exception& e) {
        return dup_str(std::string("ERROR|") + e.what());
    } catch (...) {
        return dup_str("ERROR|Fallo inesperado al importar el PKG.");
    }
}
