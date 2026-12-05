#include "rtree_playback.h"
#include "../utilities/render.h"
#include <set>
#include <tuple>

namespace aedav::visual {
using spatial::RTreeStep;

std::string boxText(const SpatialBox& box) { return label(box); }

bool spatialPageActive(const SpatialEvent& event, Index id) {
    if (event.page == id) return true;
    switch (event.step) {
        case RTreeStep::Candidate: case RTreeStep::Choose: case RTreeStep::Split:
            return event.other == id;
        case RTreeStep::Adjust: case RTreeStep::Root:
            return event.other == id || event.entry == id;
        default: return false;
    }
}

std::string describeEvent(const SpatialEvent& e) {
    const auto id = std::to_string(e.page);
    const auto other = std::to_string(e.other);
    const auto entry = std::to_string(e.entry);
    const auto count = std::to_string(e.count);
    const auto groups = " A " + boxText(e.first) + " (" + count + ") · B " + boxText(e.second) +
                        " (" + std::to_string(e.countB) + ")";
    constexpr std::string_view reasons[]{"primer índice", "menor ampliación", "menor área", "menor ocupación", "mínimo obligatorio"};
    switch (e.step) {
        case RTreeStep::Start: return "Inicio · " + boxText(e.box);
        case RTreeStep::Visit: return "Página visitada " + id + " · nivel " + std::to_string(e.level);
        case RTreeStep::Candidate:
            return "ChooseLeaf P" + id + " → P" + other + " · " + boxText(e.first) + " → " + boxText(e.second) +
                   " · área " + std::to_string(e.left) + " → " + std::to_string(e.right) +
                   " · ampliación " + std::to_string(e.score) + (e.selected ? " · mejor hasta ahora · " : " · conserva anterior · ") +
                   std::string(reasons[as<Index>(std::to_underlying(e.reason))]);
        case RTreeStep::Choose: return "ChooseLeaf selecciona P" + other + " desde P" + id;
        case RTreeStep::Leaf: return "Hoja P" + id + " · ocupación " + count;
        case RTreeStep::Insert: return "Registro #" + other + " publicado en P" + id + " · ocupación " +
                                      std::to_string(e.count - 1) + " → " + count + "/" + std::to_string(e.countB);
        case RTreeStep::Overflow: return "Desbordamiento previsto en P" + id + " · " + count + "/" + std::to_string(e.countB);
        case RTreeStep::SeedPair: return "Par " + other + "/" + entry + " · áreas " + std::to_string(e.left) +
            ", " + std::to_string(e.right) + " · unión " + std::to_string(e.box.area()) +
            " · desperdicio " + std::to_string(e.score) + (e.selected ? " · nuevo máximo" : " · conserva primer máximo");
        case RTreeStep::Seeds: return "Semillas " + other + "/" + entry + groups;
        case RTreeStep::Evaluate: return "Entrada " + entry + " · ampliación A/B " + std::to_string(e.left) +
            "/" + std::to_string(e.right) + " · diferencia " + std::to_string(e.score) +
            (e.selected ? " · mayor hasta ahora" : " · conserva candidata") + groups;
        case RTreeStep::Assign: return "Entrada " + entry + " → " + (e.selected ? "A" : "B") + " · " +
            std::string(reasons[as<Index>(std::to_underlying(e.reason))]) + groups;
        case RTreeStep::Minimum: return "Ocupación mínima · pendientes a " + std::string(e.selected ? "A" : "B") + groups;
        case RTreeStep::Split: return std::string(e.leaf ? "División de hoja" : "División interna") + " P" + id + "/P" + other + groups;
        case RTreeStep::Adjust: return "AdjustTree P" + id + " · hijo P" + other + " · " + boxText(e.first) +
            " → " + boxText(e.box) + (e.entry ? " · agrega P" + entry : "");
        case RTreeStep::Page: return "MBR P" + id + " · " + (e.countB ? boxText(e.first) + " → " : "") +
            boxText(e.box) + " · ocupación " + count;
        case RTreeStep::Child: return "P" + id + " → hijo P" + other;
        case RTreeStep::Record: return "P" + id + " → registro #" + other;
        case RTreeStep::Root: return "Nueva raíz P" + id + (e.other ? " · hijos P" + other + " y P" + entry : "") +
            " · altura " + std::to_string(e.countB) + " → " + count;
        case RTreeStep::Done: return "Inserción completada · " + count + " registros";
        case RTreeStep::Failed: return "Inserción fallida · se conserva el estado anterior";
        case RTreeStep::QueryPage: return "Consulta visita P" + id + " · " + boxText(e.box);
        case RTreeStep::QueryPruned: return "Consulta descarta P" + id + " · " + boxText(e.box);
    }
    return {};
}

RTreePlayback::RTreePlayback(SpatialTrace trace, RTreeSceneData before, RTreeSceneData after,
                             SpatialObject object, bool checked)
    : events(std::move(trace)), initial(std::move(before)), result(std::move(after)),
      incoming(std::move(object)), valid(checked) {}

void RTreePlayback::jump(bool split) {
    for (Index i = cursor; i < events.events.size(); ++i) {
        const auto step = events.events[i].value().step;
        if (step == RTreeStep::Split || step == RTreeStep::Root ||
            (!split && (step == RTreeStep::Choose || step == RTreeStep::Seeds ||
                        step == RTreeStep::Assign || step == RTreeStep::Adjust))) {
            seek(i + 1);
            return;
        }
    }
    seek(size() - 1);
}

SpatialFrame RTreePlayback::frame() const {
    SpatialFrame frame;
    frame.incoming = incoming.bounds;
    if (!cursor) {
        frame.scene = initial;
        frame.heading = "Árbol antes de insertar";
        return frame;
    }
    const auto at = [&](Index i) -> const SpatialEvent& { return events.events[i].value(); };
    frame.event = at(cursor - 1);
    frame.heading = describeEvent(*frame.event);
    if (frame.event->step == RTreeStep::Done || frame.event->step == RTreeStep::Failed) {
        frame.scene = result;
        if (frame.event->step == RTreeStep::Done)
            frame.heading += valid ? " · invariantes válidas" : " · invariantes inválidas";
        return frame;
    }
    std::map<Index, SpatialRegion> pages;
    std::map<Index, SpatialObject> objects;
    for (const auto& page : initial.regions) pages.emplace(page.value().id, page.value());
    for (const auto& object : initial.objects) objects.emplace(object.value().ordinal, object.value());
    // Las entradas se aplican como bloque; una traza cortada puede dejar un bloque incompleto.
    for (Index i{}; i < cursor; ++i) {
        const auto& e = at(i);
        if (e.step == RTreeStep::Insert) {
            auto object = incoming;
            object.page = e.page;
            objects[object.ordinal] = std::move(object);
        }
        if (e.step != RTreeStep::Page || e.count > events.events.size() - i - 1) continue;
        auto& page = pages[e.page];
        const auto parent = page.parent;
        page = {e.page, parent, e.level, e.leaf, e.box, e.count};
        for (Index j{1}; j <= e.count; ++j) {
            const auto& member = at(i + j);
            if (member.step == RTreeStep::Record) objects.at(member.other).page = e.page;
            if (member.step == RTreeStep::Child && pages.contains(member.other)) pages.at(member.other).parent = e.page;
        }
    }
    frame.scene.hasQuery = false;
    for (auto& [id, page] : pages) {
        page.depth = 0;
        for (auto parent = page.parent; parent && pages.contains(*parent); parent = pages.at(*parent).parent)
            ++page.depth;
        frame.scene.height = std::max(frame.scene.height, page.depth + 1);
        frame.scene.regions.push_back(page);
    }
    for (const auto& [id, object] : objects) frame.scene.objects.push_back(object);
    return frame;
}

bool verifySpatialQuery(const RTreeSceneData& source, const SpatialBox& box, const SpatialTree::Result& matches) {
    using Key = std::tuple<Index, std::string, Ref, TX, TX, TX, TX>;
    const auto key = [](Index ordinal, const std::string& value, Ref ref, const SpatialBox& b) -> Key {
        return {ordinal, value, ref, b.minX, b.minY, b.maxX, b.maxY};
    };
    std::set<Key> expected, actual;
    for (const auto& item : source.objects) {
        const auto& o = item.value();
        const auto& b = o.bounds;
        if (b.minX <= box.maxX && b.maxX >= box.minX && b.minY <= box.maxY && b.maxY >= box.minY)
            expected.insert(key(o.ordinal, o.value, o.ref, b));
    }
    for (const auto& item : matches) {
        const auto& r = item.value();
        actual.insert(key(r.ordinal, r.data.value(), r.data.getRef(), r.bounds));
    }
    return actual.size() == matches.size() && actual == expected;
}

GraphSceneData spatialHierarchy(const SpatialFrame& frame, Size limit, std::optional<Index> inspected) {
    GraphSceneData data;
    data.directed = true;
    std::map<Index, Index> pages;
    std::map<Size, TX> columns;
    for (const auto& item : frame.scene.regions) {
        if (data.vertices.size() == limit) break;
        const auto& r = item.value();
        pages.emplace(r.id, data.vertices.size());
        const auto role = (frame.event && spatialPageActive(*frame.event, r.id)) || inspected == r.id
            ? VertexRole::Current : r.parent ? VertexRole::Normal : VertexRole::Origin;
        data.vertices.push_back({{columns[r.depth]++ * 120, -as<TX>(r.depth) * 110},
            "P" + std::to_string(r.id), (r.leaf ? "Hoja " : "Interna ") + std::to_string(r.occupancy), 0, role});
    }
    for (const auto& item : frame.scene.regions) {
        const auto& r = item.value();
        if (r.parent && pages.contains(*r.parent) && pages.contains(r.id))
            data.edges.push_back({pages.at(*r.parent), pages.at(r.id), {}});
    }
    for (const auto& item : frame.scene.objects) {
        if (data.vertices.size() == limit) break;
        const auto& o = item.value();
        if (!pages.contains(o.page)) continue;
        const auto parent = pages.at(o.page);
        const auto y = data.vertices[parent].value().position.y - 110;
        data.edges.push_back({parent, data.vertices.size(), {}});
        data.vertices.push_back({{columns[as<Size>(-y / 110)]++ * 120, y},
            "#" + std::to_string(o.ordinal), o.value, o.ref, o.selected ? VertexRole::Route : VertexRole::Normal});
    }
    return data;
}

BaseVector<VectorAscTraits<SpatialMark>> spatialMarks(const SpatialFrame& frame, std::optional<Index> inspected) {
    BaseVector<VectorAscTraits<SpatialMark>> marks;
    const auto add = [&](const auto& b, Char glyph) { marks.push_back({b, glyph}); };
    for (const auto& item : frame.scene.regions) {
        const auto& r = item.value();
        add(r.bounds, inspected == r.id ? '@' : !r.parent ? 'R' : r.leaf ? 'h' : 'm');
    }
    for (const auto& item : frame.scene.objects) add(item.value().bounds, item.value().selected ? '*' : 'o');
    if (frame.scene.hasQuery) add(frame.scene.query, '?');
    if (frame.incoming) add(*frame.incoming, '+');
    if (frame.event) {
        const auto& e = *frame.event;
        switch (e.step) {
            case RTreeStep::Candidate: add(e.first, 'a'); add(e.second, 'b'); break;
            case RTreeStep::Seeds: case RTreeStep::SeedPair: case RTreeStep::Assign:
            case RTreeStep::Evaluate: case RTreeStep::Minimum: case RTreeStep::Split:
                add(e.first, 'A'); add(e.second, 'B'); break;
            case RTreeStep::Adjust: add(e.first, 'a'); add(e.box, 'b'); break;
            case RTreeStep::Choose: case RTreeStep::Overflow: case RTreeStep::Visit: case RTreeStep::Leaf:
            case RTreeStep::Root: case RTreeStep::Page: add(e.box, '!'); break;
            default: break;
        }
    }
    return marks;
}

std::vector<std::string> spatialRaster(const SpatialFrame& frame, Size width, Size height, std::optional<Index> inspected) {
    const auto marks = spatialMarks(frame, inspected);
    if (marks.empty() || width < 2 || height < 2) return {"Espacio vacío"};
    auto bounds = marks[0].value().box;
    for (const auto& mark : marks) bounds = bounds.unite(mark.value().box);
    const TXX dx = as<TXX>(bounds.maxX) - bounds.minX;
    const TXX dy = as<TXX>(bounds.maxY) - bounds.minY;
    const auto cols = as<TXX>(width - 1), rows = as<TXX>(height - 1);
    // Cada fila tiene aproximadamente el doble de altura que el ancho de una columna.
    const bool fitX = dx * rows * 2 >= dy * cols;
    const TXX numerator = fitX ? cols : rows * 2;
    const TXX denominator = std::max<TXX>(1, fitX ? dx : dy);
    std::ostringstream out;
    gotoxy_origin(out, as<TX>(height));
    for (const auto& mark : marks) {
        const auto& [b, glyph] = mark.value();
        const auto x = [&](TX v) { return as<TX>((as<TXX>(v) - bounds.minX) * numerator / denominator); };
        const auto y = [&](TX v) { return as<TX>((as<TXX>(bounds.maxY) - v) * numerator / denominator / 2); };
        const auto put = [&](TX col, TX row) { gotoxy(out, col, row); out << glyph; };
        for (TX col = x(b.minX); col <= x(b.maxX); ++col) { put(col, y(b.maxY)); put(col, y(b.minY)); }
        for (TX row = y(b.maxY); row <= y(b.minY); ++row) { put(x(b.minX), row); put(x(b.maxX), row); }
    }
    return rasterize_console(out.str(), false);
}

}
