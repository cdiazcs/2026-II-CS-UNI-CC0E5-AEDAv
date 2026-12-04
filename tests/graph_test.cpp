#include "../containers/graphs/graph_validator.h"
#include <iostream>
#include <random>

namespace {
using Net = Graph<GraphTraits<TX, TX, TXX>>;
Size checks{}, failures{};
void check(bool ok, const Char* message) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
}

void basics(GraphDirection direction) {
    Net graph(direction);
    const bool directed = direction == GraphDirection::Directed;
    check(graph.empty() && graph.size() == 0 && graph.edgeCount() == 0 && validateGraph(graph).empty(), "vacío");
    check(graph.addVertex(-1, 11, -12) && graph.addVertex(2, 22) && graph.addVertex(3, 33), "vértices");
    check(!graph.addVertex(-1, 99), "duplicado de vértice");
    check(graph.findVertex(-1)->value() == 11 && graph.findVertex(-1)->getRef() == -12, "valor y Ref");
    check(graph.addEdge(-1, 2, 0) && graph.addEdge(2, 3, 7) && graph.addEdge(3, -1, 1), "ciclo ponderado");
    check(!graph.addEdge(-1, 2, 4) && !graph.addEdge(2, 2, 3) && !graph.addEdge(2, 9, 3), "aristas inválidas");
    check(!graph.addEdge(-1, 3, -1) && !graph.addEdge(-1, 3, std::numeric_limits<TXX>::min()), "pesos inválidos");
    check(graph.containsEdge(2, -1) == !directed && graph.edgeCount() == 3, "dirección y aristas lógicas");
    check(graph.inDegree(2) == (directed ? 1 : 2) && graph.outDegree(2) == (directed ? 1 : 2) &&
          graph.degree(2) == (directed ? std::optional<Size>{} : std::optional<Size>{2}), "grados");
    const auto neighbors = graph.neighbors(-1);
    check(graph.removeEdge(-1, 2) && !graph.removeEdge(-1, 2) && !graph.containsEdge(2, -1), "borrar arista");
    check(neighbors[0].value().weight == 0 && neighbors[0].value().destination == 2, "vecinos independientes");
    check(graph.addVertex(99) && graph.removeVertex(99) && !graph.removeVertex(99), "borrar aislado");
    check(graph.removeVertex(3) && graph.edgeCount() == 0 && graph.size() == 2 &&
          graph.addVertex(3) && graph.neighbors(3).empty() && validateGraph(graph).empty(), "borrar incidentes y reutilizar");
}

void oracle(GraphDirection direction) {
    constexpr Index n = 32;
    bool edges[n][n]{};
    bool present[n]{};
    const bool directed = direction == GraphDirection::Directed;
    Net graph(direction);
    std::mt19937 random(33);
    for (Size step{}; step < 2400; ++step) {
        const Index a = random() % n, b = random() % n;
        switch (random() % 4) {
        case 0:
            check(graph.addVertex(a) == !present[a], "oráculo: alta de vértice");
            present[a] = true;
            break;
        case 1:
            check(graph.removeVertex(a) == present[a], "oráculo: baja de vértice");
            present[a] = false;
            for (Index i{}; i < n; ++i) edges[a][i] = edges[i][a] = false;
            break;
        case 2: {
            const bool expected = a != b && present[a] && present[b] && !edges[a][b];
            check(graph.addEdge(a, b, 1) == expected, "oráculo: alta de arista");
            if (expected) { edges[a][b] = true; if (!directed) edges[b][a] = true; }
            break;
        }
        case 3:
            check(graph.removeEdge(a, b) == edges[a][b], "oráculo: baja de arista");
            edges[a][b] = false;
            if (!directed) edges[b][a] = false;
            break;
        }
        if (step % 40 != 0) continue;
        Size vertices{}, arcs{};
        for (Index i{}; i < n; ++i) {
            vertices += present[i];
            check(graph.containsVertex(i) == present[i], "oráculo: presencia");
            Size out{}, in{};
            for (Index j{}; j < n; ++j) {
                check(graph.containsEdge(i, j) == edges[i][j], "oráculo: adyacencia");
                out += edges[i][j];
                in += edges[j][i];
            }
            check(graph.inDegree(i) == in && graph.outDegree(i) == out, "oráculo: grados");
            arcs += out;
        }
        check(graph.vertexCount() == vertices && graph.edgeCount() == arcs / (directed ? 1 : 2) &&
              validateGraph(graph).empty(), "oráculo: conteos e invariantes");
    }
}

void scale(TX size) {
    Net graph;
    for (TX i{}; i < size; ++i) {
        check(graph.addVertex(i, i * 2, -TXX{i}), "alta a escala");
        if (i) check(graph.addEdge(i - 1, i, 1), "camino a escala");
    }
    for (TX i{2}; i < 40; ++i) check(graph.addEdge(0, i, 2), "crecimiento de adyacencia");
    check(graph.outDegree(0) == 39 && validateGraph(graph).empty(), "grado e índice a escala");
    for (TX i{}; i < size; ++i) {
        const auto found = graph.findVertex(i);
        check(found && found->value() == i * 2 && found->getRef() == -TXX{i}, "búsqueda a escala");
    }
}

struct Collision { Size operator()(const std::string&) const { return 0; } };
}

TX main() {
    basics(GraphDirection::Directed);
    basics(GraphDirection::Undirected);
    oracle(GraphDirection::Directed);
    oracle(GraphDirection::Undirected);
    for (const auto size : {100, 1000, 10000}) scale(size);
    Graph<GraphTraits<std::string, std::string, TX, Collision>> text;
    check(text.addVertex("A B", "valor", -99) && text.addVertex("B C") &&
          text.addEdge("A B", "B C", 1) && validateGraph(text).empty(), "identificadores de texto con colisiones");
    Net dense(GraphDirection::Directed);
    for (TX i{}; i < 36; ++i) dense.addVertex(i);
    for (TX i{}; i < 32; ++i)
        for (TX j{}; j < 32; ++j)
            if (i != j) check(dense.addEdge(i,j,0), "grafo denso y aislados");
    check(dense.edgeCount() == 32 * 31 && dense.outDegree(35) == 0 && validateGraph(dense).empty(), "densidad");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
