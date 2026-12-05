#include "studio_astar.h"
#include "../../utilities/persistence/graph_persistence.h"
#include "../../visualization/demo_scenes.h"
#ifdef AEDAV_WITH_VTK
#include "../../visualization/viewer.h"
#include "../../visualization/vtk_scene.h"
#endif
#include <iomanip>

namespace aedav::studio {
namespace {

using namespace aedav::visual;

void defaultEndpoints(SearchInput& input) {
    input.origin.clear();
    input.destination.clear();
    for (const auto& vertex : input.graph) {
        if (input.origin.empty()) input.origin = vertex.id();
        input.destination = vertex.id();
    }
}

Preview tracePanel(const AStarPlayback& playback) {
    const auto frame = playback.frame();
    const auto& trace = playback.trace();
    const auto& result = playback.outcome();
    Preview view;
    Index first{};
    if (frame.event && frame.event->vertex) {
        for (Index i{}; i < frame.scene.vertices.size(); ++i)
            if (frame.scene.vertices[i].value().id == *frame.event->vertex) first = (i / 8) * 8;
    }
    const auto drawing = graphPresentation(frame.scene, playback.source().positions.empty() ?
        GraphLayout::Circle : GraphLayout::Grid, {}, first);
    view.diagram = drawing.diagram;
    view.detail = {"A* · Reproducción", playback.source().source};
    std::istringstream lines(frame.heading);
    for (std::string line; std::getline(lines, line);) view.detail.push_back(std::move(line));
    if (!frame.expandedIds.empty()) {
        std::string expanded = "Expandidos:";
        for (const auto& id : frame.expandedIds) expanded += " " + id;
        if (frame.expanded > frame.expandedIds.size()) expanded += " …";
        view.detail.push_back(std::move(expanded));
    }
    view.detail.push_back("O origen · D destino · ! actual · ? pendiente · × expandido · + ruta");
    view.detail.insert(view.detail.end(), drawing.detail.begin(), drawing.detail.end());
    view.metrics = {{"Entradas físicas", std::to_string(frame.heap)}, {"Pendientes lógicos", std::to_string(frame.open.size())},
        {"Expandidos vigentes", std::to_string(frame.expanded)}, {"Obsoletas vistas", std::to_string(frame.stale)},
        {"Eventos almacenados / emitidos", std::to_string(trace.size()) + " / " + std::to_string(trace.total())},
        {"Expansiones totales", std::to_string(result.statistics.expanded)}, {"Relajaciones", std::to_string(result.statistics.relaxed)},
        {"Inserciones Heap", std::to_string(result.statistics.inserted)}, {"Extracciones", std::to_string(result.statistics.popped)},
        {"Máximo Heap", std::to_string(result.statistics.peak)}};
    if (frame.event) {
        const auto& e = *frame.event;
        const auto number = [](auto value) { return value ? std::to_string(*value) : "—"; };
        view.inspector = {e.vertex.value_or("—") + " · vecino " + e.neighbor.value_or("—"),
            "Peso " + number(e.weight) + " · g anterior " + number(e.oldG) + " · g " + number(e.g) +
            " · h " + number(e.h) + " · f " + number(e.f),
            "Predecesor propuesto " + e.predecessor.value_or("—")};
        if (!e.reason.empty()) view.inspector.emplace_back(e.reason);
    }
    view.results = {{"Pendiente lógico", "g", "h", "f", "Predecesor"}};
    for (Index i{}; i < std::min<Size>(12, frame.open.size()); ++i) {
        const auto& [key, record] = frame.open[i];
        view.results.push_back({key, std::to_string(record.g), std::to_string(record.h),
            std::to_string(record.f), record.predecessor.value_or("—")});
    }
    if (frame.open.size() > 12) view.detail.push_back("Tabla limitada a 12 prioridades vigentes.");
    if ((frame.path || trace.partial()) && result.found()) {
        std::string path = frame.path ? "Ruta:" : "Ruta final fuera de la traza parcial:";
        for (Index i{}; i < result.path.size(); ++i) {
            const auto& key = result.path[i].value();
            if (i) for (const auto& edge : playback.source().graph.neighbors(result.path[i - 1].value()))
                if (edge.value().destination == key) path += " ─" + std::to_string(edge.value().weight) + "→";
            path += " " + key;
        }
        view.detail.push_back(std::move(path));
    }
    return view;
}

}

AStarLab::AStarLab(SessionFiles& files, const GraphWorkspace& graph, bool classic)
    : files(files), workspace(graph) {
    if (classic) { input = makeClassicSearchGrid(); mode = TraceHeuristic::Manhattan; }
    else current();
    (void)search();
}

void AStarLab::current() {
    input = SearchInput();
    input.graph = workspace.snapshot();
    version = workspace.revision();
    input.source = "Captura de Graph Studio, revisión " + std::to_string(*version);
    defaultEndpoints(input);
    mode = TraceHeuristic::Zero;
}

Message AStarLab::search() {
    playing = false;
    benchmark.reset();
    const auto start = std::chrono::steady_clock::now();
    playback = std::make_unique<AStarPlayback>(input, mode, limit);
    rebuildMicros = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    const auto& result = playback->outcome();
    const bool normal = result.found() || result.status == AStarStatus::Unreachable;
    lastSearch = {normal && verifyRoute(input, result) ? Status::Pass : Status::Warning,
            std::string(statusLabel(result.status)) + (result.cost ? " · coste " + std::to_string(*result.cost) : "")};
    return lastSearch;
}

Preview AStarLab::view() const {
    if (benchmark) return *benchmark;
    auto panel = tracePanel(*playback);
    panel.metrics.push_back({"Captura, búsqueda, traza y proyección (µs)", std::to_string(rebuildMicros)});
    panel.detail.push_back("Opción Reproducir o P · Espacio/→ siguiente · ← anterior · V visor");
    if (version && *version != workspace.revision())
        panel.detail.push_back("Captura anterior: Graph Studio cambió después de esta búsqueda.");
    if (playing) panel.detail.push_back("Reproducción activa · " + std::to_string(delay) + " ms por evento");
    return panel;
}

Message AStarLab::execute(Action action, std::string_view argument) {
    if (action != Action::AStarPlay) benchmark.reset();
    std::istringstream parameters{std::string(argument)};
    const auto end = [&] { parameters >> std::ws; return parameters.eof(); };
    switch (action) {
        case Action::AStarCurrent: current(); return search();
        case Action::AStarFixture: {
            Size choice{};
            if (!(parameters >> choice) || !end() || choice < 1 || choice > 7)
                return {Status::Warning, "Escenario inválido."};
            version.reset();
            input = SearchInput();
            mode = TraceHeuristic::Zero;
            if (choice == 1) { input.graph = aedav::visual::exampleGraph(); input.origin = "A"; input.destination = "C"; input.source = "Ejemplo dirigido"; }
            else if (choice == 2 || choice == 7) {
                input.graph.addVertex("A"); input.graph.addVertex("B"); input.graph.addVertex("C"); input.graph.addVertex("D");
                input.graph.addEdge("A", "B", 1); input.graph.addEdge("B", "D", 1);
                input.graph.addEdge("A", "C", 1); input.graph.addEdge("C", "D", 1);
                input.origin = "A"; input.destination = "D";
                input.source = choice == 7 ? "Caminos de igual coste" : "Ejemplo no dirigido";
            } else if (choice >= 3 && choice <= 5) {
                input = choice == 4 ? makeClassicSearchGrid() : makeSearchGrid(6, 5, 0, 17, 1, choice == 3);
                mode = TraceHeuristic::Manhattan;
            } else {
                input.graph.addVertex("A"); input.graph.addVertex("B"); input.graph.addVertex("C");
                input.graph.addEdge("A", "B", 0); input.graph.addEdge("B", "C", 0);
                input.origin = "A"; input.destination = "C"; input.source = "Aristas de peso cero";
            }
            return search();
        }
        case Action::AStarGrid:
        case Action::AStarBenchmark: {
            Size columns{}, rows{}, density{}, seed{}, repetitions{3};
            TX weight{};
            Char connected{};
            if (!(parameters >> columns >> rows >> density >> seed >> weight >> connected) ||
                (connected != 'C' && connected != 'D') ||
                (action == Action::AStarBenchmark && (!(parameters >> repetitions) || repetitions < 1 || repetitions > 9)) || !end())
                return {Status::Warning, "Parámetros inválidos."};
            const auto build = std::chrono::steady_clock::now();
            auto grid = makeSearchGrid(columns, rows, density, seed, weight, connected == 'C');
            const auto buildTime = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - build);
            if (action == Action::AStarBenchmark) {
                playing = false;
                benchmark.emplace();
                auto message = astarBenchmark(grid, repetitions, limit, *benchmark);
                benchmark->metrics.push_back({"Construcción (µs)", std::to_string(buildTime.count())});
                return message;
            }
            if (columns * rows > 900) return {Status::Warning, "La reproducción admite hasta 900 celdas."};
            version.reset(); input = std::move(grid); mode = TraceHeuristic::Manhattan;
            return search();
        }
        case Action::AStarLoad: {
            SearchInput source;
            const auto path = fs::path(argument);
            const auto loaded = GraphPersistence::load(source.graph, path);
            if (!loaded) return {Status::Fail, statusText(loaded)};
            source.source = "Archivo " + escapedBytes(path.string());
            defaultEndpoints(source);
            version.reset(); input = std::move(source); mode = TraceHeuristic::Zero;
            return search();
        }
        case Action::AStarEndpoints: {
            std::string a, b;
            if (!(parameters >> std::quoted(a) >> std::quoted(b)) || !end()) return {Status::Warning, "Indique origen y destino."};
            input.origin = std::move(a); input.destination = std::move(b);
            return search();
        }
        case Action::AStarHeuristic: {
            Size choice{};
            if (!(parameters >> choice) || !end() || choice < 1 || choice > 3)
                return {Status::Warning, "Heurística inválida."};
            if (choice > 1 && input.positions.empty())
                return {Status::Warning, "Use Zero: el grafo no ofrece coordenadas compatibles."};
            mode = TraceHeuristic(choice - 1);
            return search();
        }
        case Action::AStarLimit: {
            Size count{};
            if (!(parameters >> count) || !end() || count > 30000)
                return {Status::Warning, "El límite admite 0 a 30000 eventos."};
            limit = count; return search();
        }
        case Action::AStarSpeed: {
            Size value{};
            if (!(parameters >> value) || !end() || value < 40 || value > 3000)
                return {Status::Warning, "Velocidad fuera de límites (40 a 3000 ms)."};
            delay = value;
            return {Status::Info, "Intervalo actualizado."};
        }
        case Action::AStarPlay:
            if (playback->trace().size() < 2) return {Status::Info, "La traza no tiene suficientes eventos."};
            playing = !playing;
            if (playing && playback->index() + 1 >= playback->trace().size()) playback->seek(0);
            return {Status::Info, playing ? "Reproducción en curso." : "Reproducción pausada."};
        case Action::AStarSpeedUp: delay = delay > 90 ? delay - 50 : 40; break;
        case Action::AStarSpeedDown: delay = std::min<Size>(3000, delay + 50); break;
        case Action::AStarNext:
            playback->seek(playback->index() + 1);
            if (playback->index() + 1 >= playback->trace().size()) playing = false;
            break;
        case Action::AStarPrevious: if (playback->index()) playback->seek(playback->index() - 1); break;
        case Action::AStarFirst: playing = false; playback->seek(0); break;
        case Action::AStarLast: playing = false; playback->seek(playback->trace().size()); break;
        case Action::AStarNextExpansion: playback->expansion(true); break;
        case Action::AStarPreviousExpansion: playback->expansion(false); break;
        case Action::VTK:
        case Action::AStarPNG:
#ifdef AEDAV_WITH_VTK
            try {
                playing = false;
                const auto path = files.file("astar-" + std::to_string(++exports) + ".png");
                viewAStarPlayback(*playback, path, action == Action::AStarPNG);
                return {Status::Pass, action == Action::AStarPNG ? "PNG del evento: " + path.string() : "Visor de la traza cerrado."};
            } catch (const VTKInteractiveUnavailable& error) { return {Status::Skip, error.what()}; }
#else
            return {Status::Skip, "VTK no disponible."};
#endif
        default: return {Status::Warning, "Operación de traza desconocida."};
    }
    return {Status::Info, "Posición de reproducción actualizada."};
}

}
