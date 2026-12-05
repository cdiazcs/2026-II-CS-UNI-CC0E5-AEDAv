/** @brief Escenas de ejemplo del visor (grafo, grafo con A* y R-Tree), construibles y verificables sin VTK. @file demo_scenes.h @ingroup visualization */

#ifndef AEDAV_DEMO_SCENES_H
#define AEDAV_DEMO_SCENES_H

#include "graph_scene_data.h"
#include "rtree_scene_data.h"

namespace aedav::visual {

/** @brief Grafo dirigido con ciclo, vértice aislado y componente separada, en disposición circular. */
inline Graph<GraphTraits<std::string, std::string, TX>> exampleGraph() {
    Graph<GraphTraits<std::string, std::string, TX>> graph(GraphDirection::Directed);
    graph.addVertex("A", "Estación", -10);
    graph.addVertex("B", "Cruce", 20);
    graph.addVertex("C", "Terminal", 35);
    graph.addVertex("D", "Depósito");
    graph.addVertex("E", "Aislado", 90);
    graph.addVertex("F", "Terminal local");
    graph.addEdge("A", "B", 4);
    graph.addEdge("B", "A", 3);
    graph.addEdge("A", "C", 8);
    graph.addEdge("B", "C", 2);
    graph.addEdge("D", "F", 5);
    return graph;
}

inline GraphSceneData graphScene() {
    return projectGraph(exampleGraph());
}

// Crea la misma cuadrícula para el visor histórico y para el laboratorio.
template <typename G, typename Id>
void fillClassicAStarGrid(G& graph, Id key) {
    constexpr TX columns = 5, rows = 4;
    for (TX id{}; id < columns * rows; ++id) graph.addVertex(key(id), "", id);
    for (TX row{}; row < rows; ++row) {
        for (TX column{}; column < columns; ++column) {
            const TX id = row * columns + column;
            if (column + 1 < columns && !(column == 1 && row < 2)) graph.addEdge(key(id), key(id + 1), 1);
            if (row + 1 < rows) graph.addEdge(key(id), key(id + columns), 1);
        }
    }
}

/** @brief Cuadrícula 5x4 con un muro; A* Manhattan de 0 a 4 debe rodearlo con coste 8 y 9 vértices. */
inline GraphSceneData astarScene() {
    using Traits = GraphTraits<TX, std::string, TX>;
    Graph<Traits> graph;
    constexpr TX columns = 5, spacing = 100;
    fillClassicAStarGrid(graph, [](TX id) { return id; });
    const auto cell = [](TX id) { return std::pair<TX, TX>{id % columns, -(id / columns)}; };
    const ManhattanHeuristic heuristic{[&](const auto&, TX id) { return cell(id); }};
    const auto stable = graph.snapshot();
    constexpr TX origin = 0, destination = 4;
    const auto result = AStarSearch::search(stable, origin, destination, heuristic);
    if (!result.found() || result.cost != 8 || result.path.size() != 9)
        throw std::runtime_error("El escenario de cuadrícula no obtuvo la ruta esperada");
    const RouteOverlay<Traits> overlay{origin, destination, result};
    const auto layout = [&](const auto& v, Index, Size) {
        const auto [x, y] = cell(v.id());
        return Position{x * spacing, y * spacing};
    };
    return projectGraph(stable, layout, &overlay);
}

/** @brief R-Tree de capacidad 3 con 15 cajas: al menos tres niveles, hermanos solapados y consulta parcial. */
inline RTreeSceneData rtreeScene() {
    using Traits = spatial::RTreeTraits<TX, std::string>;
    using Box = Traits::Box;
    spatial::RTree<Traits> tree(3);
    const Box boxes[]{
        {-10, -6, -7, -4}, {-6, -5, -3, -2}, {-9, 1, -6, 3}, {-5, 3, -3, 6},
        {2, -6, 5, -3}, {6, -5, 9, -3}, {5, 1, 9, 3}, {7, 4, 9, 6},
        {-4, -1, 2, 2}, {0, 0, 6, 3}, {-1, 5, 2, 6}, {3, 5, 3, 5},
        {-2, -6, 0, -4}, {5, 4, 6, 4}, {-8, 5, -6, 6}
    };
    Index index{};
    for (const auto& box : boxes) {
        const Ref ref = as<Ref>(index + 100);
        tree.insert(box, "O" + std::to_string(index++), ref);
    }
    const auto data = projectRTree(tree, Box{-2, -2, 4, 4});
    bool overlaps{};
    for (Index i{}; i < data.regions.size(); ++i) {
        const auto& a = data.regions[i].value();
        for (Index j = i + 1; j < data.regions.size(); ++j) {
            const auto& b = data.regions[j].value();
            overlaps |= a.parent && a.parent == b.parent &&
                std::max(a.bounds.minX, b.bounds.minX) < std::min(a.bounds.maxX, b.bounds.maxX) &&
                std::max(a.bounds.minY, b.bounds.minY) < std::min(a.bounds.maxY, b.bounds.maxY);
        }
    }
    if (!overlaps || data.height < 3 || data.hits == 0 || data.hits == data.objects.size())
        throw std::logic_error("El escenario R-Tree no presentó la jerarquía y consulta esperadas");
    return data;
}

}

#endif
