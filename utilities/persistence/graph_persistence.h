/** @brief Formato versionado de archivo para grafos con carga transaccional. @file graph_persistence.h @ingroup persistence */

#ifndef AEDAV_GRAPH_PERSISTENCE_H
#define AEDAV_GRAPH_PERSISTENCE_H

#include "file_persistence.h"
#include "../../containers/graphs/graph_validator.h"
#include <charconv>

namespace graph_detail {
struct Stream {
    static bool header(std::istream& input, std::string_view name, Size& value) {
        std::string tag, digits;
        if (!(input >> tag >> digits) || tag != name) return false;
        const auto* end = digits.data() + digits.size();
        const auto parsed = std::from_chars(digits.data(), end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end;
    }

    struct Precision {
        std::ostream& stream;
        std::streamsize previous;
        ~Precision() { stream.precision(previous); }
    };

    template <typename Traits>
    static std::ostream& write(std::ostream& output, const Graph<Traits>& graph) {
        using G = Graph<Traits>;
        using Id = typename G::Id;
        using Data = typename G::VertexData;
        using Weight = typename G::Weight;
        const auto copy = graph.snapshot();
        const Precision restore{output, output.precision()};
        output.precision(std::max({restore.previous,
            std::streamsize{std::numeric_limits<Id>::max_digits10},
            std::streamsize{std::numeric_limits<typename G::Value>::max_digits10},
            std::streamsize{std::numeric_limits<Weight>::max_digits10}}));

        output << "GRAPH 1\nDIRECTED " << (copy.direction() == GraphDirection::Directed ? 1 : 0)
               << "\nVERTICES " << copy.vertexCount() << "\n[";
        const Char* separator = "";
        for (const auto& vertex : copy) {
            output << separator << HashEntry<Id, Data>(vertex.id(), vertex.data());
            separator = ",";
        }

        output << "]\nEDGES " << copy.edgeCount() << "\n[";
        separator = "";
        copy.visit_edges([&](const Id& origin, const auto& edge) {
            output << separator << '(' << HashEntry<Id, Id>(origin, edge.destination) << ','
                   << edge.weight << ')';
            separator = ",";
        });
        return output << "]\n";
    }

    template <typename Read>
    static bool read_section(std::istream& input, std::string_view name, Read read) {
        Size expected{}, count{};
        if (!header(input, name, expected)) return false;
        const bool parsed = container_stream_detail::read_node_sequence(input, [&] {
            if (count == expected || !read()) return false;
            ++count;
            return true;
        });
        return parsed && count == expected;
    }

    template <typename Traits>
    static std::istream& read(std::istream& input, Graph<Traits>& graph) {
        using G = Graph<Traits>;
        using Id = typename G::Id;
        using Weight = typename G::Weight;
        using container_stream_detail::expect;
        Size version{}, mode{};
        if (!header(input, "GRAPH", version) || version != 1 ||
            !header(input, "DIRECTED", mode) || mode > 1) {
            input.setstate(std::ios::failbit);
            return input;
        }

        G staged(mode == 1 ? GraphDirection::Directed : GraphDirection::Undirected);
        const bool vertices = read_section(input, "VERTICES", [&] {
            HashEntry<Id, typename G::VertexData> entry{};
            return (input >> entry) &&
                staged.addVertex(entry.getKey(), entry.getValue().value(), entry.getValue().getRef());
        });
        const bool edges = vertices && read_section(input, "EDGES", [&] {
            HashEntry<Id, Id> endpoints{};
            Weight weight{};
            if (!expect(input, '(') || !(input >> endpoints) || !expect(input, ',')) return false;
            if constexpr (std::is_unsigned_v<Weight>) {
                input >> std::ws;
                if (input.peek() == '-') return false;
            }
            return (input >> weight) && expect(input, ')') &&
                   staged.addEdge(endpoints.getKey(), endpoints.getValue(), weight);
        });
        if (!edges || !validateGraph(staged).empty()) {
            input.setstate(std::ios::failbit);
            return input;
        }
        graph = std::move(staged);
        return input;
    }
};
}

/** @brief Serializa una captura del grafo. El archivo contiene cada arista lógica una sola vez. */
template <typename Traits>
std::ostream& operator<<(std::ostream& output, const Graph<Traits>& graph) {
    return graph_detail::Stream::write(output, graph);
}

/** @brief Lee un grafo completo provisional y publica tras validar su estructura. */
template <typename Traits>
std::istream& operator>>(std::istream& input, Graph<Traits>& graph) {
    return graph_detail::Stream::read(input, graph);
}

/** @brief Reutiliza FilePersistence con publicación bajo el mutex y lectura fuera del destino. */
class GraphPersistence {
public:
    template <typename Traits>
    [[nodiscard]] static PersistenceResult save(const Graph<Traits>& graph, const std::filesystem::path& path) {
        return FilePersistence::save(graph, path);
    }

    template <typename Traits>
    [[nodiscard]] static PersistenceResult saveNew(const Graph<Traits>& graph, const std::filesystem::path& path) {
        return FilePersistence::saveNew(graph, path);
    }

    template <typename Traits>
    [[nodiscard]] static PersistenceResult load(Graph<Traits>& graph, const std::filesystem::path& path) {
        Graph<Traits> staged;
        const auto result = FilePersistence::load(staged, path);
        if (result) graph = std::move(staged);
        return result;
    }
};

#endif
