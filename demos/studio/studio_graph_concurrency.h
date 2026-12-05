#ifndef AEDAV_STUDIO_GRAPH_CONCURRENCY_H
#define AEDAV_STUDIO_GRAPH_CONCURRENCY_H

#include "studio_graph.h"
#include "studio_concurrency.h"

namespace aedav::studio {

using ConcurrentGraph = Graph<GraphTraits<TX, TX, TX>>;

struct GraphWorkConfig {
    Char scenario = 'A';
    Size workers = 4, operations = 256, seed = 17, readers = 50, repeats = 3;
    bool directed = true;
};

struct GraphWorkResult {
    WorkReport work;
    std::unique_ptr<ConcurrentGraph> graph;
    Size snapshots{}, archives{}, searches{};
    std::chrono::nanoseconds setup{}, validation{}, total{};
    bool equivalent{}, valid{};
    bool passed() const { return equivalent && valid && !work.cancelled && !work.count(Outcome::Error); }
};

using GraphObserver = std::function<bool(const WorkReport&, const ConcurrentGraph&)>;

bool validGraphWork(const GraphWorkConfig& config);
bool parseGraphWork(std::string_view input, GraphWorkConfig& config);
GraphWorkResult runGraphWork(const GraphWorkConfig& config, const fs::path& directory = {}, const GraphObserver& observer = {});
Preview graphWorkPanel(const GraphWorkConfig& config, const WorkReport* work = nullptr,
                       const ConcurrentGraph* graph = nullptr, const GraphWorkResult* result = nullptr);
Message graphBenchmark(const GraphWorkConfig& config, Preview& panel, const GraphObserver& observer = {});

}

#endif
