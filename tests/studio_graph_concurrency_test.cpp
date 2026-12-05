#include "../demos/studio/studio_graph_concurrency.h"
#include <iostream>

namespace {
using namespace aedav::studio;
Size checks{}, failures{};
void check(bool valid, std::string_view text) {
    ++checks;
    if (!valid) { ++failures; std::cerr << "FALLO: " << text << '\n'; }
}
}

TX main() {
    for (const bool directed : {false, true}) {
        SessionFiles files;
        const auto directory = files.file("marker").parent_path();
        for (const Size workers : {1, 2, 4, 8}) {
            for (Char action = 'A'; action <= 'G'; ++action) {
                const GraphWorkConfig cfg{action, workers, 32, 17 + workers, 50, 1, directed};
                const auto report = runGraphWork(cfg, directory, [&](const WorkReport&, const ConcurrentGraph& graph) {
                    const auto copy = graph.snapshot();
                    return copy.direction() == (directed ? GraphDirection::Directed : GraphDirection::Undirected);
                });
                check(report.passed(), std::string("escenario ") + action);
                const auto& work = report.work;
                check(work.workers.size() == workers && work.attempted() == 32 && work.completed() == 32, "cuotas");
                for (const auto& worker : work.workers)
                    check(worker.attempted == worker.plan.operations && worker.completed == worker.attempted, "contador por trabajador");
                if (action == 'B') check(work.count(Outcome::Inserted) == 16 && work.count(Outcome::Rejected) == 16, "duplicados");
                if (action == 'E') check(work.count(Outcome::Removed) == 32 && report.graph->edgeCount() == 48, "relaciones tras borrar");
                if (action == 'F') check(report.archives == 16 && report.snapshots == 16, "persistencia de capturas");
                if (action == 'G') check(report.searches == 16 && !report.graph->containsEdge(1, 2), "A* aislado de la mutación original");
            }
        }
    }
    const auto stopped = runGraphWork({}, {}, [](const WorkReport&, const ConcurrentGraph&) { return false; });
    check(stopped.work.cancelled && !stopped.passed() && !stopped.work.attempted(), "cancelación cooperativa");
    bool error{};
    try { (void)runGraphWork({}, {}, [](const WorkReport&, const ConcurrentGraph&) -> bool { throw std::runtime_error("prueba"); }); }
    catch (const std::runtime_error&) { error = true; }
    check(error, "propaga excepción del monitor después de sincronizar");
    check(!validGraphWork({'A', 3}) && !validGraphWork({'F', 4, 1025}), "parámetros fuera de rango");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
