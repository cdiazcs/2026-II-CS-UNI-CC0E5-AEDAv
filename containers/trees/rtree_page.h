/** @brief Traits, registros, entradas y páginas del R-Tree. @file rtree_page.h @ingroup rtree */

#ifndef AEDAV_RTREE_PAGE_H
#define AEDAV_RTREE_PAGE_H

#include "rtree_split.h"
#include <memory>

namespace spatial {

/** @brief Rasgos del R-Tree: coordenada entera, valor, caja, área TXX y política de división. */
template <Coordinate Coord, typename T, typename Split = QuadraticSplitPolicy>
struct RTreeTraits {
    using CoordinateType = Coord;
    using Value = T;
    using Reference = Ref;
    using Box = Rectangle<Coord>;
    using AreaType = Area;
    using SplitPolicy = Split;
};

template <typename Traits> class BaseRTree;
template <typename Traits> class RTreePage;

/** @brief Registro real. El ordinal se conserva en snapshots y distingue duplicados. */
template <typename Traits>
struct RTreeRecord {
    typename Traits::Box bounds{};
    GeneralNode<typename Traits::Value> data{};
    Index ordinal{};

    RTreeRecord() = default;
    RTreeRecord(const typename Traits::Box& box, const typename Traits::Value& value, Ref ref, Index index)
        : bounds(box), data(value, ref), ordinal(index) {}
};

/** @brief Entrada con un registro de hoja o un hijo interno de propiedad exclusiva. */
template <typename Traits>
class RTreeEntry {
    friend class BaseRTree<Traits>;
    typename Traits::Box m_bounds{};
    std::unique_ptr<RTreeRecord<Traits>> m_record;
    std::unique_ptr<RTreePage<Traits>> m_child;

public:
    const auto& bounds() const noexcept { return m_bounds; }
    const auto* record() const noexcept { return m_record.get(); }
    const auto* child() const noexcept { return m_child.get(); }
};

/** @brief Página con M+1 posiciones para publicar un desbordamiento ya preparado. */
template <typename Traits>
class RTreePage {
    friend class BaseRTree<Traits>;
    std::unique_ptr<RTreeEntry<Traits>[]> m_entries;
    typename Traits::Box m_bounds{};
    Size m_count{};
    Index m_id{};
    bool m_leaf;
    bool m_isRoot{};

public:
    RTreePage(Size slots, bool leaf)
        : m_entries(std::make_unique<RTreeEntry<Traits>[]>(slots)), m_leaf(leaf) {}

    Index id() const noexcept { return m_id; }
    bool isLeaf() const noexcept { return m_leaf; }
    bool isRoot() const noexcept { return m_isRoot; }
    /** @brief Hijos de una página interna (0 en hojas), como en las páginas B para reutilizar BTreeLayout. */
    Size childCount() const noexcept { return m_leaf ? Size{} : m_count; }
    /** @brief Hijo `i` de una página interna. */
    const RTreePage* child(Index i) const { return entry(i).child(); }
    Size size() const noexcept { return m_count; }
    const auto& bounds() const noexcept { return m_bounds; }
    const auto& entry(Index i) const {
        if (i >= m_count) throw std::out_of_range("Índice de página R-Tree");
        return m_entries[i];
    }
};

}

#endif
