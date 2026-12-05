/** @brief Proyección entera de un grafo y su ruta A* a una escena dibujable, con descripción textual sin VTK. @file graph_scene_data.h @ingroup visualization */

#ifndef AEDAV_GRAPH_SCENE_DATA_H
#define AEDAV_GRAPH_SCENE_DATA_H

#include "../algorithms/astar.h"
#include "../geometry/fixed_trig.h"
#include <locale>
#include <sstream>
#include <string_view>

namespace aedav::visual {

/** @brief Coordenada de mundo entera; la conversión a la API de VTK ocurre solo en los adaptadores. */
struct Position {
    TX x{};
    TX y{};

    bool operator==(const Position&) const = default;
};

/** @brief Límite |x|, |y| <= 1e9 de las coordenadas de mundo aceptadas por la proyección. */
inline constexpr TX PositionLimit = 1'000'000'000;

enum class VertexRole { Normal, Route, Origin, Destination, Both, Pending, Expanded, Current };

/** @brief Vértice proyectado: posición, rótulos serializados, referencia y rol en la ruta. */
struct DrawVertex {
    Position position;
    std::string id;
    std::string value;
    Ref ref{};
    VertexRole role{};
};

/** @brief Arista proyectada entre índices de vértices, con peso serializado y marca de ruta. */
struct DrawEdge {
    Index source{};
    Index target{};
    std::string weight;
    bool route{}, examined{};
};

/** @brief Proyección propietaria con coordenadas de mundo, etiquetas y roles de ruta. */
struct GraphSceneData {
    BaseVector<VectorAscTraits<DrawVertex>> vertices;
    BaseVector<VectorAscTraits<DrawEdge>> edges;
    bool directed{};
    std::string legend;
};

/** @brief Distribución circular de radio entero con el seno de punto fijo del proyecto. */
struct CircleLayout {
    TX radius = 400;

    Position operator()(const auto&, Index index, Size count) const {
        const TXX k = as<TXX>(index), n = std::max<TXX>(as<TXX>(count), 1);
        const TXX x = radius * fixed_trig::turnCosine(k, n) / fixed_trig::Scale;
        const TXX y = radius * fixed_trig::turnSine(k, n) / fixed_trig::Scale;
        return {as<TX>(x), as<TX>(y)};
    }
};

/** @brief Serializa un identificador, valor o peso con la configuración regional clásica. */
template <typename T>
std::string label(const T& value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << value;
    if (!out) throw std::invalid_argument("Etiqueta de grafo no serializable");
    return std::move(out).str();
}

/** @brief Texto en español para cada estado de A*. */
inline std::string_view statusLabel(AStarStatus status) {
    switch (status) {
        case AStarStatus::Success: return "ruta encontrada";
        case AStarStatus::Unreachable: return "destino inalcanzable";
        case AStarStatus::InvalidOrigin: return "origen inválido";
        case AStarStatus::InvalidDestination: return "destino inválido";
        case AStarStatus::InvalidHeuristic: return "heurística inválida";
        case AStarStatus::CostOverflow: return "coste no representable";
    }
    throw std::invalid_argument("Estado A* desconocido");
}

/** @brief Nombre estable del rol; lo comparten la descripción textual y los atributos VTK. */
inline std::string_view roleName(VertexRole role) {
    switch (role) {
        case VertexRole::Normal: return "normal";
        case VertexRole::Route: return "path";
        case VertexRole::Origin: return "origin";
        case VertexRole::Destination: return "destination";
        case VertexRole::Both: return "origin/destination";
        case VertexRole::Pending: return "pending";
        case VertexRole::Expanded: return "expanded";
        case VertexRole::Current: return "current";
    }
    throw std::invalid_argument("Rol de vértice desconocido");
}

/** @brief Extremos y resultado A* que se superponen a la proyección del mismo estado del grafo. */
template <typename Traits>
struct RouteOverlay {
    using Id = typename Traits::Identifier;
    const Id& origin;
    const Id& destination;
    const AStarResult<Id, typename Traits::Weight>& result;
};

/** @brief Adapta un snapshot a índices consecutivos con el HashTable del proyecto; ruta y grafo deben ser del mismo estado. */
template <typename Traits, typename Layout = CircleLayout>
GraphSceneData projectGraph(const Graph<Traits>& graph, Layout layout = {},
                            const RouteOverlay<Traits>* overlay = nullptr) {
    using Key = graph_detail::Key<Traits>;
    using Cost = typename Traits::Weight;
    using Pair = std::pair<Index, Index>;
    const auto snapshot = graph.snapshot();
    GraphSceneData data;
    data.directed = snapshot.direction() == GraphDirection::Directed;
    data.vertices.reserve(snapshot.vertexCount());
    data.edges.reserve(snapshot.edgeCount());
    HashTable<HashTableTraits<Key, Index>> indices;
    struct IndexedEdge { Index index{}; Cost weight{}; };
    HashTable<HashTableTraits<Pair, IndexedEdge>> edgeIndices;

    const auto pairFor = [&](Index source, Index target) -> Pair {
        if (!data.directed && target < source) std::swap(source, target);
        return {source, target};
    };
    const auto inRange = [](TX c) { return c >= -PositionLimit && c <= PositionLimit; };
    for (const auto& vertex : snapshot) {
        const auto index = data.vertices.size();
        const Position position = layout(vertex, index, snapshot.vertexCount());
        if (!inRange(position.x) || !inRange(position.y))
            throw std::invalid_argument("Coordenada gráfica fuera del rango [-1e9, 1e9]");
        indices[Key::make(vertex.id())] = index;
        data.vertices.push_back({position, label(vertex.id()), label(vertex.data().value()),
                                 vertex.data().getRef()});
    }
    Index source{};
    for (const auto& vertex : snapshot) {
        const auto neighbors = snapshot.neighbors(vertex.id());
        for (Index i{}; i < neighbors.size(); ++i) {
            const auto& edge = neighbors[i].value();
            const auto* target = indices.lookup(Key::make(edge.destination));
            if (!target) throw std::invalid_argument("Arista con destino inexistente");
            if (!data.directed && *target < source) continue;
            if (overlay) edgeIndices[pairFor(source, *target)] = {data.edges.size(), edge.weight};
            data.edges.push_back({source, *target, label(edge.weight)});
        }
        ++source;
    }
    data.legend = std::string(data.directed ? "Grafo dirigido" : "Grafo no dirigido") +
                  "  |  Vértices " + std::to_string(data.vertices.size()) +
                  "  |  Aristas " + std::to_string(data.edges.size());
    if (!overlay) return data;
    if constexpr (!astar_detail::NumericCost<Cost>)
        throw std::invalid_argument("A* requiere un tipo numérico de peso compatible");

    const auto* origin = indices.lookup(Key::make(overlay->origin));
    const auto* destination = indices.lookup(Key::make(overlay->destination));
    const auto& result = overlay->result;
    const bool invalidOrigin = result.status == AStarStatus::InvalidOrigin;
    const bool invalidDestination = result.status == AStarStatus::InvalidDestination;
    if (invalidOrigin != (origin == nullptr) ||
        (!invalidOrigin && invalidDestination != (destination == nullptr)))
        throw std::invalid_argument("Extremos incompatibles con el resultado A*");

    if (result.found()) {
        if (!result.cost || result.path.empty() || result.path.size() > data.vertices.size())
            throw std::invalid_argument("Ruta A* incompleta");
        Cost total{};
        Index previous{};
        for (Index i{}; i < result.path.size(); ++i) {
            const auto* current = indices.lookup(Key::make(result.path[i].value()));
            if (!current || (i == 0 && *current != *origin) ||
                (i + 1 == result.path.size() && *current != *destination) ||
                data.vertices[*current].value().role != VertexRole::Normal)
                throw std::invalid_argument("Identificador incompatible en ruta A*");
            data.vertices[*current].value().role = VertexRole::Route;
            if (i != 0) {
                const auto* edge = edgeIndices.lookup(pairFor(previous, *current));
                if (!edge) throw std::invalid_argument("Transición A* sin arista");
                if constexpr (astar_detail::NumericCost<Cost>) {
                    const auto sum = astar_detail::add(total, edge->weight);
                    if (!sum) throw std::invalid_argument("Coste A* no representable");
                    total = *sum;
                }
                data.edges[edge->index].value().route = true;
            }
            previous = *current;
        }
        if constexpr (astar_detail::NumericCost<Cost>) {
            if (total != *result.cost) throw std::invalid_argument("Coste incompatible con la ruta A*");
        }
    } else if (result.cost || !result.path.empty()) {
        throw std::invalid_argument("Una búsqueda fallida no contiene ruta ni coste");
    }
    if (origin) data.vertices[*origin].value().role = VertexRole::Origin;
    if (destination) {
        data.vertices[*destination].value().role =
            origin && *origin == *destination ? VertexRole::Both : VertexRole::Destination;
    }

    data.legend += "\nA*: " + std::string(statusLabel(result.status));
    if (result.cost) data.legend += "  |  Coste " + label(*result.cost);
    data.legend += "  |  Expansiones " + std::to_string(result.statistics.expanded) +
                   "  |  Extracciones " + std::to_string(result.statistics.popped) +
                   "  |  Obsoletas " + std::to_string(result.statistics.stale);
    return data;
}

/** @brief Descripción textual de la escena: leyenda, un renglón por vértice y otro por arista (las de ruta llevan "[ruta]"). */
inline std::string describe(const GraphSceneData& data) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << data.legend << '\n';
    for (Index i{}; i < data.vertices.size(); ++i) {
        const auto& v = data.vertices[i].value();
        out << "vértice " << i << " id=" << v.id << " valor=" << v.value << " ref=" << v.ref
            << " pos=(" << v.position.x << ',' << v.position.y << ") rol=" << roleName(v.role) << '\n';
    }
    const auto* arrow = data.directed ? " -> " : " -- ";
    for (Index i{}; i < data.edges.size(); ++i) {
        const auto& e = data.edges[i].value();
        out << "arista " << data.vertices[e.source].value().id << arrow
            << data.vertices[e.target].value().id << " peso=" << e.weight << (e.route ? " [ruta]" : "") << '\n';
    }
    return std::move(out).str();
}

}

#endif
