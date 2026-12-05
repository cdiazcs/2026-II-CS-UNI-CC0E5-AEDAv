/** @brief Proyección entera de un R-Tree (regiones por nivel, objetos y consulta) con descripción textual sin VTK. @file rtree_scene_data.h @ingroup visualization */

#ifndef AEDAV_RTREE_SCENE_DATA_H
#define AEDAV_RTREE_SCENE_DATA_H

#include "../containers/trees/rtree_validator.h"
#include <locale>
#include <map>
#include <optional>
#include <sstream>

namespace aedav::visual {

using SpatialBox = spatial::Rectangle<TX>; // Caja de escena: coordenadas TX acotadas por coordinateLimit().

/** @brief MBR de una página con su padre, profundidad (0 = raíz) y si es hoja. */
struct SpatialRegion {
    Index id{};
    std::optional<Index> parent;
    Size depth{};
    bool leaf{};
    SpatialBox bounds;
    Size occupancy{};
    bool operator==(const SpatialRegion&) const = default;
};

/** @brief Registro espacial con la hoja que lo contiene y la marca de coincidencia con la consulta. */
struct SpatialObject {
    Index ordinal{};
    Index page{};
    SpatialBox bounds;
    std::string value;
    Ref ref{};
    bool selected{};
    bool operator==(const SpatialObject&) const = default;
};

/** @brief Snapshot para dibujar regiones, objetos y resultados sin referencias prestadas. */
struct RTreeSceneData {
    BaseVector<VectorAscTraits<SpatialRegion>> regions;
    BaseVector<VectorAscTraits<SpatialObject>> objects;
    SpatialBox query;
    Size height{};
    Size hits{};
    bool hasQuery{true};
};

/** @brief Copia una caja a SpatialBox: range_error si una coordenada excede coordinateLimit(), invalid_argument si está desordenada. */
template <typename Box>
SpatialBox projectBounds(const Box& source) {
    const auto coordinate = [](auto x) -> TX {
        const TXX wide = x;
        if (wide < -SpatialBox::coordinateLimit() || wide > SpatialBox::coordinateLimit())
            throw std::range_error("Coordenada espacial fuera de [-coordinateLimit(), coordinateLimit()]");
        return as<TX>(wide);
    };
    const SpatialBox box{coordinate(source.minX), coordinate(source.minY),
                         coordinate(source.maxX), coordinate(source.maxY)};
    if (!box.isValid()) throw std::invalid_argument("Rectángulo de proyección inválido");
    return box;
}

// Proyecta bajo el bloqueo del árbol y conserva los identificadores de las páginas.
template <typename Traits>
RTreeSceneData captureRTree(const spatial::BaseRTree<Traits>& tree) {
    std::lock_guard lock(tree.mutex());
    RTreeSceneData data;
    data.hasQuery = false;
    data.height = tree.height();
    data.objects.reserve(tree.size());
    const auto visit = [&](this auto&& recurse, const spatial::RTreePage<Traits>& page,
                           Size depth, std::optional<Index> parent) -> void {
        const auto id = page.id();
        data.regions.push_back({id, parent, depth, page.isLeaf(), projectBounds(page.bounds()), page.size()});
        for (Index i{}; i < page.size(); ++i) {
            const auto& entry = page.entry(i);
            if (const auto* child = entry.child()) {
                recurse(*child, depth + 1, id);
            } else {
                const auto& record = *entry.record();
                std::ostringstream value;
                value.imbue(std::locale::classic());
                value << record.data.value();
                if (!value) throw std::invalid_argument("Valor espacial no serializable para etiqueta");
                data.objects.push_back({record.ordinal, id, projectBounds(record.bounds), std::move(value).str(),
                                        record.data.getRef(), false});
            }
        }
    };
    if (const auto* root = tree.getRoot()) visit(*root, 0, std::nullopt);
    return data;
}

/** @brief La consulta propia y la proyección operan bajo el mismo bloqueo. */
template <typename Traits>
RTreeSceneData projectRTree(const spatial::BaseRTree<Traits>& tree, const typename Traits::Box& query) {
    std::lock_guard lock(tree.mutex());
    const auto validation = spatial::validateRTree(tree);
    if (!validation) throw std::logic_error(validation.error);
    const auto matches = tree.searchIntersecting(query);
    auto data = captureRTree(tree);
    BaseVector<VectorAscTraits<bool>> selected;
    selected.reserve(tree.size());
    for (Index i{}; i < tree.size(); ++i) selected.push_back(false);
    for (Index i{}; i < matches.size(); ++i) selected[matches[i].value().ordinal].value() = true;
    for (Index i{}; i < data.objects.size(); ++i) {
        auto& object = data.objects[i].value();
        object.selected = selected[object.ordinal].value();
    }
    std::map<Index, Index> ids;
    for (Index i{}; i < data.regions.size(); ++i) ids.emplace(data.regions[i].value().id, i);
    for (Index i{}; i < data.regions.size(); ++i) {
        auto& region = data.regions[i].value();
        region.id = i;
        if (region.parent) region.parent = ids.at(*region.parent);
    }
    for (Index i{}; i < data.objects.size(); ++i) {
        auto& object = data.objects[i].value();
        object.page = ids.at(object.page);
    }
    data.hasQuery = true;
    data.query = projectBounds(query);
    data.hits = matches.size();
    return data;
}

/** @brief Descripción textual: resumen, regiones con sangría por profundidad y objetos (coincidencias con "*"). */
inline std::string describe(const RTreeSceneData& data) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "R-Tree | altura " << data.height << " | regiones " << data.regions.size() << " | objetos "
        << data.objects.size() << " | consulta " << data.query << " | coincidencias " << data.hits << '\n';
    for (Index i{}; i < data.regions.size(); ++i) {
        const auto& r = data.regions[i].value();
        out << std::string(2 * r.depth, ' ') << "región " << r.id << " nivel " << r.depth
            << (r.parent ? "" : " raíz") << (r.leaf ? " hoja " : " interna ") << r.bounds << '\n';
    }
    for (Index i{}; i < data.objects.size(); ++i) {
        const auto& o = data.objects[i].value();
        out << (o.selected ? "* " : "  ") << "objeto " << o.ordinal << " en región " << o.page << ' '
            << o.bounds << " valor=" << o.value << " ref=" << o.ref << '\n';
    }
    return std::move(out).str();
}

}

#endif
