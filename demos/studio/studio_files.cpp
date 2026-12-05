#include "studio_persistence.h"
#include <chrono>
#include <fstream>

namespace aedav::studio {

SessionFiles::~SessionFiles() {
    if (directory.empty()) return;
    std::error_code ignored;
    fs::remove_all(directory, ignored);
}

fs::path SessionFiles::file(std::string_view name) {
    if (directory.empty()) {
        const auto root = fs::temp_directory_path();
        const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
        for (Size i{}; i < 128; ++i) {
            const auto candidate = root / ("aedav-studio-" + std::to_string(time) + "-" + std::to_string(i));
            if (fs::create_directory(candidate)) {
                directory = candidate;
                break;
            }
        }
        if (directory.empty()) throw std::runtime_error("No se pudo reservar un directorio temporal");
    }
    return directory / name;
}

std::string statusText(PersistenceResult result) {
    switch (result.status) {
        case PersistenceStatus::Success: return "OK";
        case PersistenceStatus::OpenError: return "error de apertura";
        case PersistenceStatus::FormatError: return "formato rechazado";
        case PersistenceStatus::ReadError: return "error de lectura";
        case PersistenceStatus::WriteError: return "error de escritura";
        case PersistenceStatus::ReplaceError:
            return result.error == std::errc::file_exists ? "el archivo ya existe" : "error al publicar";
    }
    return {};
}

std::string fileFragment(const fs::path& path, Size limit) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) throw std::ios_base::failure("Archivo regular no disponible");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::ios_base::failure("Archivo no legible");
    std::string bytes(limit, '\0');
    input.read(bytes.data(), as<std::streamsize>(limit));
    if (input.bad()) throw std::ios_base::failure("Error al leer el archivo");
    bytes.resize(as<Size>(input.gcount()));
    return bytes;
}

std::string escapedBytes(std::string_view raw) {
    std::string text;
    constexpr std::string_view hex = "0123456789ABCDEF";
    for (const auto glyph : raw) {
        const auto byte = as<Byte>(glyph);
        if (byte >= 32 && byte <= 126) text += glyph;
        else { text += "\\x"; text += hex[byte >> 4]; text += hex[byte & 15]; }
    }
    return text;
}

Lines inspectFile(const fs::path& path) {
    if (path.empty()) return {"Seleccione o genere un archivo."};
    Lines lines;
    lines.push_back("Ruta: " + escapedBytes(path.string()));
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        lines.push_back("Archivo regular no disponible.");
        return lines;
    }
    const auto size = fs::file_size(path, error);
    lines.push_back(error ? "Tamaño no disponible" : "Disponible · " + std::to_string(size) + " bytes");
    constexpr Size limit = 768;
    std::string bytes;
    try {
        bytes = fileFragment(path, limit + 1);
    } catch (const std::ios_base::failure&) {
        lines.push_back("Contenido no legible.");
        return lines;
    }
    std::istringstream input(bytes.substr(0, limit));
    for (std::string line; std::getline(input, line);) lines.push_back(escapedBytes(line));
    if (bytes.empty()) lines.push_back("(vacío)");
    if (bytes.size() > limit) lines.push_back("Vista limitada a " + std::to_string(limit) + " bytes.");
    return lines;
}

void writeFixture(const fs::path& path, std::string_view data) {
    std::ofstream output(path, std::ios::binary);
    output << data;
    output.close();
    if (!output) throw std::ios_base::failure("No se pudo generar un archivo de prueba");
}

}
