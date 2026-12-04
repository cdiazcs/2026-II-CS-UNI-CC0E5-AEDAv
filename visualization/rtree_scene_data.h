/** @brief Proyección entera de un R-Tree (regiones por nivel, objetos y consulta) con descripción textual sin VTK. @file rtree_scene_data.h @ingroup visualization */

#ifndef AEDAV_RTREE_SCENE_DATA_H
#define AEDAV_RTREE_SCENE_DATA_H

#include "../containers/trees/rtree_validator.h"
#include <locale>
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
};

/** @brief Registro espacial con la hoja que lo contiene y la marca de coincidencia con la consulta. */
struct SpatialObject {
    Index ordinal{};
    Index page{};
    SpatialBox bounds;
    std::string value;
    Ref ref{};
    bool selected{};
};

/** @brief Snapshot para dibujar regiones, objetos y resultados sin referencias prestadas. */
struct RTreeSceneData {
    BaseVector<VectorAscTraits<SpatialRegion>> regions;
    BaseVector<VectorAscTraits<SpatialObject>> objects;
    SpatialBox query;
    Size height{};
    Size hits{};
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

/** @brief La consulta propia y el recorrido de páginas operan sobre la misma captura validada. */
template <typename Traits>
RTreeSceneData projectRTree(const spatial::BaseRTree<Traits>& tree, const typename Traits::Box& query) {
    const auto snapshot = tree.snapshot();
    const auto validation = spatial::validateRTree(snapshot);
    if (!validation) throw std::logic_error(validation.error);
    const auto matches = snapshot.searchIntersecting(query);
    BaseVector<VectorAscTraits<bool>> selected;
    selected.reserve(validation.records);
    for (Index i{}; i < validation.records; ++i) selected.push_back(false);
    for (Index i{}; i < matches.size(); ++i) selected[matches[i].value().ordinal].value() = true;

    RTreeSceneData data;
    data.query = projectBounds(query);
    data.height = validation.height;
    data.hits = matches.size();
    data.regions.reserve(validation.pages);
    data.objects.reserve(validation.records);
    const auto visit = [&](this auto&& recurse, const spatial::RTreePage<Traits>& page,
                           Size depth, std::optional<Index> parent) -> void {
        const auto id = data.regions.size();
        data.regions.push_back({id, parent, depth, page.isLeaf(), projectBounds(page.bounds())});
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
                                        record.data.getRef(), selected[record.ordinal].value()});
            }
        }
    };
    if (const auto* root = snapshot.getRoot()) visit(*root, 0, std::nullopt);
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
