/** @brief Búsqueda A* con heurística intercambiable sobre una captura del grafo. @file astar.h @ingroup graphs */

#ifndef AEDAV_ASTAR_H
#define AEDAV_ASTAR_H

#include "astar_heuristics.h"
#include "astar_trace.h"
#include "../containers/graphs/graph.h"
#include "../containers/trees/heap.h"
#include <limits>
#include <stdexcept>

namespace astar_detail {
template <typename Cost>
concept NumericCost = std::integral<Cost> && !std::same_as<Cost, bool>;

template <NumericCost Cost>
bool valid_estimate(Cost value) {
    return value >= Cost{};
}

// Ambas entradas son no negativas; devuelve nullopt si la suma desborda.
template <NumericCost Cost>
std::optional<Cost> add(Cost a, Cost b) {
    if (b > std::numeric_limits<Cost>::max() - a) return std::nullopt;
    return a + b;
}

template <typename Key, typename Cost>
struct Entry {
    Key key;
    Cost g{};
    Cost f{};

    bool operator<(const Entry& other) const {
        if (f != other.f) return f < other.f;
        return g > other.g;
    }
};

template <typename Key, typename Cost>
struct Record {
    Cost g{};
    std::optional<Key> predecessor;
    Cost incoming{};
    bool expanded{};
};
}

/** @brief Búsqueda de coste mínimo con heurística intercambiable y reaperturas. */
class AStarSearch {
    template <typename Key, typename Cost, typename Records, typename Result>
    static void reconstruct(const Key& origin, const Key& target, const Records& records,
                            Size vertices, Result& result) {
        struct Step {
            Key key;
            Cost incoming{};
        };
        BaseVector<VectorAscTraits<Step>> reversed;
        auto cursor = target;
        for (;;) {
            if (reversed.size() == vertices) throw std::logic_error("A*: ciclo de predecesores");
            const auto* record = records.lookup(cursor);
            if (!record) throw std::logic_error("A*: predecesor inexistente");
            reversed.push_back({cursor, record->incoming});
            if ((cursor <=> origin) == 0) break;
            if (!record->predecessor) throw std::logic_error("A*: ruta incompleta");
            cursor = *record->predecessor;
        }

        Cost total{};
        result.path.reserve(reversed.size());
        for (Index i = reversed.size(); i > 0; --i) {
            const auto& step = reversed[i - 1].value();
            const auto next = astar_detail::add(total, step.incoming);
            if (!next) throw std::logic_error("A*: coste de predecesores incoherente");
            total = *next;
            result.path.push_back(*step.key.id);
        }
        result.status = AStarStatus::Success;
        result.cost = total;
    }

public:
    /** @brief Ruta óptima sobre una captura del grafo; h admisible y no negativa, desborde -> CostOverflow. */
    template <typename Traits, typename Heuristic = ZeroHeuristic>
        requires astar_detail::NumericCost<typename Traits::Weight> &&
                 std::invocable<Heuristic&, const Graph<Traits>&,
                                const typename Traits::Identifier&, const typename Traits::Identifier&> &&
                 std::same_as<std::invoke_result_t<Heuristic&, const Graph<Traits>&,
                                  const typename Traits::Identifier&, const typename Traits::Identifier&>,
                              typename Traits::Weight>
    [[nodiscard]] static auto search(const Graph<Traits>& graph, const typename Traits::Identifier& origin,
                                     const typename Traits::Identifier& destination, Heuristic heuristic = {}) {
        return searchSnapshot(graph.snapshot(), origin, destination, std::move(heuristic));
    }

    // El llamador mantiene esta captura estable durante toda la búsqueda.
    template <typename Traits, typename Heuristic = ZeroHeuristic, typename Observer = NoAStarObserver>
    [[nodiscard]] static auto searchSnapshot(const Graph<Traits>& snapshot, const typename Traits::Identifier& origin,
                                             const typename Traits::Identifier& destination, Heuristic heuristic = {},
                                             Observer&& observer = {}) {
        using Id = typename Traits::Identifier;
        using Cost = typename Traits::Weight;
        using Key = graph_detail::Key<Traits>;
        using Entry = astar_detail::Entry<Key, Cost>;
        using Record = astar_detail::Record<Key, Cost>;
        AStarResult<Id, Cost> result;
        using Event = AStarEvent<Id, Cost>;
        using Kind = AStarEventKind;
        constexpr bool tracing = !std::same_as<std::remove_cvref_t<Observer>, NoAStarObserver>;
        const auto emit = [&]<typename Make>(Make make) {
            if constexpr (tracing) std::invoke(observer, make());
        };
        const auto finish = [&]() {
            if (!result.found()) emit([&] { return Event{.kind = Kind::Failed, .status = result.status}; });
            emit([&] { return Event{.kind = Kind::Completed, .g = result.cost, .status = result.status}; });
            return std::move(result);
        };
        emit([&] { return Event{.kind = Kind::Started, .vertex = origin, .neighbor = destination, .heap = 0}; });

        const typename Traits::IdentifierOrder order{};
        const Id* startId{};
        const Id* targetId{};
        for (const auto& vertex : snapshot) {
            const auto& id = vertex.id();
            if (!order(id, origin) && !order(origin, id)) startId = &id;
            if (!order(id, destination) && !order(destination, id)) targetId = &id;
            if (startId && targetId) break;
        }
        if (!startId || !targetId) {
            result.status = startId ? AStarStatus::InvalidDestination : AStarStatus::InvalidOrigin;
            return finish();
        }

        if (std::invoke(heuristic, snapshot, *targetId, *targetId) != Cost{}) {
            result.status = AStarStatus::InvalidHeuristic;
            return finish();
        }
        if (startId == targetId) {
            result.path.push_back(*startId);
            result.status = AStarStatus::Success;
            result.cost = Cost{};
            emit([&] { return Event{.kind = Kind::Goal, .vertex = *startId, .g = Cost{}, .h = Cost{}, .f = Cost{}, .heap = 0}; });
            emit([&] { return Event{.kind = Kind::Path, .vertex = *startId, .g = result.cost}; });
            return finish();
        }
        const Cost estimate = std::invoke(heuristic, snapshot, *startId, *targetId);
        if (!astar_detail::valid_estimate(estimate)) {
            result.status = AStarStatus::InvalidHeuristic;
            return finish();
        }

        const auto start = Key::make(*startId);
        const auto target = Key::make(*targetId);
        HashTable<HashTableTraits<Key, Record>> records;
        Heap<HeapAscTraits<Entry>> frontier;
        records[start] = Record{};
        frontier.push({start, Cost{}, estimate}, 0);
        result.statistics.discovered = result.statistics.inserted = result.statistics.peak = 1;
        Size heapSize = 1;
        emit([&] { return Event{.kind = Kind::Discovered, .vertex = *startId, .g = Cost{},
                                 .h = estimate, .f = estimate, .heap = heapSize}; });
        bool overflow{};

        while (heapSize != 0) {
            const auto node = frontier.pop();
            const auto& current = node.value();
            --heapSize;
            ++result.statistics.popped;
            emit([&] { return Event{.kind = Kind::Popped, .vertex = *current.key.id, .g = current.g,
                                     .h = Cost(current.f - current.g), .f = current.f, .heap = heapSize}; });
            if (records.lookup(current.key)->g != current.g) {
                ++result.statistics.stale;
                emit([&] { return Event{.kind = Kind::Stale, .vertex = *current.key.id,
                    .oldG = current.g, .g = records.lookup(current.key)->g, .heap = heapSize}; });
                continue;
            }
            if ((current.key <=> target) == 0) {
                emit([&] { return Event{.kind = Kind::Goal, .vertex = *current.key.id,
                                           .g = current.g, .h = Cost{}, .f = current.f, .heap = heapSize}; });
                reconstruct<Key, Cost>(start, target, records, snapshot.vertexCount(), result);
                emit([&] { return Event{.kind = Kind::Path, .vertex = *current.key.id, .g = result.cost}; });
                return finish();
            }

            ++result.statistics.expanded;
            if constexpr (tracing) records[current.key].expanded = true;
            emit([&] { return Event{.kind = Kind::Expanded, .vertex = *current.key.id, .g = current.g,
                                     .h = Cost(current.f - current.g), .f = current.f, .heap = heapSize}; });
            const auto edges = snapshot.neighbors(*current.key.id);
            for (Index i{}; i < edges.size(); ++i) {
                const auto& edge = edges[i].value();
                const auto key = Key::make(edge.destination);
                const auto* previous = records.lookup(key);
                const auto tentative = astar_detail::add(current.g, edge.weight);
                ++result.statistics.examined;
                const auto decision = [&](Kind kind, std::string_view reason, std::optional<Cost> h = {},
                                          std::optional<Cost> f = {}) {
                    emit([&] { return Event{.kind = kind, .vertex = *current.key.id, .neighbor = edge.destination,
                        .predecessor = *current.key.id, .weight = edge.weight,
                        .oldG = previous ? std::optional<Cost>(previous->g) : std::nullopt,
                        .g = tentative, .h = h, .f = f, .heap = heapSize, .reason = std::string(reason)}; });
                };
                decision(Kind::Examined, {});
                if (!tentative) {
                    decision(Kind::Rejected, "g fuera del rango");
                    if (!previous) overflow = true;
                    continue;
                }
                if (previous && !(*tentative < previous->g)) {
                    decision(Kind::Rejected, "No mejora el coste");
                    continue;
                }

                const Cost h = (key <=> target) == 0 ? Cost{} :
                    std::invoke(heuristic, snapshot, edge.destination, *targetId);
                if (!astar_detail::valid_estimate(h)) {
                    decision(Kind::Rejected, "Heurística negativa", h);
                    result.status = AStarStatus::InvalidHeuristic;
                    return finish();
                }
                const auto priority = astar_detail::add(*tentative, h);
                if (!priority) {
                    decision(Kind::Rejected, "f fuera del rango", h);
                    overflow = true;
                    continue;
                }
                const auto prior = previous ? std::optional<Cost>(previous->g) : std::nullopt;
                const bool reopening = tracing && previous && previous->expanded;
                if (!previous) ++result.statistics.discovered;
                records[key] = {*tentative, current.key, edge.weight};
                frontier.push({key, *tentative, *priority}, 0);
                ++heapSize;
                ++result.statistics.inserted;
                ++result.statistics.relaxed;
                result.statistics.peak = std::max(result.statistics.peak, heapSize);
                const auto accepted = [&](Kind kind) {
                    emit([&] { return Event{.kind = kind, .vertex = *current.key.id, .neighbor = edge.destination,
                        .predecessor = *current.key.id, .weight = edge.weight, .oldG = prior,
                        .g = tentative, .h = h, .f = priority, .heap = heapSize}; });
                };
                accepted(Kind::Relaxed);
                if (!prior) accepted(Kind::Discovered);
                if (reopening) accepted(Kind::Reopened);
            }
        }
        if (overflow) result.status = AStarStatus::CostOverflow;
        return finish();
    }
};

#endif
