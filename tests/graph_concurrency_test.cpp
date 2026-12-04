#include "../utilities/persistence/graph_persistence.h"
#include "graph_test_directory.h"
#include <atomic>
#include <barrier>
#include <iostream>
#include <thread>

namespace {
using Net = Graph<GraphTraits<TX, TX, TX>>;
Size checks{}, failures{};
void check(bool ok, const Char* message) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
}

void parallel(TX count, auto work) {
    std::barrier start(count + 1);
    bool ready{};
    auto threads = std::make_unique<std::jthread[]>(count);
    TX launched{};
    try {
        for (; launched < count; ++launched)
            threads[launched] = std::jthread([&, id = launched] {
                start.arrive_and_wait();
                if (ready) work(id);
            });
    } catch (...) {
        for (TX missing = launched; missing < count; ++missing) start.arrive_and_drop();
        start.arrive_and_drop();
        throw;
    }
    ready = true;
    start.arrive_and_wait();
}

void disjoint(TX workers, TX count) {
    Net graph;
    graph.addVertex(-1);
    std::atomic<Size> errors{};
    parallel(workers, [&](TX id) {
        for (TX i = id; i < count; i += workers) errors += !graph.addVertex(i, i, -TXX{i});
    });
    parallel(workers, [&](TX id) {
        for (TX i = id; i < count; i += workers)
            errors += graph.addEdge(i, i + count, 0); // Los destinos inexistentes se rechazan.
    });
    // Aristas disjuntas evitan convertir la prueba de escala en una búsqueda cuadrática.
    parallel(workers, [&](TX id) {
        for (TX i = id; i < count; i += workers) {
            errors += !graph.addVertex(i + count, i);
            errors += !graph.addEdge(i, i + count, i % 11);
        }
    });
    const auto copy = graph.snapshot();
    check(errors == 0 && std::cmp_equal(graph.vertexCount(), 2 * count + 1) &&
          std::cmp_equal(graph.edgeCount(), count) && validateGraph(copy).empty(), "altas disjuntas recíprocas");
    parallel(workers, [&](TX id) {
        for (TX i = id; i < count; i += workers) {
            if (i % 2) errors += !graph.removeEdge(i + count, i);
            errors += !graph.removeVertex(i);
            errors += !graph.removeVertex(i + count);
        }
    });
    check(errors == 0 && graph.vertexCount() == 1 && graph.edgeCount() == 0 &&
          validateGraph(graph).empty(), "bajas disjuntas y recíprocas");
    for (TX i{}; i < count; ++i) {
        const auto item = copy.findVertex(i);
        check(item && item->value() == i && item->getRef() == -TXX{i} &&
              copy.containsEdge(i + count, i) && copy.neighbors(i)[0].value().weight == i % 11,
              "captura independiente: valor, destino y peso");
    }
}

void duplicates() {
    Net graph;
    constexpr TX count = 100;
    std::atomic<Size> vertices{}, edges{}, removed{}, erased{};
    parallel(8, [&](TX id) {
        for (TX i{}; i <= count; ++i) vertices += graph.addVertex(i, id, id);
    });
    parallel(8, [&](TX id) {
        for (TX i{1}; i <= count; ++i)
            edges += id % 2 ? graph.addEdge(i, 0, id) : graph.addEdge(0, i, id);
    });
    check(vertices == count + 1 && edges == count && graph.outDegree(0) == count &&
          validateGraph(graph).empty(), "un ganador por vértice y arista");
    parallel(4, [&](TX) {
        for (TX i{1}; i <= count; ++i) removed += graph.removeEdge(i, 0);
    });
    parallel(4, [&](TX) {
        for (TX i{}; i <= count; ++i) erased += graph.removeVertex(i);
    });
    check(removed == count && erased == count + 1 && graph.empty() &&
          validateGraph(graph).empty(), "un ganador por eliminación compartida");
}

void mixed() {
    Net graph, target;
    graph.addVertex(0);
    target.addVertex(0);
    const GraphTestDirectory directory("concurrency");
    const auto path = directory.path / "snapshot.txt";
    std::barrier round(4);
    std::atomic<Size> errors{}, completed{};
    parallel(4, [&](TX id) {
        for (TX i{1}; i <= 50; ++i) {
            round.arrive_and_wait();
            if (id == 0) {
                errors += !graph.addVertex(i, i, -i);
                errors += !graph.addEdge(0, i, i);
                if (i % 2) errors += !graph.removeEdge(0, i);
                errors += !graph.removeVertex(i);
            } else if (id == 1) {
                const auto snapshot = graph.snapshot();
                const auto neighbors = snapshot.neighbors(0);
                errors += !validateGraph(snapshot).empty() || snapshot.outDegree(0) != neighbors.size();
                for (const auto& edge : neighbors)
                    errors += !snapshot.containsVertex(edge.value().destination) ||
                              !snapshot.containsEdge(edge.value().destination, 0);
            } else if (id == 2) {
                target.addVertex(-i);
                target.removeVertex(-i);
                errors += !validateGraph(graph).empty();
                errors += !validateGraph(target).empty();
            } else {
                errors += !GraphPersistence::save(graph, path) || !GraphPersistence::load(target, path);
                errors += !validateGraph(target).empty();
            }
            ++completed;
        }
    });
    check(errors == 0 && completed == 200 && validateGraph(graph).empty(), "consultas y persistencia concurrente");
    Net recovered;
    check(bool(GraphPersistence::load(recovered, path)) && recovered.containsVertex(0) &&
          validateGraph(recovered).empty(), "archivo coherente");
    parallel(2, [&](TX id) {
        for (Size i{}; i < 50; ++i)
            if (id == 0) graph = target;
            else target = graph;
    });
    check(validateGraph(graph).empty() && validateGraph(target).empty() &&
          &graph.mutex() != &target.mutex(), "asignaciones cruzadas");
}
}

TX main() {
    disjoint(2, 1000);
    disjoint(4, 1000);
    disjoint(8, 10000);
    duplicates();
    mixed();
    std::cout << "Hilos: 2, 4 y 8. Escala: 1000 y 10000 aristas.\n"
              << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
