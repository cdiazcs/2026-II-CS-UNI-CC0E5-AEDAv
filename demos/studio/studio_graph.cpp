#include "studio_graph.h"
#include "../../utilities/persistence/graph_persistence.h"
#include "../../utilities/side_by_side.h"
#include "../../utilities/ansi_style.h"
#include "../../visualization/demo_scenes.h"
#include "../../visualization/viewer.h"
#ifdef AEDAV_WITH_VTK
#include "../../visualization/vtk_scene.h"
#endif
#include <iomanip>
#include <map>
#include <set>
#include <utility>

namespace aedav::studio {
namespace {

using namespace aedav::visual;
constexpr Size PageSize = 8;

std::string display(std::string_view text) {
    for (const Char glyph : text)
        if (as<Byte>(glyph) < 32 || glyph == 127) return escapedBytes(text);
    return std::string(text);
}

std::string endpoint(const DrawVertex& vertex) { return display(vertex.id); }
std::string direction(bool directed) { return directed ? "Dirigido" : "No dirigido"; }

GraphModel fixture(Index kind) {
    if (kind == 1) return exampleGraph();
    GraphModel graph(kind == 5 || kind == 6 ? GraphDirection::Directed : GraphDirection::Undirected);
    if (kind == 7) return graph;
    const Size count = kind == 6 ? 9 : kind == 8 ? 1 : 5;
    for (Index i{}; i < count; ++i)
        graph.addVertex(std::string(1, as<Char>('A' + i)), "Nodo " + std::to_string(i), as<Ref>(i) - 3);
    const auto edge = [&](Index a, Index b, TX weight) {
        graph.addEdge(std::string(1, as<Char>('A' + a)), std::string(1, as<Char>('A' + b)), weight);
    };
    if (kind == 8) return graph;
    if (kind == 2) { edge(0, 1, 0); edge(1, 2, 3); edge(2, 4, 2); }
    else if (kind == 3) edge(0, 1, 4);
    else if (kind == 4) { edge(0, 4, 7); edge(2, 3, 2); }
    else if (kind == 5) {
        for (Index i{}; i < count; ++i)
            for (Index j{}; j < count; ++j)
                if (i != j) edge(i, j, as<TX>((i + j) % 5));
    } else {
        for (Index i{}; i < count; ++i) {
            if (i % 3 != 2) edge(i, i + 1, 1);
            if (i + 3 < count) edge(i, i + 3, 1);
        }
    }
    return graph;
}

struct GridPosition {
    const std::map<GraphModel::Id, Position>& coordinates;

    Position operator()(const auto& vertex, Index index, Size count) const {
        if (const auto found = coordinates.find(vertex.id()); found != coordinates.end()) return found->second;
        const Size columns = count <= 4 ? 2 : 3;
        return {as<TX>(index % columns) * 100, -as<TX>(index / columns + (coordinates.empty() ? 0 : 3)) * 100};
    }
};

class GraphLab : public GraphWorkspace {
    SessionFiles& files;
    GraphModel graph = fixture(1);
    GraphLayout layout = GraphLayout::Circle;
    std::map<GraphModel::Id, Position> coordinates;
    std::string selected, validation = "sin ejecutar";
    Index first{}, column{};
    Size version{};
    fs::path path;
    std::optional<GraphModel> saved, restored;
    std::vector<Lines> results;
    Lines capturedFile;

    GraphSceneData scene(const GraphModel& copy) const {
        return layout == GraphLayout::Grid ? projectGraph(copy, GridPosition{coordinates}) : projectGraph(copy);
    }

    void changed() {
        if (!selected.empty() && !graph.containsVertex(selected)) selected.clear();
        first = std::min(first, graph.vertexCount() ? ((graph.vertexCount() - 1) / PageSize) * PageSize : Size{});
        column = std::min(column, graph.vertexCount() ? ((graph.vertexCount() - 1) / PageSize) * PageSize : Size{});
        const auto error = validateGraph(graph);
        validation = error.empty() ? "OK" : error;
    }

    Message persistence(Action action, std::string_view argument) {
        if (action == Action::GraphPersistErrors) {
            auto target = fixture(2);
            auto [ok, rows] = rejectedLoads(files,
                {{"Inexistente", {}, PersistenceStatus::OpenError},
                 {"Corrupto", "GRAPH 0", PersistenceStatus::FormatError},
                 {"Truncado", "GRAPH 1\nDIRECTED 1\nVERTICES 1\n[", PersistenceStatus::FormatError},
                 {"Vértice repetido", "GRAPH 1\nDIRECTED 1\nVERTICES 2\n[(\"A\":(\"a\",1)),(\"A\":(\"b\",2))]\nEDGES 0\n[]", PersistenceStatus::FormatError},
                 {"Extremo inexistente", "GRAPH 1\nDIRECTED 1\nVERTICES 1\n[(\"A\":(\"a\",1))]\nEDGES 1\n[((\"A\":\"B\"),0)]", PersistenceStatus::FormatError}},
                [&] { return graphRecords(target); }, [&](const auto& input) { return GraphPersistence::load(target, input); });
            results = std::move(rows);
            return {ok ? Status::Pass : Status::Fail, "Archivos inválidos evaluados sobre un destino poblado."};
        }
        if (action == Action::RoundTrip) {
            using Clock = std::chrono::steady_clock;
            path = files.file("graph-roundtrip.graph");
            capturedFile.clear();
            results.clear();
            saved.emplace(graph.snapshot());
            restored.reset();
            auto target = fixture(2);
            const auto start = Clock::now();
            const auto written = GraphPersistence::save(*saved, path);
            const auto savedAt = Clock::now();
            if (!written) return {Status::Fail, statusText(written)};
            capturedFile = inspectFile(path);
            const auto reading = Clock::now();
            const auto loaded = GraphPersistence::load(target, path);
            const auto end = Clock::now();
            if (!loaded) return {Status::Fail, statusText(loaded)};
            restored.emplace(std::move(target));
            const auto isolated = [](const GraphModel& stable) {
                Size count{};
                for (const auto& vertex : stable)
                    count += !stable.outDegree(vertex.id()) && !stable.inDegree(vertex.id());
                return count;
            };
            const bool same = graphRecords(*saved) == graphRecords(*restored);
            const bool valid = validateGraph(*saved).empty() && validateGraph(*restored).empty();
            const auto micros = [](auto elapsed) {
                return std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()) + " µs";
            };
            results = {{"Dato", "Original", "Recuperado"},
                {"Vértices", std::to_string(saved->vertexCount()), std::to_string(restored->vertexCount())},
                {"Aristas", std::to_string(saved->edgeCount()), std::to_string(restored->edgeCount())},
                {"Dirección", direction(saved->direction() == GraphDirection::Directed), direction(restored->direction() == GraphDirection::Directed)},
                {"Aislados", std::to_string(isolated(*saved)), std::to_string(isolated(*restored))},
                {"Guardado", micros(savedAt - start)}, {"Lectura", micros(end - reading)},
                {"Registros, referencias y pesos", same ? "OK" : "FAIL"}, {"Validador", valid ? "OK" : "FAIL"}};
            return {same && valid ? Status::Pass : Status::Fail, "Round-trip GRAPH contra una instancia independiente."};
        }
        if (!argument.empty()) path = fs::path(argument);
        else if (path.empty() || action == Action::Write) path = files.file("graph.graph");
        if (action == Action::Inspect) return {Status::Info, "Inspector de archivo actualizado."};
        const auto start = std::chrono::steady_clock::now();
        const auto result = action == Action::Read ? GraphPersistence::load(graph, path) :
            argument.empty() ? GraphPersistence::save(graph, path) : GraphPersistence::saveNew(graph, path);
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
        if (result && action == Action::Read) { ++version; coordinates.clear(); changed(); }
        std::string message = statusText(result) + " · " + std::to_string(elapsed.count()) + " µs · " +
            std::to_string(graph.vertexCount()) + " vértices / " + std::to_string(graph.edgeCount()) + " aristas";
        if (result.error) message += " · " + result.error.message();
        return {result ? Status::Pass : Status::Fail, std::move(message)};
    }

public:
    explicit GraphLab(SessionFiles& files) : files(files) {}

    GraphModel snapshot() const override { return graph.snapshot(); }
    Size revision() const override { return version; }

    Preview view() const override {
        const auto copy = graph.snapshot();
        auto data = scene(copy);
        auto picture = graphPresentation(data, layout, selected, first, column);
        Preview output;
        output.diagram = std::move(picture.diagram);
        output.detail = std::move(picture.detail);
        output.inspector = std::move(picture.inspector);
        output.matrix = std::move(picture.matrix);
        if (layout == GraphLayout::Grid)
            output.detail.insert(output.detail.begin() + 1, coordinates.empty()
                ? "Cuadrícula por orden visual, sin coordenadas espaciales." : "Coordenadas del escenario; vértices añadidos se ubican en celdas visuales.");
        std::vector<bool> incident(data.vertices.size());
        for (const auto& item : data.edges) {
            const auto& edge = item.value();
            incident[edge.source] = incident[edge.target] = true;
        }
        output.metrics = {{"Vértices", std::to_string(copy.vertexCount())}, {"Aristas", std::to_string(copy.edgeCount())},
                          {"Dirección", direction(data.directed)}, {"Aislados", std::to_string(std::ranges::count(incident, false))},
                          {"Validador", validation}};
        output.file = saved && !capturedFile.empty() ? capturedFile : path.empty() ? Lines{} : inspectFile(path);
        output.results = results;
        if (saved && restored) {
            const auto a = graphPresentation(scene(*saved), layout);
            const auto b = graphPresentation(scene(*restored), layout);
            output.compare = true;
            output.diagram = a.diagram;
            output.comparison = b.diagram;
            output.detail = a.detail;
            output.comparisonFallback = b.detail;
            output.matrix = a.matrix;
            output.comparisonTable = b.matrix;
        }
        return output;
    }

    Message execute(Action action, std::string_view argument) override {
        if (action == Action::Read || action == Action::Write || action == Action::Inspect ||
            action == Action::RoundTrip || action == Action::GraphPersistErrors) {
            if (action != Action::RoundTrip) { saved.reset(); restored.reset(); results.clear(); }
            return persistence(action, argument);
        }
        if (action == Action::VTK) {
#ifdef AEDAV_WITH_VTK
            try { viewGraphScene(scene(graph.snapshot()), "AEDAv | Grafo actual"); }
            catch (const VTKInteractiveUnavailable& error) { return {Status::Skip, error.what()}; }
            return {Status::Pass, "Visor del grafo actual cerrado."};
#else
            return {Status::Skip, "VTK no disponible."};
#endif
        }
        if (action == Action::GraphNextPage) {
            const Size count = graph.vertexCount();
            if (layout == GraphLayout::Matrix && column + PageSize < count) column += PageSize;
            else { column = 0; first = first + PageSize < count ? first + PageSize : 0; }
            return {Status::Info, "Página de vértices actualizada."};
        }
        std::istringstream input{std::string(argument)};
        const auto end = [&] { input >> std::ws; return input.eof(); };
        Index choice{};
        if (action == Action::GraphLayout) {
            if (!(input >> choice) || !end() || choice < 1 || choice > 4)
                return {Status::Warning, "Vista inválida."};
            layout = GraphLayout(choice - 1);
            first = column = 0;
            return {Status::Info, "Vista actualizada."};
        }
        if (action == Action::GraphFixture) {
            if (!(input >> choice) || !end() || choice < 1 || choice > 8)
                return {Status::Warning, "Escenario inválido."};
            graph = fixture(choice);
            ++version;
            selected.clear(); coordinates.clear();
            if (choice == 6) for (Index i{}; i < 9; ++i)
                coordinates.emplace(std::string(1, as<Char>('A' + i)), Position{as<TX>(i % 3) * 100, -as<TX>(i / 3) * 100});
            saved.reset(); restored.reset(); results.clear(); path.clear(); first = column = 0;
            changed();
            return {Status::Info, "Escenario cargado."};
        }
        if (action == Action::Validate) {
            changed();
            return {validation == "OK" ? Status::Pass : Status::Fail, "Validador: " + validation};
        }
        std::string id, destination, value;
        Ref ref{};
        TX weight{};
        if (!(input >> std::quoted(id)) || id.empty() || id.size() > 128)
            return {Status::Warning, "Identificador inválido."};
        if (action == Action::GraphVertex) {
            if (!end() || !graph.containsVertex(id)) return {Status::Warning, "Vértice inexistente o entrada inválida."};
            selected = id;
            Index index{};
            const auto stable = graph.snapshot();
            for (const auto& vertex : stable) {
                if (vertex.id() == selected) { first = (index / PageSize) * PageSize; column = 0; break; }
                ++index;
            }
            saved.reset(); restored.reset(); results.clear();
            return {Status::Info, "Inspector actualizado."};
        }
        bool ok{};
        if (action == Action::GraphAddVertex) {
            if (!(input >> std::quoted(value) >> ref) || !end() || value.size() > 1024)
                return {Status::Warning, "Use identificador, valor entre comillas y referencia entera."};
            ok = graph.addVertex(id, value, ref);
        } else if (action == Action::GraphRemoveVertex) {
            if (!end()) return {Status::Warning, "Use un solo identificador."};
            ok = graph.removeVertex(id);
            if (ok) coordinates.erase(id);
        } else {
            if (!(input >> std::quoted(destination)) || destination.empty())
                return {Status::Warning, "Falta el extremo de la arista."};
            if (action == Action::GraphAddEdge) {
                if (!(input >> weight) || weight < 0 || !end())
                    return {Status::Warning, "Peso entero no negativo requerido."};
                ok = graph.addEdge(id, destination, weight);
            } else {
                if (!end()) return {Status::Warning, "Use solo los dos extremos."};
                ok = graph.removeEdge(id, destination);
            }
        }
        if (!ok) return {Status::Warning, "Operación rechazada por Graph (duplicado, lazo o elemento inexistente)."};
        ++version;
        saved.reset(); restored.reset(); results.clear();
        changed();
        return {validation == "OK" ? Status::Pass : Status::Fail, "Mutación aplicada · validador: " + validation};
    }
};

}

GraphPresentation graphPresentation(const aedav::visual::GraphSceneData& data, GraphLayout layout,
                                    std::string_view selected, Index first, Index column) {
    GraphPresentation result;
    constexpr std::string_view labels[]{"Circular", "Cuadrícula", "Matriz", "Lista de adyacencia"};
    result.detail.push_back(std::string(labels[std::to_underlying(layout)]));
    const Size n = data.vertices.size();
    if (!n) { result.detail.push_back("Grafo vacío."); return result; }
    first = std::min(first, n - 1);
    const Size last = std::min(n, first + PageSize);
    column = std::min(column, n - 1);
    const Size columnEnd = std::min(n, column + PageSize);
    if (n > PageSize) result.detail.push_back("Vértices " + std::to_string(first + 1) + "–" + std::to_string(last) +
                                               " de " + std::to_string(n));
    std::vector<Lines> adjacent(last - first), incoming(last - first);
    std::vector<Size> in(n), out(n);
    std::optional<Index> focus;
    for (Index i{}; i < n; ++i) if (data.vertices[i].value().id == selected) focus = i;
    std::vector<Lines> cells(last - first, Lines(columnEnd - column, "—"));
    VisualGraph drawing;
    drawing.directed = data.directed;
    drawing.directionalArrows = true;
    const auto vertex = [&](Index index) -> const auto& { return data.vertices[index].value(); };
    const auto visible = [&](Index i) { return i >= first && i < last; };
    Lines connections;
    std::vector<VisualEdge> candidates;
    const bool draw = layout == GraphLayout::Circle || layout == GraphLayout::Grid;
    std::set<std::pair<Index, Index>> edges;
    if (draw) for (const auto& item : data.edges)
        if (visible(item.value().source) && visible(item.value().target))
            edges.emplace(item.value().source, item.value().target);
    for (const auto& item : data.edges) {
        const auto& e = item.value();
        const bool marked = focus && (*focus == e.source || *focus == e.target);
        ++out[e.source]; ++in[e.target];
        if (!data.directed) { ++out[e.target]; ++in[e.source]; }
        const auto entry = [&](Index from, Index to) {
            if (visible(from) && adjacent[from - first].size() < 12)
                adjacent[from - first].push_back(endpoint(vertex(to)) + " (" + e.weight + ")");
            if (data.directed && visible(to) && incoming[to - first].size() < 12)
                incoming[to - first].push_back(endpoint(vertex(from)) + " (" + e.weight + ")");
            if (visible(from) && to >= column && to < columnEnd) cells[from - first][to - column] = e.weight;
        };
        entry(e.source, e.target);
        if (!data.directed) entry(e.target, e.source);
        const auto label = endpoint(vertex(e.source)) + (data.directed ? " → " : " ─ ") +
                           endpoint(vertex(e.target)) + " (" + e.weight + ")";
        if ((visible(e.source) || visible(e.target)) && connections.size() < 24)
            connections.push_back((marked ? "* " : "") + label);
        if (marked && result.inspector.size() < 24) result.inspector.push_back(label);
        if (draw && visible(e.source) && visible(e.target)) {
            // Las recíprocas tienen dos entradas en la leyenda; el trazado comparte el mismo espacio.
            const bool reciprocal = data.directed && edges.contains({e.target, e.source});
            candidates.push_back({as<TX>(e.source), as<TX>(e.target), VisualEdgeRole::Structural,
                                     reciprocal ? std::string{} : e.weight, marked, reciprocal, e.examined, e.route});
        }
    }
    if (focus) {
        const auto& v = vertex(*focus);
        result.inspector.insert(result.inspector.begin(), {endpoint(v) + " · " + display(v.value) +
            " · Ref " + std::to_string(v.ref), data.directed ?
            "Salida " + std::to_string(out[*focus]) + " · Entrada " + std::to_string(in[*focus]) :
            "Grado " + std::to_string(out[*focus])});
        if (result.inspector.size() == 2) result.inspector.push_back("Sin conexiones.");
    }

    if (layout == GraphLayout::Matrix) {
        result.detail.push_back(std::string(data.directed ? "Fila origen → columna destino." : "Matriz simétrica.") +
                                " 0 es un peso; — indica ausencia.");
        if (n > PageSize)
            result.detail.push_back("Columnas " + std::to_string(column + 1) + "–" + std::to_string(columnEnd));
        result.matrix.push_back({"ID"});
        for (Index i = column; i < columnEnd; ++i) result.matrix.front().push_back(endpoint(vertex(i)));
        for (Index i = first; i < last; ++i) {
            auto row = std::move(cells[i - first]);
            row.insert(row.begin(), endpoint(vertex(i)));
            result.matrix.push_back(std::move(row));
        }
    } else if (layout == GraphLayout::List) {
        for (Index i = first; i < last; ++i) {
            std::string row = endpoint(vertex(i)) + (data.directed ? " → " : " ─ ");
            for (const auto& neighbor : adjacent[i - first]) row += neighbor + "  ";
            if (!out[i]) row += "sin vecinos";
            if (out[i] > adjacent[i - first].size()) row += "…";
            result.detail.push_back(std::move(row));
            if (data.directed && !incoming[i - first].empty()) {
                std::string entrance = endpoint(vertex(i)) + " ← ";
                for (const auto& neighbor : incoming[i - first]) entrance += neighbor + "  ";
                if (in[i] > incoming[i - first].size()) entrance += "…";
                result.detail.push_back(std::move(entrance));
            }
        }
    } else {
        TX minX = vertex(first).position.x, maxX = minX, minY = vertex(first).position.y, maxY = minY;
        for (Index i = first; i < last; ++i) {
            const auto& pos = vertex(i).position;
            minX = std::min(minX, pos.x); maxX = std::max(maxX, pos.x);
            minY = std::min(minY, pos.y); maxY = std::max(maxY, pos.y);
        }
        for (Index i = first; i < last; ++i) {
            const auto& v = vertex(i);
            auto label = endpoint(v);
            if (label.size() > 6) label = "#" + std::to_string(i + 1);
            label = (i == focus ? "*[" : "[") + label + "]";
            if (v.role != VertexRole::Normal) {
                auto mark = [&](std::string_view prefix, Color color) { label = styled(std::string(prefix) + label).add(color).str(); };
                if (v.role == VertexRole::Origin) mark("O", Color::BrightGreen);
                else if (v.role == VertexRole::Destination) mark("D", Color::BrightRed);
                else if (v.role == VertexRole::Both) mark("O/D", Color::BrightGreen);
                else if (v.role == VertexRole::Route) mark("+", Color::BrightGreen);
                else if (v.role == VertexRole::Current) mark("!", Color::BrightYellow);
                else if (v.role == VertexRole::Pending) mark("?", Color::BrightBlue);
                else mark("×", Color::BrightBlack);
            } else if (i == focus) label = styled(label).bright_yellow().str();
            drawing.nodes.push_back({as<TX>(i), std::move(label),
                as<TX>(44 * (TXX{v.position.x} - minX) / std::max<TXX>(1, TXX{maxX} - minX)),
                as<TX>(10 * (TXX{maxY} - v.position.y) / std::max<TXX>(1, TXX{maxY} - minY))});
            result.detail.push_back(endpoint(v) + " " + display(v.value) +
                (endpoint(v).size() > 6 ? " (#" + std::to_string(i + 1) + ")" : ""));
        }
        bool routedInLegend{};
        for (auto& edge : candidates) {
            const auto& a = drawing.nodes[as<Index>(edge.from_id) - first].value();
            const auto& b = drawing.nodes[as<Index>(edge.to_id) - first].value();
            bool obstructed{};
            if (a.y == b.y) {
                for (const auto& item : drawing.nodes) {
                    const auto& node = item.value();
                    if (node.y == a.y && node.x > std::min(a.x, b.x) && node.x < std::max(a.x, b.x))
                        obstructed = true;
                }
            }
            // Evita que una arista horizontal parezca conectar un vértice intermedio.
            if (obstructed) routedInLegend = true;
            else drawing.edges.push_back(std::move(edge));
        }
        result.diagram = console_lines(drawing);
        if (routedInLegend) result.detail.push_back("Algunas conexiones se muestran únicamente en la leyenda.");
        result.detail.insert(result.detail.end(), connections.begin(), connections.end());
        if (connections.size() == 24) result.detail.push_back("Leyenda limitada; use la lista o el inspector.");
    }
    return result;
}

std::unique_ptr<GraphWorkspace> makeGraphLab(SessionFiles& files) {
    return std::make_unique<GraphLab>(files);
}

}
