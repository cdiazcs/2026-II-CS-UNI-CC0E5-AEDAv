/** @brief Heurísticas enteras admisibles para A*: cero, euclidiana y Manhattan. @file astar_heuristics.h @ingroup graphs */

#ifndef AEDAV_ASTAR_HEURISTICS_H
#define AEDAV_ASTAR_HEURISTICS_H

#include "../types.h"
#include <concepts>
#include <functional>
#include <utility>

/** @brief Política h=0, que reduce A* a búsqueda de coste uniforme. */
struct ZeroHeuristic {
    template <typename Graph>
    typename Graph::Weight operator()(const Graph&, const typename Graph::Id&,
                                      const typename Graph::Id&) const {
        return typename Graph::Weight{};
    }
};

/** @brief Distancia 2D entera (raíz por defecto, admisible); Projection(graph, id) da coordenadas Weight. */
template <typename Projection>
struct EuclideanHeuristic {
    [[no_unique_address]] Projection projection;

    template <typename Graph>
        requires (std::integral<typename Graph::Weight> && !std::same_as<typename Graph::Weight, bool>)
    typename Graph::Weight operator()(const Graph& graph, const typename Graph::Id& from,
                                      const typename Graph::Id& to) const {
        using Cost = typename Graph::Weight;
        const auto [x, y] = std::invoke(projection, graph, from);
        const auto [targetX, targetY] = std::invoke(projection, graph, to);
        static_assert(std::same_as<decltype(x), const Cost> &&
                      std::same_as<decltype(y), const Cost> &&
                      std::same_as<decltype(targetX), const Cost> &&
                      std::same_as<decltype(targetY), const Cost>);
        const Cost dx = x - targetX, dy = y - targetY;
        return floor_sqrt(dx * dx + dy * dy);
    }

    /** @brief Raíz cuadrada entera por defecto (Newton), nunca sobreestima. */
    template <typename Cost>
    static Cost floor_sqrt(Cost value) {
        if (value < 2) return value;
        Cost root = value, next = (root + 1) / 2;
        while (next < root) {
            root = next;
            next = (root + value / root) / 2;
        }
        return root;
    }
};

/** @brief Distancia L1 2D con coordenadas enteras del tipo Weight. */
template <typename Projection>
struct ManhattanHeuristic {
    [[no_unique_address]] Projection projection;

    template <typename Graph>
        requires (std::integral<typename Graph::Weight> && !std::same_as<typename Graph::Weight, bool>)
    typename Graph::Weight operator()(const Graph& graph, const typename Graph::Id& from,
                                      const typename Graph::Id& to) const {
        using Cost = typename Graph::Weight;
        const auto [x, y] = std::invoke(projection, graph, from);
        const auto [targetX, targetY] = std::invoke(projection, graph, to);
        static_assert(std::same_as<decltype(x), const Cost> &&
                      std::same_as<decltype(y), const Cost> &&
                      std::same_as<decltype(targetX), const Cost> &&
                      std::same_as<decltype(targetY), const Cost>);
        const Cost dx = x - targetX, dy = y - targetY;
        return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    }
};

#endif
