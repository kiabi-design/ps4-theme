// C API for KVAG -> ATRAC9 (replaces themeaudio_jni.cpp).
#include "ps4ts_capi.h"
#include "at9.h"
#include "kvag_decoder.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr uint64_t kMaxInputBytes = 64ull * 1024ull * 1024ull;
char* dup_str(const std::string& v) {
    char* p = static_cast<char*>(std::malloc(v.size() + 1));
    if (p) std::memcpy(p, v.c_str(), v.size() + 1);
    return p;
}
std::string path_arg(const char* v) {
    if (!v || !*v) throw std::runtime_error("Ruta vacía.");
    return std::string(v);
}

std::vector<uint8_t> read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("No se pudo abrir el VAG de entrada.");
    const std::streamoff length = file.tellg();
    if (length < 14) throw std::runtime_error("El archivo es demasiado pequeño para ser KVAG.");
    if (static_cast<uint64_t>(length) > kMaxInputBytes)
        throw std::runtime_error("El VAG supera el límite de entrada de 64 MiB.");
    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    file.seekg(0, std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), length);
    if (!file) throw std::runtime_error("No se pudo leer completo el VAG de entrada.");
    return bytes;
}

void write_atomic(const std::string& path, const std::vector<uint8_t>& bytes) {
    const std::string temporary = path + ".partial";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) throw std::runtime_error("No se pudo crear el archivo ATRAC9 temporal.");
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        file.flush();
        if (!file) {
            std::remove(temporary.c_str());
            throw std::runtime_error("Falló la escritura del archivo ATRAC9.");
        }
    }
    // Android/Linux rename replaces the destination atomically on the same filesystem.
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        std::remove(temporary.c_str());
        throw std::runtime_error("No se pudo publicar el archivo ATRAC9 final.");
    }
}

std::string convert(const std::string& input_path, const std::string& output_path,
                    int bitrate_kbps, bool loop) {
    if (bitrate_kbps != 72 && bitrate_kbps != 96 && bitrate_kbps != 120 &&
        bitrate_kbps != 144)
        throw std::runtime_error("Bitrate no válido. Usa 72, 96, 120 o 144 kbps.");

    const std::vector<uint8_t> source = read_file(input_path);
    at9::Audio decoded;
    std::string error;
    if (!themeaudio::decode_kvag(source, decoded, error)) throw std::runtime_error(error);

    at9::Options options;
    options.bitrate_kbps = bitrate_kbps;
    options.loop = loop;
    options.duration_sec = 0; // Encode the complete source.
    options.normalize = false; // Keep the source level; the true-peak limiter remains enabled.
    options.fade_in = 0;
    options.fade_out = 0;
    options.true_peak_db = -2.0;

    const at9::Result encoded = at9::make_snd0(decoded, options);
    if (encoded.at9.size() < 160 || encoded.at9[0] != 'R' || encoded.at9[1] != 'I' ||
        encoded.at9[2] != 'F' || encoded.at9[3] != 'F' || encoded.at9[8] != 'W' ||
        encoded.at9[9] != 'A' || encoded.at9[10] != 'V' || encoded.at9[11] != 'E')
        throw std::runtime_error("El codificador no produjo un contenedor RIFF/WAVE ATRAC9 válido.");
    write_atomic(output_path, encoded.at9);

    const size_t frames = decoded.pcm.size() / static_cast<size_t>(decoded.channels);
    char info[256];
    std::snprintf(info, sizeof(info),
        "OK|%.3f s|%d Hz|%d canal(es)|%d kbps|%zu bytes|loop=%s",
        encoded.seconds, decoded.rate, decoded.channels, bitrate_kbps,
        encoded.at9.size(), loop ? "on" : "off");
    (void)frames;
    return info;
}
}

extern "C" char* ps4ts_convert_kvag_to_at9(const char* input_path, const char* output_path,
                                           int bitrate_kbps, int loop) {
    try {
        return dup_str(convert(path_arg(input_path), path_arg(output_path), bitrate_kbps, loop != 0));
    } catch (const std::exception& e) {
        return dup_str(std::string("ERROR|") + e.what());
    } catch (...) {
        return dup_str("ERROR|Error nativo desconocido al convertir el audio.");
    }
}
