#include "studio_rtree.h"
#include "studio_ui.h"
#include "../../utilities/render.h"
#include <chrono>
#include <iomanip>
#include <set>

namespace aedav::studio {
namespace {
using namespace visual;
using spatial::RTreeStep;
using Clock = std::chrono::steady_clock;

struct CountingTrace : SpatialTrace {
    Size candidates{}, updates{};
    explicit CountingTrace(Size limit) : SpatialTrace(limit) {}
    void event(const SpatialEvent& event) noexcept override {
        candidates += event.step == RTreeStep::Candidate;
        updates += event.step == RTreeStep::Page && event.countB && event.first != event.box;
        SpatialTrace::event(event);
    }
};

SpatialBox readBox(std::istream& in) {
    TXX x{}, y{}, X{}, Y{};
    if (!(in >> x >> y >> X >> Y)) throw std::invalid_argument("Introduzca cuatro coordenadas enteras.");
    const auto limit = SpatialBox::coordinateLimit();
    for (auto c : {x, y, X, Y})
        if (c < -limit || c > limit) throw std::invalid_argument("Coordenada fuera del rango espacial.");
    SpatialBox box{as<TX>(x), as<TX>(y), as<TX>(X), as<TX>(Y)};
    if (!box.isValid()) throw std::invalid_argument("Límites invertidos.");
    return box;
}

bool finished(std::istream& in) { return (in >> std::ws).eof(); }

Lines hierarchyLines(const SpatialFrame& frame, Size width, std::optional<Index> inspected, const StudioUI& ui) {
    const auto graph = spatialHierarchy(frame, 24, inspected);
    VisualGraph drawing;
    std::map<TX, std::vector<Index>> rows;
    for (Index i{}; i < graph.vertices.size(); ++i) rows[graph.vertices[i].value().position.y].push_back(i);
    bool fits = width >= 12;
    for (const auto& [y, items] : rows) fits &= items.size() <= width / 7;
    if (!fits || graph.vertices.empty()) return {};
    for (const auto& [y, items] : rows) {
        for (Index col{}; col < items.size(); ++col) {
            const auto i = items[col];
            const auto& node = graph.vertices[i].value();
            const auto text = (node.role == VertexRole::Current ? ">" : "") + node.id;
            const auto cell = col * (width / items.size());
            drawing.nodes.push_back({as<TX>(i), ui.tone(text, node.role == VertexRole::Current ? Color::BrightYellow :
                node.role == VertexRole::Origin ? Color::BrightMagenta : Color::BrightBlue), as<TX>(cell), -y / 55});
        }
    }
    for (const auto& item : graph.edges) {
        const auto& edge = item.value();
        drawing.edges.push_back({as<TX>(edge.source), as<TX>(edge.target)});
    }
    std::ostringstream stream;
    ConsoleGraphRenderer renderer(stream);
    renderer.render(drawing);
    auto lines = rasterize_console(stream.str(), true);
    if (block_width(lines) > width) return {};
    return lines;
}

}

void RTreeLab::insert(const SpatialBox& box, std::string value, Ref ref) {
    auto before = captureRTree(tree);
    SpatialObject object{tree.size(), 0, box, std::move(value), ref};
    CountingTrace trace(captureLimit);
    const auto start = Clock::now();
    try { tree.insert(box, object.value, ref, trace); }
    catch (...) {
        auto unchanged = before;
        playback.emplace(std::move(trace), std::move(before), std::move(unchanged), std::move(object), valid);
        playback->seek(playback->size() - 1);
        showLive = false;
        throw;
    }
    lastMicros = as<Size>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
    lastCandidates = trace.candidates;
    lastUpdates = trace.updates;
    evaluations += lastCandidates;
    updates += lastUpdates;
    valid = bool(spatial::validateRTree(tree));
    playback.emplace(std::move(trace), std::move(before), captureRTree(tree), std::move(object), valid);
    showLive = false;
    queryFrame.reset();
    queryDetails.clear();
}

SpatialFrame RTreeLab::current() const {
    if (queryFrame) return *queryFrame;
    if (playback && !showLive) return playback->frame();
    return {captureRTree(tree), {}, {}, "Árbol actual · " + std::string(valid ? "invariantes válidas" : "invariantes inválidas")};
}

Preview RTreeLab::view(Size width, bool colors) const {
    const auto frame = current();
    const auto stats = tree.statistics();
    const StudioUI ui(width, colors);
    Preview view;
    view.detail = {"R-Tree · Laboratorio espacial", frame.heading};
    if (benchmark) view.file = *benchmark;
    if (playback && !showLive && !queryFrame) {
        view.detail.push_back("Fotograma " + std::to_string(playback->index()) + "/" + std::to_string(playback->size() - 1) +
            (playing ? " · reproducir" : " · pausa") + (playback->truncated() ? " · captura parcial; consulte el árbol actual" : ""));
        const auto index = playback->index();
        if (index && frame.event->step != RTreeStep::Done && frame.event->step != RTreeStep::Failed)
            view.detail.push_back("Estado intermedio · nivel de la decisión " + std::to_string(frame.event->level));
    }
    view.detail.insert(view.detail.end(), queryDetails.begin(), queryDetails.end());
    Size leaves{};
    for (const auto& item : frame.scene.regions) leaves += item.value().leaf;
    view.metrics = {{"Altura del fotograma", std::to_string(frame.scene.height)},
        {"Registros", std::to_string(frame.scene.objects.size())}, {"Páginas", std::to_string(frame.scene.regions.size())},
        {"Hojas / internas", std::to_string(leaves) + " / " + std::to_string(frame.scene.regions.size() - leaves)},
        {"Capacidad / mínimo", std::to_string(tree.capacity()) + " / " + std::to_string(tree.minimumOccupancy())},
        {"Divisiones acumuladas hoja/interna/raíz", std::to_string(stats.leafSplits) + "/" +
            std::to_string(stats.internalSplits) + "/" + std::to_string(stats.rootSplits)},
        {"Candidatos última / total", std::to_string(lastCandidates) + " / " + std::to_string(evaluations)},
        {"MBR cambiados última / total", std::to_string(lastUpdates) + " / " + std::to_string(updates)},
        {"Última inserción con traza (µs)", std::to_string(lastMicros)}};
    if (frame.scene.hasQuery) view.matches = {frame.scene.hits, frame.scene.objects.size()};
    const Size canvas = std::min<Size>(width >= 106 ? width - 62 : width >= 74 ? width - 31 :
                                      width >= 12 ? width - 4 : width, 84);
    const bool paired = layout == 2 && canvas >= 54;
    const Size part = paired ? (canvas - 1) / 2 : canvas;
    Lines spatial, hierarchy;
    if (layout != 1) {
        spatial = spatialRaster(frame, part, 10, inspected);
        for (auto& line : spatial) {
            std::string styledLine;
            for (const auto c : line) {
                const auto color = c == 'R' || c == 'm' ? Color::BrightMagenta :
                    c == '?' || c == '*' || c == '@' ? Color::BrightGreen :
                    c == '+' || c == 'A' || c == 'B' || c == 'a' || c == 'b' ? Color::BrightYellow :
                    c == '!' ? Color::BrightRed : c == 'h' ? Color::BrightBlue : Color::BrightWhite;
                styledLine += c == ' ' ? " " : ui.tone(std::string_view(&c, 1), color);
            }
            line = std::move(styledLine);
        }
        spatial.insert(spatial.begin(), "ESPACIO 2D");
        view.detail.push_back("R raíz · h hoja · m interna · o objeto · + nuevo · ? consulta · * acierto");
        view.detail.push_back("A/B grupos · a/b MBR comparados · @ página inspeccionada");
        const auto marks = spatialMarks(frame, inspected);
        if (!marks.empty()) {
            auto bounds = marks[0].value().box;
            for (const auto& mark : marks) bounds = bounds.unite(mark.value().box);
            view.detail.push_back("Extensión geométrica " + boxText(bounds));
        }
    }
    if (layout != 0) {
        hierarchy = hierarchyLines(frame, part, inspected, ui);
        hierarchy.insert(hierarchy.begin(), "JERARQUÍA");
        for (const auto& item : frame.scene.regions) {
            const auto& r = item.value();
            auto row = "P" + std::to_string(r.id) + " n" + std::to_string(r.depth) +
                (r.leaf ? " hoja " : " interna ") + std::to_string(r.occupancy) + "/" + std::to_string(tree.capacity()) +
                (r.parent ? " ← P" + std::to_string(*r.parent) : " raíz");
            if (frame.event && spatialPageActive(*frame.event, r.id))
                row = ui.tone("> " + row, frame.event->step == RTreeStep::Overflow ? Color::BrightRed : Color::BrightYellow);
            for (auto& line : ui.wrap(row, part)) hierarchy.push_back(std::move(line));
        }
    }
    if (paired) view.diagram = join_columns(spatial, hierarchy, part, " ");
    else {
        view.diagram = std::move(spatial);
        view.diagram.insert(view.diagram.end(), hierarchy.begin(), hierarchy.end());
    }
    for (const auto& item : frame.scene.regions) {
        const auto& p = item.value();
        if (inspected != p.id) continue;
        view.inspector.push_back("P" + std::to_string(p.id) + " · nivel " + std::to_string(p.depth) +
            " · " + (p.leaf ? "hoja" : "interna") + " · " + std::to_string(p.occupancy) + "/" + std::to_string(tree.capacity()));
        view.inspector.push_back("MBR " + boxText(p.bounds) + " · área " + std::to_string(p.bounds.area()));
        for (const auto& child : frame.scene.regions)
            if (child.value().parent == p.id)
                view.inspector.push_back("Hijo P" + std::to_string(child.value().id) + " " + boxText(child.value().bounds));
        for (const auto& record : frame.scene.objects) {
            const auto& o = record.value();
            if (o.page == p.id)
                view.inspector.push_back("#" + std::to_string(o.ordinal) + " " + o.value + " / ref " +
                                         std::to_string(o.ref) + " " + boxText(o.bounds));
        }
    }
    return view;
}

Lines RTreeLab::prompts(Action action) const {
    switch (action) {
        case Action::Insert: return {"Identificador (entre comillas si contiene espacios), referencia, xmin ymin xmax ymax"};
        case Action::Query: return {"Región de consulta: xmin ymin xmax ymax"};
        case Action::RTreeCapacity: return {std::string("Capacidad de 2 a 32") +
            (tree.empty() ? "" : " · elimina los registros de sesión; escriba capacidad SI para confirmar")};
        case Action::RTreeFixture: return {"Escenarios 1 vacío, 2 básico, 3 hoja, 4 interna, 5 raíz, 6 agrupados, 7 separados,",
            "8 superpuestos, 9 negativos, 10 degenerados, 11 empate de candidatos, 12 empate de división.",
            tree.empty() ? "Número de escenario" : "Escriba número SI para reemplazar el árbol actual."};
        case Action::RTreeInspect: return {"Identificador numérico de página (sin P)"};
        case Action::AStarSpeed: return {"Intervalo en milisegundos (40–3000)"};
        case Action::RTreeLimit: return {"Límite de eventos de la siguiente inserción (1–50000)"};
        case Action::Benchmark: return {"Cantidad (100/1000/10000), capacidad (2–32), distribución U/A/S/D, semilla",
            "U uniforme · A agrupada · S superpuesta · D separada. Enter usa 100 4 U 17."};
        default: return {};
    }
}

Message RTreeLab::execute(Action action, std::string_view argument) {
    const bool wasPlaying = playing;
    pause();
    if (action != Action::Benchmark) benchmark.reset();
    std::istringstream in{std::string(argument)};
    const auto number = [&](Size lower, Size upper) {
        TXX n{};
        if (!(in >> n) || n < as<TXX>(lower) || n > as<TXX>(upper))
            throw std::invalid_argument("Número fuera del rango permitido.");
        return as<Size>(n);
    };
    const auto requireEnd = [&] { if (!finished(in)) throw std::invalid_argument("Sobran datos en la entrada."); };
    const auto reset = [&](Size capacity) {
        if (!tree.empty()) {
            std::string answer;
            if (!(in >> answer) || answer != "SI") return false;
        }
        requireEnd();
        tree = SpatialTree(capacity);
        playback.reset();
        queryFrame.reset();
        queryDetails.clear();
        inspected.reset();
        valid = true;
        lastMicros = evaluations = updates = lastCandidates = lastUpdates = 0;
        showLive = true;
        return true;
    };
    switch (action) {
        case Action::Insert: {
            std::string value;
            Ref ref{};
            if (!(in >> std::quoted(value) >> ref) || value.empty() || value.size() > 64 ||
                std::ranges::any_of(value, [](Char c) { return (c >= 0 && c < 32) || c == 127; }))
                throw std::invalid_argument("Identificador o referencia inválidos.");
            const auto box = readBox(in);
            requireEnd();
            insert(box, std::move(value), ref);
            return {valid ? Status::Info : Status::Fail, "Inserción publicada · " + std::to_string(tree.size()) +
                " registros. El fotograma final muestra la validación."};
        }
        case Action::RTreeCapacity:
            return reset(number(2, 32)) ? Message{Status::Info, "Capacidad actualizada."}
                                      : Message{Status::Warning, "Se requiere confirmar con SI."};
        case Action::RTreeFixture: {
            const auto fixture = number(1, 12);
            if (!reset(fixture <= 5 || fixture >= 11 ? 3 : 4)) return {Status::Warning, "Se requiere confirmar con SI."};
            constexpr Size sizes[]{0, 1, 4, 6, 4, 9, 8, 8, 7, 5, 5, 4};
            for (Index i{}; i < (fixture == 4 ? 64 : sizes[fixture - 1]); ++i) {
                const auto x = as<TX>(i);
                SpatialBox box{x * 10, x * 3, x * 10 + 2, x * 3 + 2};
                if (fixture == 6) box = {x % 3 + (x / 3) * 35, x % 3, x % 3 + (x / 3) * 35 + 2, x % 3 + 2};
                if (fixture == 7) box = {x * 80, x * 30, x * 80 + 1, x * 30 + 1};
                if (fixture == 8) box = {x, x, x + 18, x + 18};
                if (fixture == 9) box = {-40 + x * 3, -20, -38 + x * 3, -18};
                if (fixture == 10) box = {-x, x, -x, x + x % 2};
                if (fixture >= 11) box = {0, 0, 3, 3};
                insert(box, std::to_string(i), as<Ref>(i));
                if (fixture == 4 && tree.statistics().internalSplits) break;
            }
            return {valid ? Status::Info : Status::Fail, "Escenario generado mediante inserciones · " +
                std::to_string(tree.size()) + " registros · altura " + std::to_string(tree.height())};
        }
        case Action::Query: {
            const auto box = readBox(in);
            requireEnd();
            SpatialTrace trace(4096);
            SpatialFrame frame{captureRTree(tree), {}, {}, "Consulta espacial · " + boxText(box)};
            const auto start = Clock::now();
            const auto matches = tree.searchIntersecting(box, &trace);
            const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
            const bool equivalent = verifySpatialQuery(frame.scene, box, matches);
            std::set<Index> hits;
            for (const auto& item : matches) hits.insert(item.value().ordinal);
            frame.scene.query = box;
            frame.scene.hasQuery = true;
            frame.scene.hits = matches.size();
            queryDetails = {"Consulta con captura (µs) " + std::to_string(elapsed)};
            for (const auto& item : trace.events) queryDetails.push_back(describeEvent(item.value()));
            if (trace.truncated) queryDetails.push_back("Páginas de consulta: captura parcial");
            for (Index i{}; i < frame.scene.objects.size(); ++i) {
                auto& o = frame.scene.objects[i].value();
                o.selected = hits.contains(o.ordinal);
                if (o.selected) queryDetails.push_back("* #" + std::to_string(o.ordinal) + " " + o.value +
                    " / ref " + std::to_string(o.ref) + " " + boxText(o.bounds));
            }
            queryFrame = std::move(frame);
            return {equivalent ? Status::Pass : Status::Fail, "Coincidencias: " + std::to_string(matches.size()) +
                " · " + (equivalent ? "iguales a la búsqueda exhaustiva" : "difieren de la búsqueda exhaustiva")};
        }
        case Action::Structure:
            queryFrame.reset(); queryDetails.clear(); showLive = true;
            return {valid ? Status::Info : Status::Fail, "Vista del árbol activo."};
        case Action::RTreeLayout:
            layout = (layout + 1) % 3;
            return {Status::Info, layout == 0 ? "Vista espacial" : layout == 1 ? "Vista jerárquica" : "Vista combinada"};
        case Action::RTreeInspect: {
            const auto id = number(1, std::numeric_limits<TX>::max());
            requireEnd();
            const auto frame = current();
            for (const auto& item : frame.scene.regions)
                if (item.value().id == id) { inspected = id; return {Status::Info, "Página P" + std::to_string(id)}; }
            return {Status::Warning, "Esa página no existe en el fotograma."};
        }
        case Action::RTreeLimit: {
            const auto limit = number(1, 50000); requireEnd(); captureLimit = limit;
            return {Status::Info, "Límite actualizado para la siguiente inserción."};
        }
        case Action::AStarSpeed: {
            const auto interval = number(40, 3000); requireEnd(); intervalMs = interval;
            return {Status::Info, "Intervalo actualizado."};
        }
        case Action::AStarSpeedUp: intervalMs = std::max<Size>(40, intervalMs * 3 / 4); playing = wasPlaying; break;
        case Action::AStarSpeedDown: intervalMs = std::min<Size>(3000, intervalMs * 4 / 3); playing = wasPlaying; break;
        case Action::Benchmark: {
            Lines lines;
            auto result = spatialBenchmark(argument, lines);
            benchmark = std::move(lines);
            return result;
        }
#ifdef AEDAV_WITH_VTK
        case Action::VTK:
            showRTreePlayback(playback && !showLive && !queryFrame ? &*playback : nullptr, current(), layout == 1,
                              files.file("rtree-window-" + std::to_string(++pngCount) + ".png"));
            return {Status::Pass, "Visor VTK cerrado."};
        case Action::RTreePNG: {
            const auto path = files.file("rtree-" + std::to_string(++pngCount) + ".png");
            exportRTreeFrame(current(), layout == 1, path);
            return {Status::Pass, "PNG del fotograma: " + path.string()};
        }
#endif
        case Action::AStarNext: case Action::AStarPrevious: case Action::AStarFirst: case Action::AStarLast:
        case Action::AStarPlay: case Action::Split: case Action::RTreeDecision: {
            if (!playback) return {Status::Info, "Inserte un rectángulo para generar una traza."};
            queryFrame.reset(); queryDetails.clear(); showLive = false;
            const auto i = playback->index();
            if (action == Action::AStarNext) {
                playback->seek(i + 1);
                playing = wasPlaying && playback->index() + 1 < playback->size();
            }
            if (action == Action::AStarPrevious && i) playback->seek(i - 1);
            if (action == Action::AStarFirst) playback->seek(0);
            if (action == Action::AStarLast) playback->seek(playback->size() - 1);
            if (action == Action::Split || action == Action::RTreeDecision) playback->jump(action == Action::Split);
            if (action == Action::AStarPlay && !wasPlaying) {
                if (i + 1 == playback->size()) playback->seek(0);
                playing = playback->size() > 1;
            }
            break;
        }
        default: return {Status::Skip, "Operación no disponible."};
    }
    return {Status::Info, "Traza de la última inserción."};
}

}
