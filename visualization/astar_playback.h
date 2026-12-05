#ifndef AEDAV_ASTAR_PLAYBACK_H
#define AEDAV_ASTAR_PLAYBACK_H

#include "graph_scene_data.h"
#include <map>
#include <random>

namespace aedav::visual {

using AStarGraphTraits = GraphTraits<std::string, std::string, TX>;
using AStarGraph = Graph<AStarGraphTraits>;
using SearchResult = AStarResult<std::string, TX>;
using SearchTrace = AStarTrace<std::string, TX>;

enum class TraceHeuristic { Zero, Euclidean, Manhattan };

struct SearchInput {
    AStarGraph graph;
    std::map<std::string, Position> positions;
    std::string origin, destination, source;
    TX uniformWeight{};
};

SearchInput makeSearchGrid(Size columns, Size rows, Size density, Size seed, TX weight, bool connected);
SearchInput makeClassicSearchGrid();

std::string_view heuristicName(TraceHeuristic heuristic);
std::string_view eventName(AStarEventKind event);
bool verifyRoute(const SearchInput& input, const SearchResult& result);

template <typename Observer = NoAStarObserver>
auto runSearch(const SearchInput& input, TraceHeuristic heuristic, Observer&& observer = {}) {
    const auto position = [&](const auto&, const std::string& id) {
        const auto p = input.positions.at(id);
        return std::pair<TX, TX>{p.x, p.y};
    };
    const auto run = [&](auto h) {
        return AStarSearch::searchSnapshot(input.graph, input.origin, input.destination, h, std::forward<Observer>(observer));
    };
    if (heuristic != TraceHeuristic::Zero && input.positions.empty())
        throw std::invalid_argument("La heurística requiere coordenadas compatibles.");
    if (heuristic == TraceHeuristic::Manhattan) return run(ManhattanHeuristic{position});
    if (heuristic == TraceHeuristic::Euclidean) return run(EuclideanHeuristic{position});
    return run(ZeroHeuristic{});
}

struct TraceRecord {
    TX g{}, h{}, f{};
    std::optional<std::string> predecessor;
    bool open{}, expanded{};
};

struct TraceFrame {
    GraphSceneData scene;
    std::string heading;
    std::optional<AStarEvent<std::string, TX>> event;
    std::vector<std::pair<std::string, TraceRecord>> open;
    std::vector<std::string> expandedIds;
    Size expanded{}, discovered{}, heap{}, stale{};
    bool path{};
};

class AStarPlayback {
    const SearchInput input;
    TraceHeuristic heuristic;
    SearchTrace events;
    SearchResult result;
    GraphSceneData base;
    std::map<std::string, TraceRecord> records;
    Index applied{};
    Size heap{}, stale{};
    bool showPath{};
    void apply(const AStarEvent<std::string, TX>& event);

public:
    explicit AStarPlayback(SearchInput input, TraceHeuristic heuristic, Size limit = 5000);
    Index index() const { return applied ? applied - 1 : 0; }
    void seek(Index index);
    void expansion(bool forward);
    TraceFrame frame() const;
    const SearchTrace& trace() const { return events; }
    const SearchResult& outcome() const { return result; }
    const SearchInput& source() const { return input; }
    const GraphSceneData& graphScene() const { return base; }
};

}

#endif
