/** @brief Estado y error de sistema devueltos por las operaciones de persistencia. @file persistence_result.h @ingroup persistence */

#ifndef AEDAV_PERSISTENCE_RESULT_H
#define AEDAV_PERSISTENCE_RESULT_H

#include <system_error>

/** @brief Etapa de la operación que determinó el resultado. */
enum class PersistenceStatus {
    Success,     /**< La operación terminó correctamente. */
    OpenError,   /**< Falló la apertura de la entrada o del temporal. */
    FormatError, /**< El archivo no contiene exactamente un objeto válido. */
    ReadError,   /**< Falló la lectura o el cierre de la entrada. */
    WriteError,  /**< Falló la escritura o el cierre del temporal. */
    ReplaceError /**< Falló el renombrado al destino. */
};

/** @brief Resultado de la operación y código del sistema cuando está disponible. */
struct PersistenceResult {
    PersistenceStatus status = PersistenceStatus::Success; /**< Resultado de la operación. */
    std::error_code error{}; /**< Detalle del sistema, vacío si el flujo no lo proporciona. */

    /** @brief Indica si @ref status es PersistenceStatus::Success. */
    explicit operator bool() const noexcept { return status == PersistenceStatus::Success; }
};

#endif
