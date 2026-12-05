#include "../algorithms/astar.h"
#include <array>
#include <chrono>
#include <iostream>
#include <random>

namespace {
using Net = Graph<GraphTraits<TX, TX, TXX>>;
using Status = AStarStatus;
Size checks{}, failures{};

void check(bool ok, const Char* label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

bool valid_route(const auto& graph, const auto& result, const auto& origin, const auto& destination) {
    if (!result.found() || result.path.empty() || !result.cost ||
        result.path[0].value() != origin || result.path.back().value() != destination) return false;
    typename std::remove_cvref_t<decltype(graph)>::Weight cost{};
    for (Index i{1}; i < result.path.size(); ++i) {
        const auto neighbors = graph.neighbors(result.path[i - 1].value());
        bool found{};
        for (Index j{}; j < neighbors.size(); ++j) {
            const auto& edge = neighbors[j].value();
            if (edge.destination == result.path[i].value()) {
                cost += edge.weight;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return cost == *result.cost && result.statistics.popped ==
           result.statistics.expanded + result.statistics.stale + (origin != destination);
}

void basic() {
    Net graph(GraphDirection::Directed);
    check(AStarSearch::search(graph, 1, 2).status == Status::InvalidOrigin, "vacío");
    graph.addVertex(1);
    check(AStarSearch::search(graph, 1, 2).status == Status::InvalidDestination, "meta ausente");
    graph.addVertex(2);
    check(AStarSearch::search(graph, 8, 2).status == Status::InvalidOrigin, "origen ausente");
    const auto trivial = AStarSearch::search(graph, 1, 1);
    check(valid_route(graph, trivial, 1, 1) && trivial.path.size() == 1, "misma meta y coste cero");
    const auto disconnected = AStarSearch::search(graph, 1, 2);
    check(disconnected.status == Status::Unreachable && !disconnected.cost && disconnected.path.empty(),
          "inaccesible sin coste");
    graph.addEdge(1, 2, 0);
    const auto route = AStarSearch::search(graph, 1, 2);
    check(valid_route(graph, route, 1, 2) && route.cost == 0 && route.path.size() == 2, "arista de peso cero");
    check(AStarSearch::search(graph, 2, 1).status == Status::Unreachable, "dirección");
    graph.clear();
    check(route.path[1].value() == 2 && route.cost == 0, "resultado independiente");
}

void frontier() {
    Net graph(GraphDirection::Directed);
    for (TX id{}; id < 4; ++id) graph.addVertex(id);
    graph.addEdge(0, 1, 9);
    graph.addEdge(0, 2, 1);
    graph.addEdge(2, 1, 1);
    graph.addEdge(1, 3, 8);
    graph.addEdge(0, 3, 25);
    graph.addEdge(1, 0, 0);
    const auto improved = AStarSearch::search(graph, 0, 3);
    check(valid_route(graph, improved, 0, 3) && improved.cost == 10 && improved.statistics.stale == 1,
          "mejora estricta y entrada obsoleta");

    graph.removeEdge(0, 1);
    graph.addEdge(0, 1, 4);
    graph.removeEdge(1, 3);
    graph.addEdge(1, 3, 5);
    const auto inconsistent = [](const Net&, TX id, TX) -> TXX { return id == 2 ? 6 : 0; };
    const auto reopened = AStarSearch::search(graph, 0, 3, inconsistent);
    check(valid_route(graph, reopened, 0, 3) && reopened.cost == 7 && reopened.statistics.expanded == 4,
          "heurística admisible inconsistente reabre el vértice 1");
    // Una sobreestimación puede producir una ruta válida que no es óptima.
    const auto inadmissible = [](const Net&, TX id, TX) -> TXX { return id == 2 ? 50 : 0; };
    const auto suboptimal = AStarSearch::search(graph, 0, 3, inadmissible);
    check(valid_route(graph, suboptimal, 0, 3) && suboptimal.cost == 9, "límite de optimalidad");

    graph.addEdge(2, 3, 6);
    const auto tied = AStarSearch::search(graph, 0, 3);
    check(valid_route(graph, tied, 0, 3) && tied.cost == 7, "varias rutas óptimas");
    check(AStarSearch::search(graph, 0, 3, [](const Net&, TX id, TX goal) -> TXX {
          return id == goal ? 0 : -1;
    }).status == Status::InvalidHeuristic, "h negativa");
    check(AStarSearch::search(graph, 0, 3, [](const Net&, TX, TX) -> TXX { return 1; }).status ==
          Status::InvalidHeuristic, "h(meta) distinta de cero");
    bool thrown{};
    try {
        const auto ignored = AStarSearch::search(graph, 0, 3, [](const Net&, TX, TX) -> TXX {
            throw std::runtime_error("fallo instrumentado");
        });
        check(!ignored.found(), "ruta con heurística que lanza");
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    check(thrown && graph.edgeCount() == 7 && graph.containsEdge(2, 3), "excepción y grafo intacto");
}

void numerical() {
    const auto maximum = std::numeric_limits<TXX>::max();
    Net graph(GraphDirection::Directed);
    for (TX i{}; i < 4; ++i) graph.addVertex(i);
    graph.addEdge(0, 1, maximum - 1);
    graph.addEdge(1, 2, 1);
    graph.addEdge(2, 3, 1);
    const auto atLimit = AStarSearch::search(graph, 0, 2);
    check(atLimit.cost == maximum && valid_route(graph, atLimit, 0, 2), "máximo entero exacto");
    check(AStarSearch::search(graph, 0, 3).status == Status::CostOverflow, "desbordamiento g entero");
    check(AStarSearch::search(graph, 0, 3, [](const Net&, TX id, TX) -> TXX {
        return id == 1 ? 2 : 0;
    }).status == Status::CostOverflow, "desbordamiento f entero");
    graph.removeEdge(1, 2);
    graph.addEdge(1, 2, 2);
    graph.addEdge(0, 3, maximum);
    check(AStarSearch::search(graph, 0, 3).cost == maximum, "una rama desbordada no invalida otra");

    Net cycle;
    for (TX i{}; i < 3; ++i) cycle.addVertex(i);
    cycle.addEdge(0, 1, maximum);
    check(AStarSearch::search(cycle, 0, 2).status == Status::Unreachable,
          "un ciclo desbordado dominado no impide determinar inaccesibilidad");

    Net chain(GraphDirection::Directed);
    for (TX i{}; i < 3; ++i) chain.addVertex(i);
    chain.addEdge(0, 1, maximum);
    chain.addEdge(1, 2, maximum);
    check(AStarSearch::search(chain, 0, 2).status == Status::CostOverflow, "suma entera desbordada");
    Net small(GraphDirection::Directed);
    for (TX i{}; i < 3; ++i) small.addVertex(i);
    small.addEdge(0, 1, 1);
    small.addEdge(1, 2, 1);
    check(AStarSearch::search(small, 0, 2, [=](const auto&, TX id, TX) {
        return id == 1 ? maximum : TXX{};
    }).status == Status::CostOverflow, "prioridad entera desbordada");
    check(AStarSearch::search(small, 0, 2, [](const auto&, TX id, TX) {
        return id == 1 ? TXX{-1} : TXX{};
    }).status == Status::InvalidHeuristic, "h negativa");
}

struct FoldOrder {
    static Char fold(Char value) { return value >= 'A' && value <= 'Z' ? value - 'A' + 'a' : value; }
    bool operator()(const std::string& a, const std::string& b) const {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                           [](Char x, Char y) { return fold(x) < fold(y); });
    }
};
struct ConstantHash { Size operator()(const std::string&) const { return 0; } };

struct UncopyableAtSearch {
    inline static bool fail{};
    UncopyableAtSearch() = default;
    UncopyableAtSearch(const UncopyableAtSearch&) {
        if (fail) throw std::runtime_error("copia de payload");
    }
};

void identifiers() {
    Graph<GraphTraits<std::string, TX, TXX, ConstantHash, FoldOrder>> text;
    text.addVertex("Uno", 1);
    text.addVertex("Dos", 2);
    text.addEdge("uNO", "doS", 8);
    const auto route = AStarSearch::search(text, "UNO", "dOS");
    check(valid_route(text, route, std::string("Uno"), std::string("Dos")) && route.cost == 8,
          "identidad personalizada y grafos no dirigidos");
    check(AStarSearch::search(text, "DOS", "dos").path.size() == 1, "equivalencia de origen y meta");

    Graph<GraphTraits<TX, UncopyableAtSearch, TX>> graph;
    graph.addVertex(1);
    UncopyableAtSearch::fail = true;
    bool threw{};
    try {
        const auto unused = AStarSearch::search(graph, 1, 1);
        check(unused.found(), "fallo de copia esperado");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    UncopyableAtSearch::fail = false;
    check(threw && graph.containsVertex(1) && graph.vertexCount() == 1, "fallo al copiar snapshot");
}

template <Size Count>
auto dijkstra(const std::optional<TXX> (&edges)[Count][Count], Index origin) {
    std::array<std::optional<TXX>, Count> costs{};
    std::array<bool, Count> visited{};
    costs[origin] = 0;
    // Busca el siguiente mínimo por escaneo para independizar la referencia del Heap.
    for (Size pass{}; pass < Count; ++pass) {
        Index best = Count;
        for (Index i{}; i < Count; ++i)
            if (!visited[i] && costs[i] && (best == Count || costs[i] < costs[best])) best = i;
        if (best == Count) break;
        visited[best] = true;
        for (Index j{}; j < Count; ++j) {
            if (!edges[best][j] || visited[j]) continue;
            const auto candidate = *costs[best] + *edges[best][j];
            if (!costs[j] || candidate < *costs[j]) costs[j] = candidate;
        }
    }
    return costs;
}

void oracle() {
    constexpr TX count = 10;
    std::mt19937 rng(169);
    for (const auto direction : {GraphDirection::Directed, GraphDirection::Undirected}) {
        for (TX sample{}; sample < 10; ++sample) {
            std::optional<TXX> distances[count][count]{};
            Net graph(direction);
            for (TX i{}; i < count; ++i) {
                graph.addVertex(i);
                distances[i][i] = 0;
            }
            for (TX i{}; i < count; ++i) {
                const TX start = direction == GraphDirection::Undirected ? i + 1 : 0;
                for (TX j = start; j < count; ++j) {
                    if (i == j || rng() % 5 != 0) continue;
                    const TXX weight = rng() % 13;
                    graph.addEdge(i, j, weight);
                    distances[i][j] = weight;
                    if (direction == GraphDirection::Undirected) distances[j][i] = weight;
                }
            }
            std::array<std::array<std::optional<TXX>, count>, count> reference;
            for (Index i{}; i < count; ++i) reference[i] = dijkstra(distances, i);

            for (TX k{}; k < count; ++k)
                for (TX i{}; i < count; ++i)
                    for (TX j{}; j < count; ++j)
                        if (distances[i][k] && distances[k][j]) {
                            const TXX candidate = *distances[i][k] + *distances[k][j];
                            if (!distances[i][j] || candidate < *distances[i][j]) distances[i][j] = candidate;
                        }

            for (TX i{}; i < count; ++i) {
                for (TX j{}; j < count; ++j) {
                    const auto result = AStarSearch::search(graph, i, j);
                    check(result.cost == distances[i][j] &&
                          (distances[i][j] ? valid_route(graph, result, i, j) : result.status == Status::Unreachable),
                          "oráculo Floyd-Warshall, h=0");
                    check(result.cost == reference[i][j], "oráculo Dijkstra, coste ponderado");
                    const auto guided = AStarSearch::search(graph, i, j,
                        [&](const Net&, TX vertex, TX goal) { return distances[vertex][goal].value_or(0); });
                    check(guided.cost == distances[i][j] &&
                          (distances[i][j] ? valid_route(graph, guided, i, j) : guided.status == Status::Unreachable),
                          "oráculo Floyd-Warshall, estimación independiente");
                }
            }
        }
    }
}

void scale(TX columns, TX rows, bool extraEdges) {
    using Grid = Graph<GraphTraits<TX, TX, TXX>>;
    Grid graph;
    const TX vertices = columns * rows;
    const auto position = [=](const Grid&, TX id) {
        return std::pair(as<TXX>(id % columns), as<TXX>(id / columns));
    };
    for (TX id{}; id < vertices; ++id) graph.addVertex(id);
    for (TX id{}; id < vertices; ++id) {
        if (id % columns + 1 < columns) graph.addEdge(id, id + 1, 1);
        if (id + columns < vertices) graph.addEdge(id, id + columns, 1);
        if (extraEdges && id % columns + 1 < columns && id + columns < vertices)
            graph.addEdge(id, id + columns + 1, 2);
    }
    const TXX expected = (columns - 1) + (rows - 1);
    const auto run = [&](const Char* name, auto heuristic) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = AStarSearch::search(graph, 0, vertices - 1, heuristic);
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start);
        check(valid_route(graph, result, 0, vertices - 1) && result.cost == expected, "escala geométrica");
        std::cout << "Escala " << vertices << ", " << name << ": coste " << result.cost.value_or(-1)
                  << ", ruta " << result.path.size() << ", expansiones " << result.statistics.expanded
                  << ", extracciones " << result.statistics.popped << ", obsoletas " << result.statistics.stale
                  << ", us " << elapsed.count() << '\n';
    };
    run("Zero", ZeroHeuristic{});
    run("Euclidean", EuclideanHeuristic{position});
    run("Manhattan", ManhattanHeuristic{position});
    graph.addVertex(vertices);
    check(AStarSearch::search(graph, 0, vertices, ManhattanHeuristic{position}).status == Status::Unreachable,
          "componente aislado a escala");
}
}

TX main() {
    basic();
    frontier();
    numerical();
    identifiers();
    oracle();
    scale(100, 1, false);
    scale(25, 40, false);
    scale(100, 100, true);
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
