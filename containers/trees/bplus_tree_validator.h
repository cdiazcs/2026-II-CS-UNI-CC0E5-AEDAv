/** @brief Validador de invariantes del árbol B+ (ocupación, orden, separadores y enlaces). @file bplus_tree_validator.h @ingroup bplus */

#ifndef AEDAV_BPLUS_TREE_VALIDATOR_H
#define AEDAV_BPLUS_TREE_VALIDATOR_H

#include "bplus_tree.h"
#include <string>
#include <string_view>

/** @brief Comprueba las invariantes B+ bajo el mutex del árbol. */
template <typename Tree>
class BPlusTreeValidator {
public:
    struct Statistics {
        Size height{};
        Size pages{};
        Size leaves{};
        Size records{};
    };

private:
    using Page = typename Tree::Page;
    using Node = typename Tree::Node;

    const Tree& m_tree;
    const typename Tree::Compare m_compare{};
    Statistics m_stats{};
    std::string m_error;
    const Page* m_nextLeaf{};
    const Page* m_lastLeaf{};
    const Node* m_lastRecord{};

    bool fail(Size depth, Size page, std::string_view reason) {
        m_error = "Nivel " + std::to_string(depth) + ", pagina " + std::to_string(page) +
                  ": " + std::string(reason);
        return false;
    }

    bool visit_leaf(const Page& page, bool root, Size depth, Size id) {
        if (!page.m_records || page.m_children || page.m_separators ||
            page.childCount() || page.separatorCount())
            return fail(depth, id, "almacenamiento incompatible con una hoja");
        if (page.m_records->capacity() != page.recordSlots() ||
            page.recordCount() < (root ? Size{1} : page.minRecords()) ||
            page.recordCount() > page.recordCapacity())
            return fail(depth, id, "ocupacion o reserva invalida de hoja");
        if (m_stats.height && m_stats.height != depth)
            return fail(depth, id, "profundidad de hoja no uniforme");
        // Cada visita estructural debe consumir exactamente la siguiente hoja.
        if (&page != m_nextLeaf || page.prev() != m_lastLeaf)
            return fail(depth, id, "cadena de hojas incompatible con la jerarquia o pagina repetida");

        m_stats.height = depth;
        ++m_stats.leaves;
        m_lastLeaf = &page;
        m_nextLeaf = page.next();
        for (Index i{}; i < page.recordCount(); ++i) {
            const auto& record = page.record(i);
            if (m_lastRecord && !m_compare(m_lastRecord->value(), record.value()))
                return fail(depth, id, "registros fuera de orden o claves equivalentes");
            m_lastRecord = &record;
            ++m_stats.records;
        }
        return true;
    }

    bool visit(const Page* page, const Page* parent, Size depth, const Node*& first) {
        const Size id = ++m_stats.pages;
        if (!page) return fail(depth, id, "hijo activo nulo");
        // Desde una raíz con padre nulo, esta comprobación impide ciclos de ancestros.
        if (page->parent() != parent) return fail(depth, id, "padre incorrecto o pagina repetida");
        if (page->order() != m_tree.order()) return fail(depth, id, "orden de pagina distinto al del arbol");

        if (page->isLeaf()) {
            if (!visit_leaf(*page, !parent, depth, id)) return false;
            first = &page->record(0);
            return true;
        }
        if (page->role() != BPlusPageRole::Internal || page->m_records ||
            !page->m_children || !page->m_separators || page->prev() || page->next())
            return fail(depth, id, "almacenamiento incompatible con una interna");
        const Size children = page->childCount();
        if (children < (parent ? page->minChildren() : Size{2}) || children > page->childCapacity())
            return fail(depth, id, "ocupacion invalida de pagina interna");
        if (page->separatorCount() != children - 1)
            return fail(depth, id, "cantidad de separadores distinta de hijos menos uno");

        for (Index i{}; i < page->childSlots(); ++i)
            if ((page->m_children[i] != nullptr) != (i < children))
                return fail(depth, id, "slot de hijo incompatible con la cantidad activa");
        for (Index i{}; i < page->separatorSlots(); ++i) {
            if (page->m_separators[i].has_value() != (i < page->separatorCount()))
                return fail(depth, id, "slot de separador incompatible con la cantidad activa");
            if (i > 0 && i < page->separatorCount() &&
                !m_compare(page->separator(i - 1), page->separator(i)))
                return fail(depth, id, "separadores fuera de orden estricto");
        }

        for (Index i{}; i < children; ++i) {
            const Node* boundary{};
            if (!visit(page->child(i), page, depth + 1, boundary)) return false;
            if (!i) {
                first = boundary;
            } else {
                const auto& key = boundary->value();
                const auto& separator = page->separator(i - 1);
                if (m_compare(key, separator) || m_compare(separator, key))
                    return fail(depth, id, "separador distinto del primer registro del hijo siguiente");
            }
        }
        return true;
    }

public:
    explicit BPlusTreeValidator(const Tree& tree) : m_tree(tree) {}

    bool run() {
        std::lock_guard lock(m_tree.mutex());
        m_error.clear();
        m_stats = {};
        m_nextLeaf = m_tree.m_firstLeaf;
        m_lastLeaf = nullptr;
        m_lastRecord = nullptr;
        try {
            Page::validatedOrder(m_tree.order(), BPlusPageRole::Leaf);
            Page::validatedOrder(m_tree.order(), BPlusPageRole::Internal);
        } catch (const std::logic_error&) {
            return fail(0, 0, "orden del arbol invalido");
        }

        if (!m_tree.m_root) {
            return (!m_tree.m_firstLeaf && !m_tree.m_lastLeaf && !m_tree.size() && !m_tree.height()) ||
                   fail(0, 0, "estado vacio inconsistente");
        }

        const Node* first{};
        if (!visit(m_tree.m_root.get(), nullptr, 1, first)) return false;
        if (m_nextLeaf || m_lastLeaf != m_tree.m_lastLeaf)
            return fail(m_stats.height, m_stats.pages, "extremo final incorrecto o cadena directa ciclica");
        if (m_tree.size() != m_stats.records || m_tree.height() != m_stats.height)
            return fail(1, 1, "tamano o altura inconsistente");

        const Page* successor = nullptr;
        const Page* leaf = m_lastLeaf;
        for (Size i{}; i < m_stats.leaves; ++i) {
            if (!leaf || leaf->next() != successor)
                return fail(m_stats.height, i + 1, "cadena inversa no reciproca");
            successor = leaf;
            leaf = leaf->prev();
        }
        if (leaf || successor != m_tree.m_firstLeaf)
            return fail(m_stats.height, m_stats.leaves, "extremo inicial incorrecto o cadena inversa ciclica");
        return true;
    }

    const std::string& error() const noexcept { return m_error; }
    const Statistics& statistics() const noexcept { return m_stats; }
};

template <typename Tree>
std::string validateBPlusTree(const Tree& tree) {
    BPlusTreeValidator<Tree> validator(tree);
    validator.run();
    return validator.error();
}

#endif
