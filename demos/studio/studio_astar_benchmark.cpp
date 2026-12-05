#include "studio_astar.h"
#include "studio_ui.h"

namespace aedav::studio {
namespace {
using namespace aedav::visual;
using Clock = std::chrono::steady_clock;

std::optional<TX> uniformReference(const SearchInput& input) {
    // En la cuadrícula de peso uniforme, la distancia en saltos determina el coste mínimo.
    BaseVector<VectorAscTraits<std::string>> queue;
    std::map<std::string, TX> costs;
    queue.push_back(input.origin);
    costs.emplace(input.origin, 0);
    for (Index i{}; i < queue.size(); ++i) {
        const auto key = queue[i].value();
        const TX cost = costs.at(key);
        if (key == input.destination) return cost;
        for (const auto& item : input.graph.neighbors(key)) {
            const auto& edge = item.value();
            if (edge.weight != input.uniformWeight) throw std::logic_error("La referencia requiere pesos uniformes.");
            if (costs.emplace(edge.destination, cost + edge.weight).second) queue.push_back(edge.destination);
        }
    }
    return {};
}

TXX micros(Clock::duration elapsed) {
    return std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
}

bool identical(const SearchResult& a, const SearchResult& b) {
    if (a.cost != b.cost || a.status != b.status || a.statistics != b.statistics || a.path.size() != b.path.size()) return false;
    for (Index i{}; i < a.path.size(); ++i) if (a.path[i].value() != b.path[i].value()) return false;
    return true;
}

TXX median(std::vector<TXX>& values) {
    std::ranges::sort(values);
    const auto a = values[(values.size() - 1) / 2], b = values[values.size() / 2];
    return a + (b - a) / 2;
}
}

Message astarBenchmark(const aedav::visual::SearchInput& graph, Size repetitions, Size limit, Preview& panel) {
    const auto snapshotStart = Clock::now();
    const auto input = graph;
    const auto snapshotEnd = Clock::now();
    const auto reference = uniformReference(input);
    TXX validation = micros(Clock::now() - snapshotEnd);
    panel.detail = {"A* · Benchmark de heurísticas", input.source,
        "Mismo snapshot y pesos · " + input.origin + " → " + input.destination,
        "Referencia independiente: BFS de peso uniforme",
        reference ? "Coste de referencia " + std::to_string(*reference) : "Referencia: sin ruta"};
    panel.metrics = {{"Vértices", std::to_string(input.graph.vertexCount())}, {"Aristas", std::to_string(input.graph.edgeCount())},
        {"Snapshot (µs)", std::to_string(micros(snapshotEnd - snapshotStart))}, {"Repeticiones", std::to_string(repetitions)}};
    panel.results = {{"Heurística", "Coste", "Aristas ruta", "Desc.", "Exp.", "Examinadas", "Relajadas", "Extraídas",
                      "Obsoletas", "Pico Heap", "Mediana µs", "Mín–máx µs", "Traza µs", "Δ µs", "Δ exp.", "Estado"}};
    Size baseline{};
    std::vector<std::pair<std::string, Size>> expanded;
    bool ok = true;
    for (const auto mode : {TraceHeuristic::Zero, TraceHeuristic::Euclidean, TraceHeuristic::Manhattan}) {
        std::vector<TXX> plain, traced;
        SearchResult result;
        bool valid = true;
        for (Index i{}; i < repetitions; ++i) {
            SearchTrace events(limit);
            const auto start = Clock::now();
            result = runSearch(input, mode);
            const auto finish = Clock::now();
            const auto observed = runSearch(input, mode, events);
            const auto after = Clock::now();
            plain.push_back(micros(finish - start));
            traced.push_back(micros(after - finish));
            valid &= identical(result, observed) && result.cost == reference && verifyRoute(input, result) &&
                     (result.found() || result.status == AStarStatus::Unreachable);
            validation += micros(Clock::now() - after);
        }
        const auto time = median(plain), observedTime = median(traced);
        const auto& stats = result.statistics;
        if (mode == TraceHeuristic::Zero) baseline = stats.expanded;
        expanded.emplace_back(heuristicName(mode), stats.expanded);
        panel.results.push_back({std::string(heuristicName(mode)), result.cost ? std::to_string(*result.cost) : "sin ruta",
            result.path.empty() ? "—" : std::to_string(result.path.size() - 1), std::to_string(stats.discovered),
            std::to_string(stats.expanded), std::to_string(stats.examined), std::to_string(stats.relaxed),
            std::to_string(stats.popped), std::to_string(stats.stale), std::to_string(stats.peak),
            std::to_string(time), std::to_string(plain.front()) + "–" + std::to_string(plain.back()),
            std::to_string(observedTime), std::to_string(observedTime - time),
            baseline ? std::to_string(as<TXX>(stats.expanded) - as<TXX>(baseline)) : "—", valid ? "PASS" : "FAIL"});
        ok &= valid;
    }
    Size maximum{};
    for (const auto& [name, count] : expanded) maximum = std::max(maximum, count);
    for (const auto& [name, count] : expanded) panel.progress.push_back({name + " · expansiones", count, maximum});
    const auto rendering = Clock::now();
    const auto table = StudioUI(100, false).table(panel.results, 96);
    panel.metrics.push_back({"Composición de tabla (µs)", std::to_string(micros(Clock::now() - rendering))});
    panel.metrics.push_back({"Validación total (µs)", std::to_string(validation)});
    return {ok && !table.empty() ? Status::Pass : Status::Fail, "Comparación con/sin traza y contra la referencia independiente."};
}

}
