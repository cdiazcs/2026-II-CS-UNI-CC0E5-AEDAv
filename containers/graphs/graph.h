/** @brief Grafo simple ponderado (dirigido o no) con índice HashTable y listas de adyacencia. @file graph.h @ingroup graphs */

#ifndef AEDAV_GRAPH_H
#define AEDAV_GRAPH_H

#include "../hash_table.h"
#include "../vector.h"
#include <compare>
#include <concepts>
#include <functional>
#include <limits>
#include <optional>

enum class GraphDirection { Undirected, Directed };

/** @brief Rasgos de un grafo simple. Hash debe ser coherente con la equivalencia inducida por IdOrder. */
template <typename Id, typename Value, typename Cost, typename Hasher = std::hash<Id>,
          typename IdOrder = std::less<Id>, typename CostOrder = std::less<Cost>>
    requires (!std::floating_point<Cost>) // Costos enteros o tipos propios; nunca punto flotante.
struct GraphTraits {
    using Identifier = Id;
    using Payload = Value;
    using Weight = Cost;
    using Hash = Hasher;
    using IdentifierOrder = IdOrder;
    using WeightOrder = CostOrder;
};

template <typename Id, typename Weight>
struct GraphEdge {
    Id destination;
    Weight weight;
};

template <typename Traits>
class Graph;

namespace graph_detail {
struct Stream;
// La clave comparte el Id inmutable con el vértice; copiar la entrada AVL no copia Id.
template <typename Traits>
struct Key {
    using Id = typename Traits::Identifier;
    using Order = typename Traits::IdentifierOrder;
    std::shared_ptr<const Id> id;
    Size hash{};

    static Key make(const Id& value) {
        return {std::make_shared<const Id>(value), typename Traits::Hash{}(value)};
    }

    std::weak_ordering operator<=>(const Key& other) const {
        if (hash != other.hash) return hash <=> other.hash;
        const Order order{};
        if (order(*id, *other.id)) return std::weak_ordering::less;
        if (order(*other.id, *id)) return std::weak_ordering::greater;
        return std::weak_ordering::equivalent;
    }
};

template <typename Traits>
using Edge = GraphEdge<typename Traits::Identifier, typename Traits::Weight>;

template <typename Traits>
class Vertex {
    friend class Graph<Traits>;
    using EdgeList = BaseVector<VectorAscTraits<std::shared_ptr<const Edge<Traits>>>>;
    Key<Traits> m_key;
    GeneralNode<typename Traits::Payload> m_data;
    EdgeList m_edges;

public:
    using Delim = typename GeneralNode<typename Traits::Payload>::Delim;

    Vertex(const Key<Traits>& key, const typename Traits::Payload& payload, Ref ref)
        : m_key(key), m_data(payload, ref) {}

    const auto& id() const { return *m_key.id; }
    const auto& data() const { return m_data; }
};

template <typename Traits>
using IndexTraits = HashTableTraits<Key<Traits>, std::shared_ptr<Vertex<Traits>>>;

template <typename Traits>
class Iterator : public GeneralIterator<Iterator<Traits>, const Vertex<Traits>> {
    using Base = GeneralIterator<Iterator<Traits>, const Vertex<Traits>>;
    using Inner = typename IndexTraits<Traits>::ForwardIterator;
    Inner m_current;
    Inner m_end;

    void sync() {
        this->m_ptr = m_current != m_end ? (*m_current).value().getValue().get() : nullptr;
    }

public:
    Iterator(Inner current, Inner end) : Base(nullptr), m_current(current), m_end(end) { sync(); }

    Iterator& operator++() {
        ++m_current;
        sync();
        return *this;
    }
};

template <typename Traits>
struct IterableTraits {
    using value_type = Vertex<Traits>;
    using Node = Vertex<Traits>;
    using ForwardIterator = Iterator<Traits>;
};
}

/** @brief Grafo simple ponderado (índice HashTable, listas BaseVector); recorrer iteradores bajo el mutex. */
template <typename Traits>
class Graph : public Callable<graph_detail::IterableTraits<Traits>> {
public:
    using Id = typename Traits::Identifier;
    using Value = typename Traits::Payload;
    using Weight = typename Traits::Weight;
    using WeightOrder = typename Traits::WeightOrder;
    using Edge = graph_detail::Edge<Traits>;
    using Neighbors = BaseVector<VectorAscTraits<Edge>>;
    using VertexData = GeneralNode<Value>;
    using ForwardIterator = graph_detail::Iterator<Traits>;

private:
    using Key = graph_detail::Key<Traits>;
    using Vertex = graph_detail::Vertex<Traits>;
    using Table = HashTable<graph_detail::IndexTraits<Traits>>;
    struct Removal { Vertex* vertex; Index edge; };

    Table m_index;
    GraphDirection m_direction;
    Size m_vertices{};
    Size m_edges{};

    static bool equivalent(const Id& a, const Id& b) {
        const typename Traits::IdentifierOrder order{};
        return !order(a, b) && !order(b, a);
    }

    static bool valid_weight(const Weight& weight) {
        return !(weight < Weight{});
    }

    Vertex* lookup(const Key& key) const {
        const auto* entry = m_index.lookup(key);
        return entry ? entry->get() : nullptr;
    }

    Vertex* lookup(const Id& id) const { return lookup(Key::make(id)); }

    static const auto& edges_of(const Vertex& vertex) { return vertex.m_edges; }

    static Index edge_position(const Vertex& source, const Id& destination) {
        Index i{};
        while (i < source.m_edges.size() && !equivalent(source.m_edges[i].value()->destination, destination))
            ++i;
        return i;
    }

    static void reserve_one(Vertex& vertex) {
        auto& list = vertex.m_edges;
        if (list.size() != list.capacity()) return;
        const auto limit = std::numeric_limits<Size>::max() / sizeof(typename Vertex::EdgeList::Node);
        if (list.size() == limit) throw std::length_error("Adyacencia sin capacidad");
        list.reserve(list.size() == 0 ? std::min(Size{10}, limit)
                                      : list.size() + std::min(list.size(), limit - list.size()));
    }

    static void discard(Vertex& vertex, Index index) {
        auto& list = vertex.m_edges;
        list[index].value() = std::move(list.back().value());
        list.back().value().reset();
        list.pop_back();
    }

    void take(Graph& other) {
        m_index = std::move(other.m_index);
        m_direction = other.m_direction;
        m_vertices = std::exchange(other.m_vertices, Size{});
        m_edges = std::exchange(other.m_edges, Size{});
    }

    /** @brief Enumera cada arista lógica una vez, con el grafo bloqueado. */
    template <typename Visit>
    void visit_edges(Visit visit) const {
        for (const auto& vertex : *this) {
            for (Index i{}; i < vertex.m_edges.size(); ++i) {
                const auto& edge = *vertex.m_edges[i].value();
                if (m_direction == GraphDirection::Directed ||
                    typename Traits::IdentifierOrder{}(vertex.id(), edge.destination))
                    visit(vertex.id(), edge);
            }
        }
    }

    friend struct graph_detail::Stream;

    template <typename T>
    friend std::string validateGraph(const Graph<T>&);

public:
    explicit Graph(GraphDirection direction = GraphDirection::Undirected) : m_direction(direction) {}

    Graph(const Graph& other) : Graph() {
        std::lock_guard lock(other.mutex());
        m_direction = other.m_direction;
        for (const auto& vertex : other) {
            addVertex(vertex.id(), vertex.data().value(), vertex.data().getRef());
            auto& edges = lookup(vertex.id())->m_edges;
            edges.reserve(vertex.m_edges.size());
            for (Index i{}; i < vertex.m_edges.size(); ++i)
                edges.push_back(std::make_shared<const Edge>(*vertex.m_edges[i].value()));
        }
        m_edges = other.m_edges;
    }

    Graph(Graph&& other) : Graph() {
        std::lock_guard lock(other.mutex());
        take(other);
    }

    Graph& operator=(const Graph& other) {
        if (this != &other) {
            Graph staged(other);
            *this = std::move(staged);
        }
        return *this;
    }

    Graph& operator=(Graph&& other) {
        if (this != &other) {
            std::scoped_lock lock(mutex(), other.mutex());
            take(other);
        }
        return *this;
    }

    std::recursive_mutex& mutex() const override { return m_index.mutex(); }

    ForwardIterator begin() const override {
        std::lock_guard lock(mutex());
        return {m_index.begin(), m_index.end()};
    }

    ForwardIterator end() const override {
        return {m_index.end(), m_index.end()};
    }

    bool addVertex(const Id& id, const Value& value = Value{}, Ref ref = 0) {
        std::lock_guard lock(mutex());
        const auto key = Key::make(id);
        if (lookup(key)) return false;
        const auto vertex = std::make_shared<Vertex>(key, value, ref);
        m_index.push_back(typename Table::Pair(key, vertex));
        ++m_vertices;
        return true;
    }

    bool addEdge(const Id& origin, const Id& destination, const Weight& weight) {
        std::lock_guard lock(mutex());
        if (!valid_weight(weight)) return false;
        auto* from = lookup(origin);
        auto* to = lookup(destination);
        if (!from || !to || from == to || edge_position(*from, to->id()) != from->m_edges.size()) return false;

        const auto forward = std::make_shared<const Edge>(to->id(), weight);
        const bool reciprocal = m_direction == GraphDirection::Undirected;
        const auto backward = reciprocal ? std::make_shared<const Edge>(from->id(), weight) : nullptr;
        reserve_one(*from);
        if (reciprocal) reserve_one(*to);
        from->m_edges.push_back(forward);
        if (reciprocal) to->m_edges.push_back(backward);
        ++m_edges;
        return true;
    }

    bool removeEdge(const Id& origin, const Id& destination) {
        std::lock_guard lock(mutex());
        auto* from = lookup(origin);
        auto* to = lookup(destination);
        if (!from || !to) return false;
        const auto forward = edge_position(*from, to->id());
        if (forward == from->m_edges.size()) return false;
        if (m_direction == GraphDirection::Undirected) {
            const auto backward = edge_position(*to, from->id());
            discard(*to, backward);
        }
        discard(*from, forward);
        --m_edges;
        return true;
    }

    bool removeVertex(const Id& id) {
        std::lock_guard lock(mutex());
        const auto key = Key::make(id);
        const auto* removed = lookup(key);
        if (!removed) return false;
        const auto outgoing = removed->m_edges.size();
        BaseVector<VectorAscTraits<Removal>> removals;

        if (m_direction == GraphDirection::Undirected) {
            removals.reserve(outgoing);
            for (Index i{}; i < outgoing; ++i) {
                auto* neighbor = lookup(removed->m_edges[i].value()->destination);
                removals.push_back({neighbor, edge_position(*neighbor, removed->id())});
            }
        } else {
            for (const auto& node : m_index) {
                auto* neighbor = node.value().getValue().get();
                if (neighbor == removed) continue;
                const auto position = edge_position(*neighbor, removed->id());
                if (position != neighbor->m_edges.size()) removals.push_back({neighbor, position});
            }
        }

        m_index.erase(key);
        for (Index i{}; i < removals.size(); ++i)
            discard(*removals[i].value().vertex, removals[i].value().edge);
        m_edges -= outgoing;
        if (m_direction == GraphDirection::Directed) m_edges -= removals.size();
        --m_vertices;
        return true;
    }

    bool containsVertex(const Id& id) const {
        std::lock_guard lock(mutex());
        return lookup(id) != nullptr;
    }

    bool containsEdge(const Id& origin, const Id& destination) const {
        std::lock_guard lock(mutex());
        const auto* vertex = lookup(origin);
        return vertex && edge_position(*vertex, destination) != vertex->m_edges.size();
    }

    std::optional<VertexData> findVertex(const Id& id) const {
        std::lock_guard lock(mutex());
        const auto* vertex = lookup(id);
        return vertex ? std::optional<VertexData>(vertex->data()) : std::nullopt;
    }

    Neighbors neighbors(const Id& id) const {
        std::lock_guard lock(mutex());
        Neighbors result;
        if (const auto* vertex = lookup(id)) {
            result.reserve(vertex->m_edges.size());
            for (Index i{}; i < vertex->m_edges.size(); ++i) result.push_back(*vertex->m_edges[i].value());
        }
        return result;
    }

    Size vertexCount() const { std::lock_guard lock(mutex()); return m_vertices; }
    Size edgeCount() const { std::lock_guard lock(mutex()); return m_edges; }
    Size size() const { return vertexCount(); }
    bool empty() const override { return vertexCount() == 0; }
    GraphDirection direction() const { std::lock_guard lock(mutex()); return m_direction; }

    Size outDegree(const Id& id) const {
        std::lock_guard lock(mutex());
        const auto* vertex = lookup(id);
        return vertex ? vertex->m_edges.size() : 0;
    }

    Size inDegree(const Id& id) const {
        std::lock_guard lock(mutex());
        if (m_direction == GraphDirection::Undirected) return outDegree(id);
        if (!lookup(id)) return 0;
        Size count{};
        for (const auto& vertex : *this)
            count += edge_position(vertex, id) != vertex.m_edges.size();
        return count;
    }

    /** @brief Grado no dirigido. Devuelve nullopt en modo dirigido. */
    std::optional<Size> degree(const Id& id) const {
        std::lock_guard lock(mutex());
        return m_direction == GraphDirection::Undirected ? std::optional<Size>(outDegree(id)) : std::nullopt;
    }

    /** @brief Copia independiente y coherente, con su propio índice y mutex. */
    Graph snapshot() const { return Graph(*this); }

    void clear() {
        std::lock_guard lock(mutex());
        m_index.clear();
        m_vertices = m_edges = 0;
    }
};

#endif
