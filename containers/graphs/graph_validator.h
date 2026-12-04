/** @brief Validador de coherencia de índice, aristas y grados de un grafo. @file graph_validator.h @ingroup graphs */

#ifndef AEDAV_GRAPH_VALIDATOR_H
#define AEDAV_GRAPH_VALIDATOR_H

#include "graph.h"

/** @brief Valida índice, adyacencias y conteos bajo el mutex global. */
template <typename Traits>
std::string validateGraph(const Graph<Traits>& graph) {
    using G = Graph<Traits>;
    std::lock_guard lock(graph.mutex());
    Size vertices{}, entries{}, logical{};
    const bool directed = graph.m_direction == GraphDirection::Directed;
    for (const auto& vertex : graph) {
        const auto at = "vertice #" + std::to_string(vertices++);
        if (graph.lookup(vertex.id()) != &vertex) return at + ": indice incoherente o duplicado";
        const auto& list = graph.edges_of(vertex);
        for (Index i{}; i < list.size(); ++i) {
            const auto where = at + ", arista #" + std::to_string(i);
            const auto& edge = *list[i].value();
            const auto* destination = graph.lookup(edge.destination);
            if (!destination || destination == &vertex) return where + ": extremo invalido";
            if (!G::valid_weight(edge.weight)) return where + ": peso invalido";
            if (G::edge_position(vertex, edge.destination) != i) return where + ": duplicada";
            ++entries;
            if (directed) {
                ++logical;
            } else {
                const auto& reverse = graph.edges_of(*destination);
                const auto position = G::edge_position(*destination, vertex.id());
                if (position == reverse.size()) return where + ": falta reciproca";
                const auto& other = reverse[position].value()->weight;
                const typename G::WeightOrder order{};
                if (order(edge.weight, other) || order(other, edge.weight))
                    return where + ": peso reciproco distinto";
                logical += typename Traits::IdentifierOrder{}(vertex.id(), destination->id());
            }
        }
    }
    if (vertices != graph.m_vertices) return "conteo de vertices incoherente";
    if (logical != graph.m_edges || (!directed && entries - logical != logical))
        return "conteo de aristas o grados incoherente";
    return {};
}

#endif
