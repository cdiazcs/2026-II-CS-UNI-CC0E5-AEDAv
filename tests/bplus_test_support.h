#ifndef AEDAV_BPLUS_TEST_SUPPORT_H
#define AEDAV_BPLUS_TEST_SUPPORT_H

#include "../types.h"
#include <sstream>

namespace bplus_test {

template <typename Page>
struct Audit {
    using Node = typename Page::Node;
    const Page* nextLeaf{};
    const Page* previousLeaf{};
    const Node* previousRecord{};
    Size records{}, pages{}, leafDepth{};
    bool valid = true;
};

// Cotas de orden obtenidas del recorrido de registros, con la cadena cotejada en paralelo.
template <typename Page, typename Compare, typename Observe>
const typename Page::Node* visit(const Page& page, const Page* parent, Size level,
                                 Audit<Page>& audit, Compare compare, Observe& observe) {
    if (!audit.valid) return nullptr;
    ++audit.pages;
    audit.valid = page.parent() == parent;
    if (page.isLeaf()) {
        audit.valid = audit.valid && page.recordCount() > 0 && page.recordCount() <= page.recordCapacity() &&
                      (!parent || page.recordCount() >= page.minRecords()) &&
                      !page.childCount() && !page.separatorCount() &&
                      audit.nextLeaf == &page && page.prev() == audit.previousLeaf;
        if (!audit.valid) return nullptr;
        if (!audit.leafDepth) audit.leafDepth = level;
        audit.valid = audit.leafDepth == level;
        for (Index i{}; audit.valid && i < page.recordCount(); ++i) {
            const auto& node = page.record(i);
            if ((audit.previousRecord && !compare(audit.previousRecord->getValue(), node.getValue())) ||
                !observe(node)) audit.valid = false;
            audit.previousRecord = &node;
            ++audit.records;
        }
        audit.previousLeaf = &page;
        audit.nextLeaf = page.next();
        return &page.record(0);
    }
    audit.valid = audit.valid && !page.prev() && !page.next() && !page.recordCount() &&
                  page.childCount() >= (parent ? page.minChildren() : Size{2}) &&
                  page.childCount() <= page.childCapacity() &&
                  page.separatorCount() + 1 == page.childCount();
    const typename Page::Node* leftmost = nullptr;
    for (Index i{}; audit.valid && i < page.childCount(); ++i) {
        const auto* boundary = visit(*page.child(i), &page, level + 1, audit, compare, observe);
        if (!boundary) return nullptr;
        if (!i) leftmost = boundary;
        else {
            const auto key = boundary->getValue();
            const auto& sep = page.separator(i - 1);
            audit.valid = audit.valid && !compare(sep, key) && !compare(key, sep);
        }
    }
    return leftmost;
}

template <typename Tree, typename Observe>
auto inspect(const Tree& tree, Observe observe) {
    using Page = typename Tree::Page;
    Audit<Page> audit;
    audit.nextLeaf = tree.first();
    if (tree.root()) {
        const Page* parent = nullptr;
        visit(*tree.root(), parent, 1, audit, typename Tree::Compare{}, observe);
    }
    audit.valid = audit.valid && !audit.nextLeaf && audit.previousLeaf == tree.last() &&
                  audit.records == tree.size() && audit.leafDepth == tree.height();
    Size reverseCount{};
    const Page* successor = nullptr;
    for (const auto* leaf = tree.last(); audit.valid && leaf; leaf = leaf->prev()) {
        if (leaf->next() != successor || leaf->recordCount() > audit.records - reverseCount) {
            audit.valid = false;
            break;
        }
        reverseCount += leaf->recordCount();
        successor = leaf;
    }
    audit.valid = audit.valid && reverseCount == audit.records && successor == tree.first();
    return audit;
}

template <typename Page>
void describe(const Page& page, std::ostream& out) {
    out << &page << page.parent() << page.prev() << page.next();
    for (Index i{}; i < page.recordCount(); ++i) out << page.record(i);
    for (Index i{}; i < page.separatorCount(); ++i) out << page.separator(i) << ' ';
    for (Index i{}; i < page.childCount(); ++i) describe(*page.child(i), out);
}

template <typename Tree>
std::string snapshot(const Tree& tree) {
    std::ostringstream out;
    out << tree.size() << tree.height() << tree.first() << tree.last();
    if (tree.root()) describe(*tree.root(), out);
    return out.str();
}

} // namespace bplus_test

#endif
