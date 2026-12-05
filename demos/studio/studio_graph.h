#ifndef AEDAV_STUDIO_GRAPH_H
#define AEDAV_STUDIO_GRAPH_H

#include "studio_persistence.h"
#include "../../visualization/graph_scene_data.h"

namespace aedav::studio {

using GraphModel = Graph<GraphTraits<std::string, std::string, TX>>;
enum class GraphLayout : Size { Circle, Grid, Matrix, List };

struct GraphPresentation {
    Lines diagram, detail, inspector;
    std::vector<Lines> matrix;
};

GraphPresentation graphPresentation(const aedav::visual::GraphSceneData& data, GraphLayout layout,
                                    std::string_view selected = {}, Index first = 0, Index column = 0);
class GraphWorkspace : public WorkspaceLab {
public:
    virtual GraphModel snapshot() const = 0;
    virtual Size revision() const = 0;
};

std::unique_ptr<GraphWorkspace> makeGraphLab(SessionFiles& files);

// La iteración lógica recibe una captura o un grafo sin mutaciones concurrentes.
template <typename G>
auto graphRecords(const G& stable) {
    using Id = typename G::Id;
    using VertexRecord = std::tuple<Id, typename G::Value, Ref>;
    using EdgeRecord = std::tuple<Id, Id, typename G::Weight>;
    std::vector<VertexRecord> vertices;
    std::vector<EdgeRecord> edges;
    const auto direction = stable.direction();
    for (const auto& vertex : stable) {
        vertices.emplace_back(vertex.id(), vertex.data().value(), vertex.data().getRef());
        for (const auto& item : stable.neighbors(vertex.id())) {
            const auto& edge = item.value();
            if (direction == GraphDirection::Directed || !(edge.destination < vertex.id()))
                edges.emplace_back(vertex.id(), edge.destination, edge.weight);
        }
    }
    std::ranges::sort(vertices);
    std::ranges::sort(edges);
    return std::tuple(direction, std::move(vertices), std::move(edges));
}

}

#endif
