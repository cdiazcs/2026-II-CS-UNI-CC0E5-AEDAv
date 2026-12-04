#include "../containers/graphs/graph_validator.h"
#include <iostream>

namespace {
Size checks{}, failures{};
void check(bool ok, const Char* message) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
}

struct Throwing {
    TX value{};
    static inline TX copies{-1};
    Throwing() = default;
    explicit Throwing(TX number) : value(number) {}
    Throwing(const Throwing& other) : value(other.value) {
        if (copies == 0) throw std::runtime_error("copia instrumentada");
        if (copies > 0) --copies;
    }
    Throwing& operator=(const Throwing&) = default;
    auto operator<=>(const Throwing&) const = default;
};
struct ThrowingHash {
    static inline TX target = -1;
    Size operator()(TX id) const {
        if (id == target) throw std::runtime_error("hash instrumentado");
        return std::hash<TX>{}(id);
    }
};
using Net = Graph<GraphTraits<TX, Throwing, Throwing, ThrowingHash>>;

bool raises(auto operation) {
    try { operation(); }
    catch (const std::runtime_error&) { return true; }
    return false;
}
}

TX main() {
    Net graph;
    graph.addVertex(1, Throwing{13}, -80);
    graph.addVertex(2);
    graph.addVertex(3);
    Throwing::copies = 0;
    check(raises([&] { graph.addVertex(4, Throwing{4}); }), "fallo al copiar el valor de vértice");
    Throwing::copies = 1;
    check(raises([&] { graph.addEdge(1, 2, Throwing{7}); }), "fallo en la preparación recíproca");
    Throwing::copies = -1;
    check(graph.vertexCount() == 3 && graph.edgeCount() == 0 && !graph.containsVertex(4) &&
          !graph.containsEdge(1, 2) && !graph.containsEdge(2, 1) && validateGraph(graph).empty(), "estado tras excepciones");
    graph.addEdge(1, 2, Throwing{7});
    graph.addEdge(1, 3, Throwing{8});
    ThrowingHash::target = 3;
    check(raises([&] { graph.removeVertex(1); }), "fallo después de preparar un vecino");
    ThrowingHash::target = -1;
    check(graph.edgeCount() == 2 && graph.containsEdge(2, 1) &&
          graph.containsEdge(3, 1) && validateGraph(graph).empty(), "borrado compuesto conserva estado");
    Net copy(graph), assigned(GraphDirection::Directed);
    assigned.addVertex(99);
    Throwing::copies = 0;
    check(raises([&] { assigned = graph; }), "fallo de copia provisional");
    Throwing::copies = -1;
    check(assigned.containsVertex(99) && assigned.direction() == GraphDirection::Directed, "destino intacto");
    assigned = graph;
    check(assigned.direction() == graph.direction() && assigned.edgeCount() == 2 &&
          assigned.findVertex(1)->getRef() == -80 && &assigned.mutex() != &graph.mutex(), "asignación");
    check(copy.removeVertex(1) && graph.edgeCount() == 2 && copy.edgeCount() == 0, "copia independiente");
    Net moved(std::move(assigned));
    check(assigned.empty() && assigned.addVertex(55) && moved.edgeCount() == 2, "movimiento y reutilización");
    auto* alias = &moved;
    moved = *alias;
    moved = std::move(*alias);
    assigned = std::move(moved);
    check(assigned.edgeCount() == 2 && moved.empty() && validateGraph(assigned).empty(), "autoasignación y movimiento");
    Size visited{};
    for (const auto& vertex : assigned) visited += vertex.id() > 0;
    check(visited == 3, "iteración const de vértices");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
