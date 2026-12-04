/** @brief Layout de consola para B+ sobre BTreeLayout, con enlaces entre hojas. @file bplus_tree_layout.h @ingroup bplus */

#ifndef AEDAV_BPLUS_TREE_LAYOUT_H
#define AEDAV_BPLUS_TREE_LAYOUT_H

#include "btree_layout.h"
#include <optional>

/** @brief Proyecta páginas B+ con el layout multipágina; una arista LeafLink une hojas vecinas. */
template <typename Key = std::nullopt_t>
class BPlusTreeLayout {
    Key m_query;

public:
    BPlusTreeLayout() requires std::is_same_v<Key, std::nullopt_t> : m_query(std::nullopt) {}
    explicit BPlusTreeLayout(Key query) : m_query(std::move(query)) {}

    template <typename Tree>
    VisualGraph operator()(const Tree& tree) const {
        using Page = typename Tree::Page;
        std::lock_guard lock(tree.mutex());
        SimpleVector<const Page*> path;
        const Page* hit{};
        std::optional<Index> record;
        if constexpr (!std::is_same_v<Key, std::nullopt_t>) {
            tree.visitSearchPath(m_query, [&](const Page& page, std::optional<Index> index) {
                path.push_back(&page);
                if (index) {
                    hit = &page;
                    record = index;
                }
            });
        }

        SimpleVector<VisualEdge> leafLinks;
        const Page* previousLeaf{};
        TX previousId = -1;
        TX nextId{};
        const auto label = [&](const Page& page, BTreeRole) {
            // BTreeLayout formatea las páginas en el mismo orden en que asigna sus IDs.
            const TX id = nextId++;
            std::ostringstream out;
            for (const auto& item : path) {
                if (item.value() == &page) {
                    out << '*';
                    break;
                }
            }
            if (page.isLeaf()) {
                if (previousLeaf && previousLeaf->next() == &page && page.prev() == previousLeaf)
                    leafLinks.push_back({previousId, id, VisualEdgeRole::LeafLink});
                previousLeaf = &page;
                previousId = id;
                out << "H[";
                for (Index i{}; i < page.recordCount(); ++i) {
                    if (i) out << ',';
                    const bool selected = hit == &page && record == i;
                    if (selected) out << '>';
                    out << page.record(i);
                    if (selected) out << '<';
                }
            } else {
                out << "I[";
                for (Index i{}; i < page.separatorCount(); ++i) {
                    if (i) out << '|';
                    out << page.separator(i);
                }
            }
            out << ']';
            return out.str();
        };

        auto graph = BTreeLayout(label, 3, 3).with_links(BTreeLinks::Edges)(tree);
        for (const auto& item : leafLinks) graph.edges.push_back(item.value());
        return graph;
    }
};

#endif
