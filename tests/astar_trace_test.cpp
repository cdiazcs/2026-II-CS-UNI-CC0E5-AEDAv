#include "../visualization/astar_playback.h"
#include <iostream>

namespace {
using namespace aedav::visual;
Size checked{}, failed{};
void check(bool ok, std::string_view label) {
    ++checked;
    if (!ok) { ++failed; std::cerr << "FALLO: " << label << '\n'; }
}

void playback() {
    using enum AStarEventKind;
    auto input = makeClassicSearchGrid();
    for (const auto mode : {TraceHeuristic::Zero, TraceHeuristic::Euclidean, TraceHeuristic::Manhattan}) {
        AStarPlayback replay(input, mode, 10000);
        const auto plain = runSearch(input, mode);
        const auto& trace = replay.trace();
        check(plain.cost == 8 && replay.outcome().cost == plain.cost && verifyRoute(input, plain), "clásica y coste independiente");
        check(plain.statistics == replay.outcome().statistics, "contadores con/sin traza");
        check(trace[0].kind == Started && trace[trace.size() - 1].kind == Completed, "inicio y fin observados");
        Size expanded{}, stale{}, examined{}, relaxed{}, popped{};
        for (Index i{}; i < trace.size(); ++i) {
            const auto& e = trace[i];
            expanded += e.kind == Expanded; stale += e.kind == Stale;
            examined += e.kind == Examined; relaxed += e.kind == Relaxed; popped += e.kind == Popped;
            if (e.kind == Relaxed) check(e.g && e.h && e.f == *e.g + *e.h && e.predecessor == e.vertex, "costes y predecesor");
        }
        check(expanded == plain.statistics.expanded && examined == plain.statistics.examined &&
              relaxed == plain.statistics.relaxed && stale == plain.statistics.stale && popped == plain.statistics.popped,
              "eventos coinciden con estadísticas");
        replay.expansion(true);
        check(replay.frame().event->kind == Expanded, "salta a expansión");
        const auto before = replay.frame();
        replay.seek(trace.size());
        auto lastFrame = replay.frame();
        Size path{};
        for (const auto& e : lastFrame.scene.edges) path += e.value().route;
        check(lastFrame.path && path == 8, "aristas reales de la ruta");
        replay.seek(0);
        replay.expansion(true);
        const auto after = replay.frame();
        check(before.heading == after.heading && before.heap == after.heap, "retroceso y reproducción estable");
        check(!after.path, "la ruta final todavía no apareció");
    }
    AStarPlayback partial(input, TraceHeuristic::Zero, 2);
    AStarPlayback empty(input, TraceHeuristic::Zero, 0);
    check(partial.trace().partial() && partial.trace().size() == 2 && partial.outcome().cost == 8, "truncado conserva resultado");
    check(empty.trace().partial() && !empty.frame().event && empty.outcome().cost == 8, "almacenamiento cero");
    AStarPlayback blocked(makeSearchGrid(6, 5, 15, 17, 1, false), TraceHeuristic::Manhattan);
    check(blocked.outcome().status == AStarStatus::Unreachable, "muro real");
    AStarPlayback twoRows(makeSearchGrid(2, 2, 0, 17, 1, false), TraceHeuristic::Zero);
    check(twoRows.outcome().status == AStarStatus::Unreachable, "separación lógica en dos filas");
    input.destination = input.origin;
    AStarPlayback same(input, TraceHeuristic::Zero);
    check(same.outcome().cost == 0 && same.outcome().path.size() == 1, "origen y destino coincidentes");
}

void reopened() {
    AStarGraph graph(GraphDirection::Directed);
    for (const auto id : {"S", "A", "B", "G", "T"}) graph.addVertex(id);
    graph.addEdge("S", "A", 4); graph.addEdge("S", "B", 1); graph.addEdge("B", "A", 1); graph.addEdge("A", "G", 20);
    const auto inconsistent = [](const AStarGraph&, const std::string& id, const auto&) -> TX { return id == "B" ? 9 : 0; };
    SearchTrace transition(500);
    const auto result = AStarSearch::searchSnapshot(graph, std::string("S"), std::string("G"), inconsistent, transition);
    check(result.cost == 22, "admisible inconsistente");
    std::optional<Index> reopened;
    for (Index i{}; i < transition.size(); ++i) if (transition[i].kind == AStarEventKind::Reopened) reopened = i;
    check(reopened && transition[*reopened].neighbor == "A", "reapertura observada");
    SearchTrace stale(500);
    const auto absent = AStarSearch::searchSnapshot(graph, std::string("S"), std::string("T"), ZeroHeuristic{}, stale);
    check(absent.statistics.stale == 1 && absent.status == AStarStatus::Unreachable, "entrada obsoleta real");
    auto direct = makeClassicSearchGrid();
    AStarPlayback captured(direct, TraceHeuristic::Zero);
    direct.graph.clear();
    check(captured.outcome().cost == 8 && captured.source().graph.vertexCount() == 20, "captura independiente");
}
}

TX main() {
    playback();
    reopened();
    std::cout << "Verificaciones: " << checked << ", fallas: " << failed << '\n';
    return failed ? 1 : 0;
}
