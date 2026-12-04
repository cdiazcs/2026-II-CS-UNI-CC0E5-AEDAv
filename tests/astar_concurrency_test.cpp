#include "../algorithms/astar.h"
#include <atomic>
#include <barrier>
#include <iostream>
#include <latch>
#include <thread>

TX main() {
    using Net = Graph<GraphTraits<TX, TX, TXX>>;
    Net graph(GraphDirection::Directed);
    for (TX i{}; i < 4; ++i) graph.addVertex(i);
    graph.addEdge(0, 1, 1);
    graph.addEdge(1, 3, 2);

    std::latch captured{1}, changed{1};
    AStarResult<TX, TXX> older;
    std::jthread searcher([&] {
        bool first = true;
        older = AStarSearch::search(graph, 0, 3, [&](const Net&, TX, TX) -> TXX {
            if (first) {
                first = false;
                captured.count_down();
                changed.wait();
            }
            return 0;
        });
    });
    captured.wait();
    const bool modified = graph.removeVertex(1) && graph.addEdge(0, 2, 5) && graph.addEdge(2, 3, 6);
    changed.count_down();
    searcher.join();

    Size checks{}, failures{};
    const auto check = [&](bool ok, const Char* message) {
        ++checks;
        if (!ok) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
    };
    check(modified, "escritor progresa mientras la búsqueda está activa");
    check(older.found() && older.cost == 3 && older.path.size() == 3 &&
          older.path[0].value() == 0 && older.path[1].value() == 1 && older.path[2].value() == 3 &&
          !graph.containsVertex(1), "ruta coherente con el snapshot anterior");

    constexpr TX workers = 4;
    std::atomic<Size> valid{};
    std::barrier ready(workers + 1);
    auto tasks = std::make_unique<std::jthread[]>(workers);
    TX launched{};
    bool readyToSearch{};
    try {
        for (; launched < workers; ++launched) {
            tasks[launched] = std::jthread([&] {
                ready.arrive_and_wait();
                if (!readyToSearch) return;
                for (Size i{}; i < 64; ++i) {
                    const auto result = AStarSearch::search(graph, 0, 3);
                    valid += result.found() && (result.cost == 11 || result.cost == 7) &&
                             result.path.size() == 3 && result.path[1].value() == 2;
                }
            });
        }
    } catch (...) {
        for (TX remaining = launched; remaining < workers; ++remaining) ready.arrive_and_drop();
        ready.arrive_and_drop();
        throw;
    }
    readyToSearch = true;
    ready.arrive_and_wait();
    for (TX i{}; i < 64; ++i) {
        // Al sustituir el grafo completo solo puede capturarse uno de los dos estados.
        auto updated = graph.snapshot();
        updated.removeEdge(0, 2);
        updated.addEdge(0, 2, i % 2 ? 5 : 1);
        graph = std::move(updated);
    }
    for (TX i{}; i < workers; ++i) tasks[i].join();
    check(valid == workers * 64, "256 búsquedas independientes durante reemplazos");
    std::cout << "Hilos de búsqueda simultáneos: " << workers << ", resultados válidos: " << valid << '\n'
              << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
