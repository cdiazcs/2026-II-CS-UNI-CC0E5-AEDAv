#include "studio_graph_concurrency.h"
#include "../../utilities/persistence/graph_persistence.h"
#include <atomic>
#include <charconv>
#include <numeric>
#include <random>

namespace aedav::studio {
namespace {
using Clock = std::chrono::steady_clock;
constexpr TX Base = 4;

bool mixed(Char scenario) { return scenario == 'D' || scenario == 'F' || scenario == 'G'; }
TX payload(TX key) { return key * 2 + 3; }
Ref ref(TX key) { return 27 - Ref{key} * 11; }

void seed(ConcurrentGraph& graph, TX count) {
    for (TX i{}; i < count; ++i) graph.addVertex(i, payload(i), ref(i));
}

void roads(ConcurrentGraph& graph) {
    seed(graph, Base);
    graph.addEdge(0, 1, 2);
    graph.addEdge(1, 2, 3);
    graph.addEdge(0, 2, 9);
}

bool readRoads(const ConcurrentGraph& graph) {
    const auto vertex = graph.findVertex(1);
    const auto neighbors = graph.neighbors(1);
    const bool directed = graph.direction() == GraphDirection::Directed;
    bool weight{};
    for (const auto& entry : neighbors) weight |= entry.value().destination == 2 && entry.value().weight == 3;
    return vertex && vertex->value() == payload(1) && vertex->getRef() == ref(1) && weight &&
        graph.containsEdge(1, 2) && graph.outDegree(1) == (directed ? 1 : 2) &&
        graph.inDegree(1) == (directed ? 1 : 2);
}



}

bool validGraphWork(const GraphWorkConfig& c) {
    return c.scenario >= 'A' && c.scenario <= 'G' && (c.workers == 1 || c.workers == 2 || c.workers == 4 || c.workers == 8)
        && c.operations >= std::max<Size>(2, c.workers) && c.operations <= 20000 &&
        (c.scenario != 'F' || c.operations <= 1024) && (c.scenario != 'E' || c.operations <= 2048)
        && (c.scenario != 'D' || c.operations <= 4096) && c.readers >= 1 && c.readers <= 99 &&
        c.repeats >= 1 && c.repeats <= 9;
}

bool parseGraphWork(std::string_view text, GraphWorkConfig& config) {
    std::istringstream input{std::string(text)};
    auto c = config;
    if (!(input >> c.scenario)) return false;
    for (auto* value : {&c.workers, &c.operations, &c.seed, &c.readers, &c.repeats}) {
        std::string token;
        if (!(input >> token)) return false;
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), *value);
        if (error != std::errc{} || end != token.data() + token.size()) return false;
    }
    Char directed{};
    if (!(input >> directed) || (directed != 'D' && directed != 'U')) return false;
    c.directed = directed == 'D';
    input >> std::ws;
    if (!input.eof() || !validGraphWork(c)) return false;
    config = c;
    return true;
}

GraphWorkResult runGraphWork(const GraphWorkConfig& c, const fs::path& directory, const GraphObserver& observer) {
    if (!validGraphWork(c) || (c.scenario == 'F' && directory.empty()))
        throw std::invalid_argument("Configuración del grafo inválida");
    const auto start = Clock::now();
    const auto direction = c.directed ? GraphDirection::Directed : GraphDirection::Undirected;
    GraphWorkResult result;
    result.graph = std::make_unique<ConcurrentGraph>(direction);
    auto& graph = *result.graph;
    const Size reads = c.scenario == 'C' ? c.operations : mixed(c.scenario) ?
        std::clamp(c.operations * c.readers / 100, Size{1}, c.operations - 1) : 0;
    const Size writes = c.operations - reads;
    const TX unique = as<TX>(c.operations / 2);

    if (reads) roads(graph);
    if (c.scenario == 'B') seed(graph, unique + 1);
    if (c.scenario == 'E') {
        seed(graph, as<TX>(writes * 4));
        for (TX a{}; a < as<TX>(writes * 4); a += 4) {
            graph.addEdge(a, a + 1, 2);
            graph.addEdge(a + 2, a, 4);
            graph.addEdge(a + 1, a + 3, 7);
        }
    }
    const auto captured = c.scenario == 'G' ? graph.snapshot() : ConcurrentGraph(direction);
    const auto fixedRecords = graphRecords(captured);

    using Vertices = std::vector<std::tuple<TX, TX, Ref>>;
    using Edges = std::vector<std::tuple<TX, TX, TX>>;
    Vertices vertices;
    Edges edges;
    const auto record = [&](TX key) { vertices.emplace_back(key, payload(key), ref(key)); };
    const auto relation = [&](TX a, TX b, TX weight) {
        if (!c.directed && b < a) std::swap(a, b);
        edges.emplace_back(a, b, weight);
    };
    if (reads) {
        for (TX key{}; key < Base; ++key) record(key);
        relation(0, 1, 2);
        if (c.scenario != 'G') relation(1, 2, 3);
        relation(0, 2, 9);
    }
    if (c.scenario == 'B') {
        for (TX key{}; key <= unique; ++key) record(key);
        for (TX key{1}; key <= unique; ++key) relation(0, key, key % 11);
    } else if (c.scenario == 'E') {
        for (Index i{}; i < writes; ++i) {
            const TX a = as<TX>(4 * i);
            if (i % 2) { record(a); relation(a + 2, a, 4); }
            record(a + 1); record(a + 2); record(a + 3);
            relation(a + 1, a + 3, 7);
        }
    } else {
        for (Index i{}; i < writes; ++i) {
            if (c.scenario == 'G' && i == 0) continue;
            record(as<TX>(i) + (reads ? Base : 0));
        }
    }
    std::ranges::sort(edges);
    const auto expected = std::tuple(direction, std::move(vertices), std::move(edges));

    std::vector<Index> order(writes);
    std::iota(order.begin(), order.end(), Index{});
    std::mt19937_64 random(c.seed);
    std::shuffle(order.begin(), order.end(), random);
    std::vector<WorkPlan> plan;
    std::vector<Index> offsets;
    const auto assign = [&](Size count, Size workers, Index offset, std::string_view role) {
        for (Index i{}; i < workers; ++i) {
            offsets.push_back(offset);
            plan.push_back({count / workers + (i < count % workers), role});
            offset += plan.back().operations;
        }
    };
    if (mixed(c.scenario) && c.workers == 1) assign(c.operations, 1, 0, "Mixto");
    else {
        Size readers = c.scenario == 'C' ? c.workers : 0;
        if (mixed(c.scenario)) readers = std::clamp(c.workers * c.readers / 100,
            std::max<Size>(1, c.workers > writes ? c.workers - writes : 0), std::min(reads, c.workers - 1));
        assign(writes, c.workers - readers, 0, "Escritor");
        assign(reads, readers, writes, "Lector");
    }

    std::atomic<Size> snapshots{}, archives{}, searches{};
    const auto work = [&](Index worker, Index local) -> Outcome {
        auto i = offsets[worker] + local;
        if (mixed(c.scenario) && c.workers == 1) {
            const auto previous = local * reads / c.operations;
            i = (local + 1) * reads / c.operations != previous ? writes + previous : local - previous;
        }
        if (i >= writes) {
            if (c.scenario == 'G') {
                using Traits = GraphTraits<TX, TX, TX>;
                constexpr TX origin = 0, target = 2;
                const auto route = AStarSearch::search(captured, origin, target);
                if (!route.found() || route.cost != 5 || route.path.size() != 3 || graphRecords(captured) != fixedRecords)
                    return Outcome::Error;
                const aedav::visual::RouteOverlay<Traits> overlay{origin, target, route};
                const auto scene = aedav::visual::projectGraph(captured, aedav::visual::CircleLayout{}, &overlay);
                if (scene.edges.size() != 3) return Outcome::Error;
                ++searches;
                return Outcome::Queried;
            }
            const auto copy = graph.snapshot();
            ++snapshots;
            if (!readRoads(copy)) return Outcome::Error;
            if (c.scenario == 'F') {
                const auto path = directory / ("worker-" + std::to_string(worker) + ".graph");
                ConcurrentGraph loaded;
                if (!GraphPersistence::save(copy, path) || !GraphPersistence::load(loaded, path) ||
                    graphRecords(copy) != graphRecords(loaded) || !validateGraph(loaded).empty())
                    return Outcome::Error;
                ++archives;
                return Outcome::Archived;
            }
            return Outcome::Queried;
        }
        const auto item = order[i];
        if (c.scenario == 'B') {
            const TX key = 1 + as<TX>(item) % unique;
            const bool flip = !c.directed && item >= as<Index>(unique);
            return graph.addEdge(flip ? key : 0, flip ? 0 : key, key % 11) ? Outcome::Inserted : Outcome::Rejected;
        }
        if (c.scenario == 'E') {
            const TX a = as<TX>(item * 4);
            return (item % 2 ? graph.removeEdge(a, a + 1) : graph.removeVertex(a)) ? Outcome::Removed : Outcome::Error;
        }
        if (c.scenario == 'G' && item == 0)
            return graph.removeEdge(1, 2) ? Outcome::Removed : Outcome::Error;
        const TX key = as<TX>(item) + (reads ? Base : 0);
        return graph.addVertex(key, payload(key), ref(key)) ? Outcome::Inserted : Outcome::Error;
    };
    const auto ready = Clock::now();
    result.setup = ready - start;
    result.work = runWorkers(plan, work, observer ? WorkObserver{[&](const WorkReport& report) {
        return observer(report, graph);
    }} : WorkObserver{});
    const auto validate = Clock::now();
    result.valid = validateGraph(graph).empty();
    result.equivalent = !result.work.cancelled && result.work.completed() == c.operations &&
        expected == graphRecords(graph);
    result.snapshots = snapshots.load() + (c.scenario == 'G');
    result.archives = archives.load();
    result.searches = searches.load();
    const auto end = Clock::now();
    result.validation = end - validate;
    result.total = end - start;
    return result;
}

}
