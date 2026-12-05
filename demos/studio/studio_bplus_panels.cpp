#include "studio_bplus_panels.h"
#include "../../containers/trees/bplus_tree_validator.h"
#include "../../utilities/layouts/bplus_tree_layout.h"
#include "../../utilities/side_by_side.h"
#include <charconv>
#include <iomanip>
#include <sstream>

namespace aedav::studio {
namespace {

std::string fixed(TXX hundredths) {
    std::ostringstream result;
    result << hundredths / 100 << '.' << std::setw(2) << std::setfill('0') << hundredths % 100;
    return result.str();
}

TXX throughput(Size operations, TXX nanos) {
    return nanos > 0 ? as<TXX>(operations) * 1'000'000'000 / nanos : 0;
}

}

bool readConfig(std::string_view input, ConcurrentConfig& config) {
    std::istringstream stream{std::string(input)};
    Char scenario{};
    auto next = config;
    if (!(stream >> scenario) || scenario < 'A' || scenario > 'F') return false;
    next.scenario = Scenario(as<Size>(scenario - 'A'));
    for (auto* field : {&next.workers, &next.operations, &next.seed, &next.readerPercent, &next.order, &next.repetitions}) {
        std::string token;
        if (!(stream >> token)) return false;
        const auto [last, error] = std::from_chars(token.data(), token.data() + token.size(), *field);
        if (error != std::errc{} || last != token.data() + token.size()) return false;
    }
    stream >> std::ws;
    if (!stream.eof() || !validConfig(next)) return false;
    config = next;
    return true;
}

void appendWorkerMetrics(Preview& view, const WorkReport& report, bool finalReport) {
    const auto* work = &report;
    const auto metric = [&](std::string_view title, Size count) {
        view.metrics.push_back({std::string(title), std::to_string(count)});
    };
    Size readers{}, writers{};
    if (finalReport) view.results = {{"Trabajador", "Plan", "Intentadas", "Hechas", "Ins.", "Elim.",
                                 "Consultas", "Capturas", "Rechazos", "Errores"}};
    for (Index i{}; i < work->workers.size(); ++i) {
        const auto& worker = work->workers[i];
        readers += worker.plan.role != "Escritor";
        writers += worker.plan.role == "Escritor" || worker.plan.role == "Mixto";
        view.progress.push_back({std::to_string(i + 1) + " " + std::string(worker.plan.role),
                                 worker.completed, worker.plan.operations});
        if (finalReport) view.results.push_back({view.progress.back().title, std::to_string(worker.plan.operations),
            std::to_string(worker.attempted), std::to_string(worker.completed),
            std::to_string(worker.count(Outcome::Inserted)), std::to_string(worker.count(Outcome::Removed)),
            std::to_string(worker.count(Outcome::Queried)), std::to_string(worker.count(Outcome::Archived)),
            std::to_string(worker.count(Outcome::Rejected)), std::to_string(worker.count(Outcome::Error))});
    }
    metric("Lectores", readers);
    metric("Escritores", writers);
    metric("Intentadas", work->attempted());
    metric("Completadas", work->completed());
    metric("Exitosas", work->completed() - work->count(Outcome::Rejected) - work->count(Outcome::Error));
    metric("Inserciones", work->count(Outcome::Inserted));
    metric("Eliminaciones", work->count(Outcome::Removed));
    metric("Consultas", work->count(Outcome::Queried));
    metric("Rechazos", work->count(Outcome::Rejected));
    metric("Errores", work->count(Outcome::Error));
    view.metrics.push_back({"Trabajo (µs)", std::to_string(work->elapsed.count() / 1000)});
    view.metrics.push_back({"Operaciones/s", std::to_string(throughput(work->completed(), work->elapsed.count()))});
}

Preview concurrencyPanel(const ConcurrentConfig& config, const WorkReport* work,
                         const ConcurrentTree* tree, const ConcurrentResult* result) {
    Preview view;
    view.detail = {"B+ · Laboratorio de concurrencia", std::string(scenarioName(config.scenario)),
        "A disjuntas · B compartidas · C lecturas · D mixto · E inserción y eliminación · F persistencia"};
    view.metrics = {{"Trabajadores", std::to_string(config.workers)}, {"Planificadas", std::to_string(config.operations)},
        {"Semilla", std::to_string(config.seed)}, {"Lectura solicitada (%)", std::to_string(config.readerPercent)},
        {"Orden", std::to_string(config.order)}, {"Repeticiones", std::to_string(config.repetitions)}};
    if (work) {
        appendWorkerMetrics(view, *work, result != nullptr);
        const auto metric = [&](std::string title, Size count) {
            view.metrics.push_back({std::move(title), std::to_string(count)});
        };
        metric("Archivos comprobados", result ? result->archives : work->count(Outcome::Archived) * 2);
        if (result && config.scenario == Scenario::Persistence)
            metric("Capturas intermedias archivadas", result->intermediateArchives);
        if (result) view.metrics.push_back({"Total con preparación y validación (µs)",
                                          std::to_string(result->totalElapsed.count() / 1000)});
        view.detail.push_back(result ? "Claves, referencias y consultas: " + std::string(result->work.cancelled ?
            "validación final omitida por cancelación" : result->equivalent ? "OK" : "FAIL") :
            "Los contadores y la captura se observan por separado.");
    }
    if (tree) {
        view.detail.push_back(result ? "Árbol final" : "Captura visual independiente");
        if (tree->size() <= 40) {
            const ConcurrentTree captured(*tree);
            BPlusTreeValidator validator(captured);
            const bool valid = validator.run();
            view.diagram = console_lines(BPlusTreeLayout{}(captured));
            view.detail.push_back("Registros: " + std::to_string(captured.size()) + " · páginas: " +
                std::to_string(validator.statistics().pages) + (valid ? " · invariantes: OK" : " · invariantes: FAIL"));
        } else {
            view.detail.push_back("Vista resumida · registros observados: " + std::to_string(tree->size()));
            if (result) {
                BPlusTreeValidator validator(*tree);
                const bool valid = validator.run();
                view.detail.push_back("Altura: " + std::to_string(validator.statistics().height) +
                    " · páginas: " + std::to_string(validator.statistics().pages) +
                    " · hojas: " + std::to_string(validator.statistics().leaves) +
                    (valid ? " · invariantes: OK" : " · invariantes: FAIL"));
            }
        }
    }
    return view;
}

Message concurrencyBenchmark(ConcurrentConfig config, Preview& panel, const TreeObserver& observer) {
    config.scenario = Scenario::Disjoint;
    if (config.operations < 8 || !validConfig(config)) return {Status::Fail, "El benchmark requiere al menos 8 operaciones."};
    panel = concurrencyPanel(config);
    std::erase_if(panel.metrics, [](const auto& row) {
        return row.front() == "Trabajadores" || row.front() == "Lectura solicitada (%)";
    });
    panel.detail.push_back("Cargas iguales de inserción disjunta. Construcción, validación y render fuera del cronómetro.");
    panel.detail.push_back("El rendimiento depende del hardware, la planificación y la contención del mutex.");
    return benchmarkTable(config.operations, config.repetitions, panel, [&](Size workers) {
        config.workers = workers;
        const auto result = runConcurrent(config, {}, observer);
        return BenchmarkSample{result.work.elapsed, result.passed(), result.work.cancelled && !result.work.count(Outcome::Error)};
    });
}

Message benchmarkTable(Size operations, Size repetitions, Preview& panel,
                       const std::function<BenchmarkSample(Size)>& run) {
    panel.results = {{"Hilos", "Mediana µs", "Mín–máx µs", "Ops/s", "Speedup", "Eficiencia (%)"}};
    TXX baseline{}, maximum{};
    std::vector<std::pair<Size, TXX>> rates;
    for (const Size workers : {1, 2, 4, 8}) {
        std::vector<TXX> times;
        for (Size iteration{}; iteration < repetitions; ++iteration) {
            const auto result = run(workers);
            if (result.cancelled)
                return {Status::Skip, "Benchmark cancelado."};
            if (!result.passed) return {Status::Fail, "Una repetición falló su validación."};
            times.push_back(result.elapsed.count());
        }
        std::ranges::sort(times);
        const auto lower = times[(times.size() - 1) / 2], upper = times[times.size() / 2];
        const auto median = lower + (upper - lower) / 2;
        if (workers == 1) baseline = median;
        const auto rate = throughput(operations, median);
        rates.emplace_back(workers, rate);
        maximum = std::max(maximum, rate);
        const auto speed = median > 0 ? baseline * 100 / median : 0;
        panel.results.push_back({std::to_string(workers), fixed(median / 10),
            fixed(times.front() / 10) + "–" + fixed(times.back() / 10),
            std::to_string(rate), median > 0 ? fixed(speed) : "—",
            median > 0 ? fixed(baseline * 10'000 / median / as<TXX>(workers)) : "—"});
    }
    for (const auto& [workers, rate] : rates)
        panel.progress.push_back({std::to_string(workers) + (workers == 1 ? " hilo · ops/s" : " hilos · ops/s"), as<Size>(rate), as<Size>(maximum)});
    return {Status::Pass, "Benchmark validado con 1, 2, 4 y 8 hilos."};
}

}
