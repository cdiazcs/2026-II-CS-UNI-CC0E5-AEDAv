#include "studio_graph_concurrency.h"
#include "studio_bplus_panels.h"
#include "studio_ui.h"

namespace aedav::studio {
namespace {
std::string_view scenarioTitle(Char scenario) {
    constexpr std::string_view names[]{"Inserción de vértices", "Inserción de aristas", "Lecturas",
        "Lectores y escritores", "Eliminación de vértices y aristas", "Persistencia concurrente", "A* sobre snapshot"};
    return names[as<Index>(scenario - 'A')];
}
}

Preview graphWorkPanel(const GraphWorkConfig& c, const WorkReport* work,
                       const ConcurrentGraph* graph, const GraphWorkResult* result) {
    Preview view;
    view.detail = {"Graph · Laboratorio de concurrencia", std::string(scenarioTitle(c.scenario)),
                   c.directed ? "Dirigido" : "No dirigido"};
    view.metrics = {{"Trabajadores", std::to_string(c.workers)}, {"Planificadas", std::to_string(c.operations)},
                    {"Semilla", std::to_string(c.seed)}, {"Lectura solicitada (%)", std::to_string(c.readers)}};
    if (work) appendWorkerMetrics(view, *work, result != nullptr);
    if (graph) {
        view.detail.push_back("Vértices observados: " + std::to_string(graph->vertexCount()));
        if (graph->vertexCount() <= 20)
            view.diagram = graphPresentation(aedav::visual::projectGraph(*graph), GraphLayout::Circle).diagram;
    }
    if (result) {
        const auto count = [&](std::string label, auto value) { view.metrics.push_back({std::move(label), std::to_string(value)}); };
        count("Aristas finales", graph->edgeCount());
        count("Snapshots", result->snapshots);
        count("Archivos verificados", result->archives);
        count("Rutas A* verificadas (coste 5)", result->searches);
        count("Preparación (µs)", result->setup.count() / 1000);
        count("Validación (µs)", result->validation.count() / 1000);
        count("Total (µs)", result->total.count() / 1000);
        view.detail.push_back(result->valid ? "Invariantes: OK" : "Invariantes: FAIL");
        view.detail.push_back(result->work.cancelled ? "Validación final de datos omitida por cancelación." :
            result->equivalent ? "Vértices, referencias y aristas: OK" : "Vértices, referencias y aristas: FAIL");
    }
    return view;
}

Message graphBenchmark(const GraphWorkConfig& c, Preview& panel, const GraphObserver& observer) {
    auto settings = c;
    settings.scenario = 'A';
    if (settings.operations < 8 || !validGraphWork(settings)) return {Status::Fail, "Se requieren al menos 8 operaciones."};
    panel = graphWorkPanel(settings);
    panel.detail.push_back("Inserción disjunta con trabajo fijo. Preparación, validación y render fuera de la mediana.");
    std::erase_if(panel.metrics, [](const auto& row) {
        return row.front() == "Trabajadores" || row.front() == "Lectura solicitada (%)";
    });
    TXX setup{}, validation{}, rendering{};
    Size samples{};
    const auto result = benchmarkTable(settings.operations, settings.repeats, panel, [&](Size workers) {
        settings.workers = workers;
        const auto sample = runGraphWork(settings, {}, observer);
        if (sample.passed()) {
            setup += sample.setup.count() / 1000;
            validation += sample.validation.count() / 1000;
            const auto start = std::chrono::steady_clock::now();
            Session session;
            session.select(2);
            session.subsection = ConcurrencyOperations;
            const auto report = graphWorkPanel(settings, &sample.work, sample.graph.get(), &sample);
            const auto frame = StudioUI(100, false).frame(session, &report);
            if (frame.empty()) return BenchmarkSample{sample.work.elapsed, false, false};
            rendering += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
            ++samples;
        }
        return BenchmarkSample{sample.work.elapsed, sample.passed(), sample.work.cancelled && !sample.work.count(Outcome::Error)};
    });
    if (samples) {
        panel.metrics.push_back({"Preparación media (µs)", std::to_string(setup / as<TXX>(samples))});
        panel.metrics.push_back({"Validación media (µs)", std::to_string(validation / as<TXX>(samples))});
        panel.metrics.push_back({"Composición media a 100 columnas (µs)", std::to_string(rendering / as<TXX>(samples))});
    }
    return result;
}

}
