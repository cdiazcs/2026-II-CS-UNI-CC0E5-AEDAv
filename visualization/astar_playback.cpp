#include "astar_playback.h"
#include "demo_scenes.h"
#include <sstream>

namespace aedav::visual {
namespace {

SearchInput grid(Size columns, Size rows, TX weight, std::string name, const auto& blocked, const auto& edge) {
    SearchInput input;
    input.uniformWeight = weight;
    input.source = std::move(name);
    input.origin = "0";
    input.destination = std::to_string(rows * columns - 1);
    const auto id = [&](Size x, Size y) { return std::to_string(y * columns + x); };
    for (Index y{}; y < rows; ++y) for (Index x{}; x < columns; ++x) {
        if (blocked(x, y)) continue;
        auto key = id(x, y);
        input.graph.addVertex(key, key, as<Ref>(y * columns + x));
        input.positions.emplace(std::move(key), Position{as<TX>(x), -as<TX>(y)});
    }
    for (Index y{}; y < rows; ++y) for (Index x{}; x < columns; ++x) {
        if (blocked(x, y)) continue;
        const auto from = id(x, y);
        if (x + 1 < columns && !blocked(x + 1, y) && edge(x, y, true)) input.graph.addEdge(from, id(x + 1, y), weight);
        if (y + 1 < rows && !blocked(x, y + 1) && edge(x, y, false)) input.graph.addEdge(from, id(x, y + 1), weight);
    }
    return input;
}

bool edgeBetween(const GraphSceneData& scene, const DrawEdge& e, std::string_view a, std::string_view b) {
    const auto& from = scene.vertices[e.source].value().id;
    const auto& to = scene.vertices[e.target].value().id;
    return (a == from && b == to) || (!scene.directed && a == to && b == from);
}

}

SearchInput makeClassicSearchGrid() {
    SearchInput input;
    input.uniformWeight = 1;
    input.source = "Cuadrícula clásica con muro";
    const auto key = [](TX id) { return std::to_string(id); };
    fillClassicAStarGrid(input.graph, key);
    for (TX id{}; id < 20; ++id) input.positions.emplace(key(id), Position{id % 5, -(id / 5)});
    input.origin = "0";
    input.destination = "4";
    return input;
}

SearchInput makeSearchGrid(Size columns, Size rows, Size density, Size seed, TX weight, bool connected) {
    if (columns < 2 || rows < 2 || columns > 100 || rows > 100 || density > 90 || weight < 1 || weight > 1000)
        throw std::invalid_argument("Dimensiones, densidad o peso de cuadrícula fuera de límites.");
    std::mt19937_64 random(seed);
    std::vector<bool> walls(columns * rows);
    for (Index y{}; y < rows; ++y) for (Index x{}; x < columns; ++x) {
        const bool corridor = y == 0 || x == columns - 1;
        walls[y * columns + x] = connected ? !corridor && random() % 100 < density :
            y == rows / 2 || (random() % 100 < density);
    }
    walls.front() = walls.back() = false;
    return grid(columns, rows, weight, connected ? "Cuadrícula con corredor" : "Cuadrícula separada por un muro",
                [&](Size x, Size y) { return walls[y * columns + x]; },
                [&](Size, Size row, bool horizontal) { return connected || horizontal || row + 1 != rows / 2; });
}

std::string_view heuristicName(TraceHeuristic heuristic) {
    switch (heuristic) {
        case TraceHeuristic::Zero: return "Zero";
        case TraceHeuristic::Euclidean: return "Euclidiana";
        case TraceHeuristic::Manhattan: return "Manhattan";
    }
    return {};
}

std::string_view eventName(AStarEventKind event) {
    switch (event) {
        using enum AStarEventKind;
        case Started: return "Inicio";
        case Discovered: return "Vértice descubierto";
        case Popped: return "Extracción del Heap";
        case Expanded: return "Expansión";
        case Examined: return "Arista examinada";
        case Relaxed: return "Relajación";
        case Rejected: return "Arista rechazada";
        case Stale: return "Entrada obsoleta";
        case Reopened: return "Vértice reabierto";
        case Goal: return "Destino alcanzado";
        case Path: return "Camino reconstruido";
        case Failed: return "Búsqueda sin ruta";
        case Completed: return "Búsqueda finalizada";
    }
    return {};
}

bool verifyRoute(const SearchInput& input, const SearchResult& result) {
    if (!result.found()) return !result.cost && result.path.empty();
    if (!result.cost || result.path.empty() || result.path[0].value() != input.origin ||
        result.path[result.path.size() - 1].value() != input.destination ||
        !input.graph.containsVertex(input.origin) || !input.graph.containsVertex(input.destination)) return false;
    TX total{};
    for (Index i = 1; i < result.path.size(); ++i) {
        const auto neighbors = input.graph.neighbors(result.path[i - 1].value());
        std::optional<TX> weight;
        for (const auto& item : neighbors)
            if (item.value().destination == result.path[i].value()) weight = item.value().weight;
        if (!weight) return false;
        const auto sum = astar_detail::add(total, *weight);
        if (!sum) return false;
        total = *sum;
    }
    return total == *result.cost;
}

AStarPlayback::AStarPlayback(SearchInput source, TraceHeuristic mode, Size limit)
    : input(std::move(source)), heuristic(mode), events(limit), result(runSearch(input, mode, events)),
      base(input.positions.empty() ? projectGraph(input.graph) : projectGraph(input.graph, [&](const auto& v, Index, Size) {
          const auto p = input.positions.at(v.id());
          return Position{p.x * 100, p.y * 100};
      })) {
    for (Index i{}; i < base.vertices.size(); ++i) {
        auto& vertex = base.vertices[i].value();
        if (vertex.id == input.origin) vertex.role = vertex.id == input.destination ? VertexRole::Both : VertexRole::Origin;
        else if (vertex.id == input.destination) vertex.role = VertexRole::Destination;
    }
    seek(0);
}

void AStarPlayback::apply(const AStarEvent<std::string, TX>& event) {
    using enum AStarEventKind;
    if (event.heap) heap = *event.heap;
    if (event.kind == Stale) ++stale;
    if (event.kind == Path) showPath = true;
    if (event.kind == Relaxed || event.kind == Discovered) {
        const auto& id = event.neighbor ? event.neighbor : event.vertex;
        records[*id] = {*event.g, *event.h, *event.f, event.predecessor, true, false};
    } else if (event.kind == Popped || event.kind == Expanded || event.kind == Goal) {
        const auto found = records.find(*event.vertex);
        if (found != records.end() && found->second.g == event.g) {
            found->second.open = false;
            if (event.kind != Popped) found->second.expanded = event.kind == Expanded;
        }
    }
}

void AStarPlayback::seek(Index target) {
    if (!events.size()) return;
    target = std::min(target, events.size() - 1);
    if (target + 1 < applied) {
        records.clear(); applied = heap = stale = 0; showPath = false;
    }
    while (applied <= target) apply(events[applied++]);
}

void AStarPlayback::expansion(bool forward) {
    if (forward) {
        for (Index i = index() + 1; i < events.size(); ++i)
            if (events[i].kind == AStarEventKind::Expanded) { seek(i); return; }
        seek(events.size());
    } else {
        for (Index i = index(); i > 0; --i)
            if (events[i - 1].kind == AStarEventKind::Expanded) { seek(i - 1); return; }
        seek(0);
    }
}

TraceFrame AStarPlayback::frame() const {
    TraceFrame data;
    data.scene = base;
    data.heap = heap;
    data.stale = stale;
    data.path = showPath;
    if (applied) data.event = events[index()];
    data.discovered = records.size();
    for (const auto& [key, record] : records) {
        data.expanded += record.expanded;
        if (record.expanded && data.expandedIds.size() < 12) data.expandedIds.push_back(key);
        if (record.open) data.open.emplace_back(key, record);
    }
    // Esta tabla ordena prioridades vigentes, sin reproducir el arreglo ni los empates del Heap.
    std::ranges::sort(data.open, [](const auto& a, const auto& b) {
        return std::tuple(a.second.f, -a.second.g, a.first) < std::tuple(b.second.f, -b.second.g, b.first);
    });
    for (Index i{}; i < data.scene.vertices.size(); ++i) {
        auto& vertex = data.scene.vertices[i].value();
        const auto record = records.find(vertex.id);
        if (record != records.end()) vertex.role = record->second.open ? VertexRole::Pending :
            record->second.expanded ? VertexRole::Expanded : VertexRole::Normal;
        if (showPath) for (const auto& node : result.path)
            if (vertex.id == node.value()) { vertex.role = VertexRole::Route; break; }
        if (data.event && data.event->vertex == vertex.id && data.event->kind != AStarEventKind::Started &&
            vertex.role != VertexRole::Route) vertex.role = VertexRole::Current;
        if (vertex.id == input.origin) vertex.role = vertex.id == input.destination ? VertexRole::Both : VertexRole::Origin;
        else if (vertex.id == input.destination) vertex.role = VertexRole::Destination;
    }
    for (Index j{}; j < data.scene.edges.size(); ++j) {
        auto& edge = data.scene.edges[j].value();
        edge.examined = data.event && data.event->vertex && data.event->neighbor &&
            data.event->kind != AStarEventKind::Started &&
            edgeBetween(data.scene, edge, *data.event->vertex, *data.event->neighbor);
        if (showPath) for (Index i = 1; i < result.path.size(); ++i)
            if (edgeBetween(data.scene, edge, result.path[i - 1].value(), result.path[i].value())) {
                edge.route = true;
                break;
            }
    }
    std::ostringstream text;
    text << heuristicName(heuristic) << " · " << input.origin << " → " << input.destination << " · ";
    if (data.event) text << index() + 1 << '/' << events.size() << ' ' << eventName(data.event->kind);
    else text << "Traza vacía";
    if (events.partial()) text << " · traza parcial";
    text << "\nPendientes " << data.open.size() << " · expandidos actuales " << data.expanded << " · Heap " << data.heap;
    if (data.event) {
        const auto& e = *data.event;
        if (e.vertex) text << "\nActual " << *e.vertex;
        if (e.neighbor && e.kind != AStarEventKind::Started) text << " · vecino " << *e.neighbor;
        if (e.g) text << " · g " << *e.g;
        if (e.h) text << " · h " << *e.h;
        if (e.f) text << " · f " << *e.f;
    }
    text << "\nResultado final: " << statusLabel(result.status);
    if (result.cost) text << " · coste " << *result.cost;
    data.heading = std::move(text).str();
    return data;
}

}
