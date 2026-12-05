/** @brief Resultado de A*: estado, ruta, costo y estadísticas de la búsqueda. @file astar_result.h @ingroup graphs */

#ifndef AEDAV_ASTAR_RESULT_H
#define AEDAV_ASTAR_RESULT_H

#include "../containers/vector.h"
#include <optional>

enum class AStarStatus {
    Success,
    Unreachable,
    InvalidOrigin,
    InvalidDestination,
    InvalidHeuristic,
    CostOverflow
};

/** @brief Los descartes obsoletos y la meta no cuentan como expansiones. */
struct AStarStatistics {
    Size expanded{};
    Size popped{};
    Size stale{};
    Size discovered{}, examined{}, relaxed{}, inserted{}, peak{};
    bool operator==(const AStarStatistics&) const = default;
};

/** @brief Resultado propietario, utilizable tras modificar o destruir el grafo. */
template <typename Id, typename Cost>
struct AStarResult {
    AStarStatus status{AStarStatus::Unreachable};
    BaseVector<VectorAscTraits<Id>> path;
    std::optional<Cost> cost;
    AStarStatistics statistics;

    [[nodiscard]] bool found() const noexcept { return status == AStarStatus::Success; }
};

#endif
