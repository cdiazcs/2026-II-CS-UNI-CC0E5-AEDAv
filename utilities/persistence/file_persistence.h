/** @brief Persistencia genérica en archivo mediante los operadores de flujo del contenedor. @file file_persistence.h @ingroup persistence */

#ifndef AEDAV_FILE_PERSISTENCE_H
#define AEDAV_FILE_PERSISTENCE_H

#include "persistence_result.h"
#include "../../types.h"
#include <atomic>
#include <chrono>
#include <concepts>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>

/** @brief Guarda y carga objetos con sus operadores de flujo; reemplazo por renombrado en el mismo directorio. */
class FilePersistence {
    struct TemporaryFile {
        std::filesystem::path path;
        bool owned{};

        TemporaryFile() = default;
        TemporaryFile(const TemporaryFile&) = delete;
        TemporaryFile& operator=(const TemporaryFile&) = delete;

        ~TemporaryFile() {
            if (owned) {
                std::error_code ignored;
                std::filesystem::remove(path, ignored);
            }
        }

        PersistenceResult open(std::ofstream& output, const std::filesystem::path& destination) {
            static std::atomic<Size> sequence{};
            const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
            const std::string prefix = ".aedav-save-" + std::to_string(timestamp) + "-";
            const auto directory = destination.parent_path();
            for (Size attempt{}; attempt < 64; ++attempt) {
                path = directory / (prefix + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)));
                if (path == destination) continue;
                output.open(path, std::ios::out | std::ios::binary | std::ios::noreplace);
                if (output.is_open()) {
                    owned = true;
                    return {};
                }

                std::error_code error;
                const auto status = std::filesystem::symlink_status(path, error);
                if (!std::filesystem::exists(status))
                    return {PersistenceStatus::OpenError, error};
                output.clear(); // El nombre ya existe. Se intenta otro sin abrir el anterior.
            }
            return {PersistenceStatus::OpenError, std::make_error_code(std::errc::file_exists)};
        }
    };

    template <typename Container>
    static PersistenceResult load_object(Container& container, std::ifstream& input) {
        // La copia conserva la configuración, incluso en tipos sin constructor por defecto.
        Container staged(container);
        try {
            input >> staged;
            if (input && !input.eof()) input >> std::ws;
        } catch (const std::ios_base::failure& failure) {
            if (input.fail() && !input.bad()) return {PersistenceStatus::FormatError};
            return {PersistenceStatus::ReadError, failure.code()};
        }

        if (input.bad()) return {PersistenceStatus::ReadError};
        if (input.fail() || !input.eof()) return {PersistenceStatus::FormatError};
        input.close();
        if (input.fail()) return {PersistenceStatus::ReadError};

        container = std::move(staged);
        return {};
    }

    // Publica el temporal sin reemplazar si el llamador solicita un archivo nuevo.
    template <typename Container>
    static PersistenceResult save_object(const Container& container, const std::filesystem::path& path, bool replace) {
        if (path.filename().empty())
            return {PersistenceStatus::OpenError, std::make_error_code(std::errc::invalid_argument)};

        std::error_code error;
        const auto destination = std::filesystem::absolute(path, error);
        if (error) return {PersistenceStatus::OpenError, error};

        TemporaryFile temporary;
        std::ofstream output;
        const auto opened = temporary.open(output, destination);
        if (!opened) return opened;

        try {
            output << container;
            const bool written = !output.fail();
            output.close();
            if (!written || output.fail()) return {PersistenceStatus::WriteError};
        } catch (const std::ios_base::failure& failure) {
            return {PersistenceStatus::WriteError, failure.code()};
        }

        if (replace) std::filesystem::rename(temporary.path, destination, error);
        else std::filesystem::create_hard_link(temporary.path, destination, error);
        if (error) return {PersistenceStatus::ReplaceError, error};
        if (replace) temporary.owned = false;
        return {};
    }

public:
    /** @brief Escribe en un temporal del mismo directorio y reemplaza el destino al cerrarlo. */
    template <typename Container>
        requires requires(std::ostream& output, const Container& container) { output << container; }
    [[nodiscard]] static PersistenceResult save(const Container& container, const std::filesystem::path& path) {
        return save_object(container, path, true);
    }

    template <typename Container>
        requires requires(std::ostream& output, const Container& container) { output << container; }
    [[nodiscard]] static PersistenceResult saveNew(const Container& container, const std::filesystem::path& path) {
        return save_object(container, path, false);
    }

    /** @brief Lee un único objeto (espacios finales opcionales) y asigna al destino solo si todo el formato es válido. */
    template <typename Container>
        requires (std::is_copy_constructible_v<Container> && std::is_move_assignable_v<Container> &&
                  requires(std::istream& input, Container& container) { input >> container; })
    [[nodiscard]] static PersistenceResult load(Container& container, const std::filesystem::path& path) {
        std::error_code error;
        const auto status = std::filesystem::status(path, error);
        if (error) return {PersistenceStatus::OpenError, error};
        if (!std::filesystem::is_regular_file(status))
            return {PersistenceStatus::OpenError, std::make_error_code(
                std::filesystem::is_directory(status) ? std::errc::is_a_directory : std::errc::invalid_argument)};

        std::ifstream input(path, std::ios::binary);
        if (!input.is_open()) return {PersistenceStatus::OpenError};

        if constexpr (requires { { container.mutex() } -> std::same_as<std::recursive_mutex&>; }) {
            std::lock_guard lock(container.mutex());
            return load_object(container, input);
        } else {
            return load_object(container, input);
        }
    }
};

#endif
