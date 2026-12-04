#include "../utilities/persistence/graph_persistence.h"
#include "graph_test_directory.h"
#include <iostream>
#include <sstream>

namespace {
using Net = Graph<GraphTraits<TX, std::string, TXX>>;
using Status = PersistenceStatus;
Size checks{}, failures{};
void check(bool ok, std::string_view message) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
}

std::string serialize(const auto& graph) {
    std::ostringstream text;
    text << graph;
    return text.str();
}

template <typename G>
void round_trip(const G& source, const std::filesystem::path& path) {
    G loaded(GraphDirection::Directed);
    check(bool(FilePersistence::save(source, path)), "guardar mediante FilePersistence");
    check(bool(FilePersistence::load(loaded, path)), "cargar mediante FilePersistence");
    check(loaded.direction() == source.direction() && loaded.vertexCount() == source.vertexCount() &&
          loaded.edgeCount() == source.edgeCount() && serialize(loaded) == serialize(source) &&
          validateGraph(loaded).empty(), "ida y vuelta con conectividad");
}

struct FailingWeight {
    TX value{};
    auto operator<=>(const FailingWeight&) const = default;
    friend std::ostream& operator<<(std::ostream& output, const FailingWeight&) {
        output.setstate(std::ios::failbit);
        return output;
    }
};

void invalid(const std::filesystem::path& path) {
    Net graph(GraphDirection::Directed);
    graph.addVertex(99, "destino", -7);
    const auto before = serialize(graph);
    check(GraphPersistence::load(graph, path).status == Status::OpenError, "archivo inexistente");
    const std::string vertices = "VERTICES 2\n[(1:(\"a\",-2)),(2:(\"b\",5))]\n";
    const std::string valid = "GRAPH 1\nDIRECTED 0\n" + vertices;
    for (const auto& fixture : {
        "WRONG 1\nDIRECTED 0\n" + vertices + "EDGES 0\n[]",
        "GRAPH 2\nDIRECTED 0\n" + vertices + "EDGES 0\n[]",
        "GRAPH 1\nDIRECTED 2\n" + vertices + "EDGES 0\n[]",
        std::string("GRAPH 1\nDIRECTED 0\nVERTICES -1\n[]\nEDGES 0\n[]"),
        std::string("GRAPH 1\nDIRECTED 0\nVERTICES 1\n[]\nEDGES 0\n[]"),
        std::string("GRAPH 1\nDIRECTED 0\nVERTICES 2\n[(1:(\"a\",0)),(1:(\"b\",0))]\nEDGES 0\n[]"),
        valid + "EDGES 2\n[((1:2),0)]",
        valid + "EDGES 0\n[((1:2),0)]",
        valid + "EDGES 2\n[((1:2),0),((2:1),0)]",
        valid + "EDGES 1\n[((1:3),0)]",
        valid + "EDGES 1\n[((1:1),0)]",
        valid + "EDGES 1\n[((1:2),-3)]",
        valid + "EDGES 1\n[((1:2),inf)]",
        valid + "EDGES 1\n[((1:2),2)",
        valid + "EDGES 1\n[((1:2),no)]",
        valid + "EDGES 0\n[] trailing"
    }) {
        std::ofstream output(path);
        output << fixture;
        output.close();
        check(output.good(), "escribir archivo de prueba");
        check(GraphPersistence::load(graph, path).status == Status::FormatError, fixture);
        check(serialize(graph) == before, "destino intacto");
    }
}
}

TX main() {
    const GraphTestDirectory directory("persistence");
    const auto path = directory.path / "graph.txt";
    Net graph;
    round_trip(graph, path);
    for (auto direction : {GraphDirection::Directed, GraphDirection::Undirected}) {
        Net source(direction);
        source.addVertex(-1, "a, [b]: (\"c\")", -10);
        source.addVertex(2, "b", 20);
        source.addVertex(3);
        source.addVertex(8);
        source.addVertex(9);
        source.addEdge(-1, 2, 0);
        source.addEdge(2, 3, std::numeric_limits<TXX>::max());
        source.addEdge(3, -1, 3);
        source.addEdge(8, 9, 5);
        round_trip(source, path);
        Net copy;
        check(bool(GraphPersistence::load(copy, path)) && copy.containsEdge(-1, 2) &&
              copy.findVertex(-1)->getRef() == -10, "carga explícita y datos");
        bool precise{};
        const auto neighbors = copy.neighbors(2);
        for (const auto& edge : neighbors)
            if (edge.value().destination == 3) precise = edge.value().weight == std::numeric_limits<TXX>::max();
        check(precise, "peso entero máximo sin pérdida");
    }

    Graph<GraphTraits<std::string, std::string, TX>> strings;
    strings.addVertex("a: [\"", "one", -1);
    strings.addVertex("b ) ,", "two", 2);
    strings.addEdge("a: [\"", "b ) ,", 3);
    round_trip(strings, path);
    invalid(directory.path / "invalid.txt");

    graph.addVertex(4, "original", 8);
    check(bool(GraphPersistence::save(graph, path)), "archivo previo");
    Graph<GraphTraits<TX, TX, FailingWeight>> failing;
    failing.addVertex(1);
    failing.addVertex(2);
    failing.addEdge(1, 2, FailingWeight{5});
    check(GraphPersistence::save(failing, path).status == Status::WriteError, "fallo de escritura instrumentado");
    Net loaded;
    check(bool(GraphPersistence::load(loaded, path)) && serialize(graph) == serialize(loaded), "archivo intacto");
    for (const auto& item : std::filesystem::directory_iterator(directory.path))
        check(!item.path().filename().string().starts_with(".aedav-save-"), "temporal limpiado");

    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
