/** @brief R-Tree (Guttman) con inserción transaccional, búsqueda por intersección y estadísticas. @file rtree.h @ingroup rtree */

#ifndef AEDAV_RTREE_H
#define AEDAV_RTREE_H

#include "rtree_page.h"
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace spatial {

/** @brief Índice espacial con inserción transaccional mediante una preparación por ruta. */
template <typename Traits>
class BaseRTree {
public:
    using Box = typename Traits::Box;
    using Value = typename Traits::Value;
    using Page = RTreePage<Traits>;
    using Record = RTreeRecord<Traits>;
    using Result = BaseVector<VectorAscTraits<Record>>;

    /** @brief Conteo de divisiones de hoja, internas y de raíz. */
    struct Statistics {
        Size leafSplits{};
        Size internalSplits{};
        Size rootSplits{};
    };

private:
    using Entry = RTreeEntry<Traits>;
    using Owner = std::unique_ptr<Page>;

    struct Pending {
        Page* page;
        Box bounds;
        Index childIndex{};
        Owner sibling;
        SplitPlan<Box> split;
    };

    struct Descent { Page* page; Index child; };
    using Path = BaseVector<VectorAscTraits<Descent>>;

    mutable std::recursive_mutex m_mutex;
    Size m_capacity{4};
    Size m_minimum{2};
    Size m_size{};
    Size m_height{};
    Statistics m_stats;
    Owner m_root;

    Owner makePage(bool leaf) const { return std::make_unique<Page>(m_capacity + 1, leaf); }

    static Entry branch(Owner child) noexcept {
        Entry entry;
        entry.m_bounds = child->m_bounds;
        entry.m_child = std::move(child);
        return entry;
    }

    static void append(Page& page, Entry entry) noexcept {
        page.m_entries[page.m_count++] = std::move(entry);
    }

    static Index chooseChild(const Page& page, const Box& bounds) {
        Index selected{};
        auto best = std::pair{page.entry(0).bounds().enlargement(bounds), page.entry(0).bounds().area()};
        for (Index i{1}; i < page.size(); ++i) {
            const auto& region = page.entry(i).bounds();
            const auto candidate = std::pair{region.enlargement(bounds), region.area()};
            if (candidate < best) {
                best = candidate;
                selected = i;
            }
        }
        return selected;
    }

    Pending prepare(Page& page, const Box& incoming, const Pending* child, Index childIndex) const {
        Pending pending{.page = &page, .bounds = {}, .childIndex = childIndex, .sibling = {}, .split = {}};
        const bool grows = !child || child->sibling != nullptr;
        if (page.m_count < m_capacity || !grows) {
            pending.bounds = page.bounds().unite(incoming);
            return pending;
        }

        BaseVector<VectorAscTraits<Box>> boxes;
        boxes.reserve(m_capacity + 1);
        for (Index i{}; i < page.m_count; ++i)
            boxes.push_back(child && i == childIndex ? child->bounds : page.entry(i).bounds());
        boxes.push_back(child ? child->split.right : incoming);
        pending.split = Traits::SplitPolicy::split(boxes, m_minimum);
        if (pending.split.groups.size() != boxes.size())
            throw std::logic_error("La política espacial devolvió una cantidad incorrecta de grupos");

        // Recalcula las regiones desde la asignación para no confiar en MBR enviados por otra política.
        Size left{}, right{};
        for (Index i{}; i < boxes.size(); ++i) {
            const auto group = pending.split.groups[i].value();
            if (group != SplitGroup::Left && group != SplitGroup::Right)
                throw std::logic_error("La política espacial dejó una entrada sin grupo");
            auto& count = group == SplitGroup::Left ? left : right;
            auto& bounds = group == SplitGroup::Left ? pending.split.left : pending.split.right;
            bounds = count ? bounds.unite(boxes[i].value()) : boxes[i].value();
            ++count;
        }
        if (left < m_minimum || right < m_minimum || left > m_capacity || right > m_capacity)
            throw std::logic_error("La política espacial produjo una ocupación inválida");
        pending.bounds = pending.split.left;
        pending.sibling = makePage(page.isLeaf());
        return pending;
    }

    /** @brief Publica una página preparada. Solo transfiere propietarios y copia cajas. */
    void publish(Pending& pending) noexcept {
        auto& page = *pending.page;
        page.m_bounds = pending.bounds;
        if (!pending.sibling) return;

        auto& sibling = *pending.sibling;
        sibling.m_bounds = pending.split.right;
        Index left{};
        for (Index i{}; i < page.m_count; ++i) {
            if (pending.split.groups[i].value() == SplitGroup::Right) {
                append(sibling, std::move(page.m_entries[i]));
            } else {
                if (left != i) page.m_entries[left] = std::move(page.m_entries[i]);
                ++left;
            }
        }
        page.m_count = left;
        ++(page.isLeaf() ? m_stats.leafSplits : m_stats.internalSplits);
    }

    Owner clonePage(const Page& source) const {
        auto copy = makePage(source.isLeaf());
        copy->m_bounds = source.bounds();
        for (Index i{}; i < source.size(); ++i) {
            const auto& item = source.entry(i);
            Entry entry;
            entry.m_bounds = item.bounds();
            if (source.isLeaf()) entry.m_record = std::make_unique<Record>(*item.record());
            else entry.m_child = clonePage(*item.child());
            append(*copy, std::move(entry));
        }
        return copy;
    }

    static void collect(const Page& page, const Box& query, BaseVector<VectorAscTraits<const Record*>>& hits) {
        for (Index i{}; i < page.size(); ++i) {
            const auto& item = page.entry(i);
            if (!item.bounds().intersects(query)) continue;
            if (page.isLeaf()) hits.push_back(item.record());
            else collect(*item.child(), query, hits);
        }
    }

    void swapState(BaseRTree& other) noexcept {
        m_root.swap(other.m_root);
        std::swap(m_capacity, other.m_capacity);
        std::swap(m_minimum, other.m_minimum);
        std::swap(m_size, other.m_size);
        std::swap(m_height, other.m_height);
        std::swap(m_stats, other.m_stats);
    }

    void takeState(BaseRTree& other) noexcept {
        m_root = std::move(other.m_root);
        m_capacity = other.m_capacity;
        m_minimum = other.m_minimum;
        m_size = std::exchange(other.m_size, Size{});
        m_height = std::exchange(other.m_height, Size{});
        m_stats = std::exchange(other.m_stats, Statistics{});
    }

public:
    static bool validConfiguration(Size capacity, Size minimum) noexcept {
        return capacity >= 2 && minimum >= 1 && minimum <= capacity / 2 + capacity % 2 &&
            capacity < std::numeric_limits<Size>::max() / sizeof(Entry);
    }

    explicit BaseRTree(Size capacity = 4, std::optional<Size> minimum = std::nullopt)
        : m_capacity(capacity), m_minimum(minimum.value_or(capacity / 2)) {
        if (!validConfiguration(m_capacity, m_minimum))
            throw std::invalid_argument("Capacidad u ocupación mínima R-Tree inválida");
    }

    BaseRTree(const BaseRTree& other) {
        std::lock_guard lock(other.m_mutex);
        m_capacity = other.m_capacity;
        m_minimum = other.m_minimum;
        if (other.m_root) {
            m_root = clonePage(*other.m_root);
            m_root->m_isRoot = true;
        }
        m_size = other.m_size;
        m_height = other.m_height;
        m_stats = other.m_stats;
    }

    BaseRTree(BaseRTree&& other) {
        std::lock_guard lock(other.m_mutex);
        takeState(other);
    }

    BaseRTree& operator=(const BaseRTree& other) {
        if (this != &other) {
            BaseRTree copy(other);
            std::lock_guard lock(m_mutex);
            swapState(copy);
        }
        return *this;
    }

    BaseRTree& operator=(BaseRTree&& other) {
        if (this != &other) {
            Owner retired;
            std::scoped_lock lock(m_mutex, other.m_mutex);
            retired = std::move(m_root);
            takeState(other);
        }
        return *this;
    }

    /** @brief Conserva el estado anterior si falla la preparación. Admite cajas idénticas. */
    void insert(const Box& box, const Value& value, Ref ref = 0) {
        if (!box.isValid()) throw std::invalid_argument("Rectángulo de inserción inválido");
        std::lock_guard lock(m_mutex);
        if (m_size == std::numeric_limits<Size>::max()) throw std::length_error("R-Tree lleno");

        Entry record;
        record.m_bounds = box;
        record.m_record = std::make_unique<Record>(box, value, ref, m_size);
        if (!m_root) {
            auto leaf = makePage(true);
            leaf->m_bounds = box;
            leaf->m_isRoot = true;
            append(*leaf, std::move(record));
            m_root = std::move(leaf);
            m_size = m_height = 1;
            return;
        }

        // ChooseLeaf: conserva ruta e índice del hijo elegido para publicar de abajo hacia arriba.
        Path path;
        path.reserve(m_height);
        auto* page = m_root.get();
        while (!page->isLeaf()) {
            const auto selected = chooseChild(*page, box);
            path.push_back({page, selected});
            page = page->m_entries[selected].m_child.get();
        }
        auto pending = std::make_unique<Pending[]>(m_height);
        pending[0] = prepare(*page, box, nullptr, 0);
        for (Index i{1}; i < m_height; ++i) {
            const auto& step = path[path.size() - i].value();
            pending[i] = prepare(*step.page, box, &pending[i - 1], step.child);
        }
        auto& top = pending[m_height - 1];
        Owner newRoot;
        if (top.sibling) {
            newRoot = makePage(false);
            newRoot->m_bounds = top.bounds.unite(top.split.right);
            newRoot->m_isRoot = true;
        }

        append(*page, std::move(record));
        publish(pending[0]);
        // AdjustTree: sustituye la caja del hijo y agrega la hermana si hubo división.
        for (Index i{1}; i < m_height; ++i) {
            auto& current = pending[i];
            auto& child = pending[i - 1];
            current.page->m_entries[current.childIndex].m_bounds = child.bounds;
            if (child.sibling) append(*current.page, branch(std::move(child.sibling)));
            publish(current);
        }
        if (newRoot) {
            m_root->m_isRoot = false;
            append(*newRoot, branch(std::move(m_root)));
            append(*newRoot, branch(std::move(top.sibling)));
            m_root = std::move(newRoot);
            ++m_height;
            ++m_stats.rootSplits;
        }
        ++m_size;
    }

    /** @brief Devuelve copias de los registros que intersectan la consulta cerrada. */
    Result searchIntersecting(const Box& box) const {
        if (!box.isValid()) throw std::invalid_argument("Rectángulo de consulta inválido");
        std::lock_guard lock(m_mutex);
        BaseVector<VectorAscTraits<const Record*>> hits;
        if (m_root && m_root->bounds().intersects(box)) collect(*m_root, box, hits);
        Result result;
        result.reserve(hits.size());
        for (Index i{}; i < hits.size(); ++i) {
            const auto& record = *hits[i].value();
            result.push_back(record, record.data.getRef());
        }
        return result;
    }

    BaseRTree snapshot() const { return BaseRTree(*this); }

    void clear() {
        Owner retired;
        std::lock_guard lock(m_mutex);
        retired = std::move(m_root);
        m_height = m_size = 0;
        m_stats = {};
    }

    Size size() const { std::lock_guard lock(m_mutex); return m_size; }
    bool empty() const { return size() == 0; }
    Size height() const { std::lock_guard lock(m_mutex); return m_height; }
    Size capacity() const { std::lock_guard lock(m_mutex); return m_capacity; }
    Size minimumOccupancy() const { std::lock_guard lock(m_mutex); return m_minimum; }
    Statistics statistics() const { std::lock_guard lock(m_mutex); return m_stats; }
    std::recursive_mutex& mutex() const noexcept { return m_mutex; }

    /** @brief Observador prestado. Conservar el bloqueo mientras se recorre un árbol activo. */
    const Page* getRoot() const { std::lock_guard lock(m_mutex); return m_root.get(); }
};

/** @brief Alias del R-Tree con los rasgos indicados. */
template <typename Traits>
using RTree = BaseRTree<Traits>;

}

#endif
