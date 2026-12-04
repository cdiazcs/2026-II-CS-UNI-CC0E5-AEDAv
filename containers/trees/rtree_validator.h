/** @brief Validador de ocupación, geometría exacta, ordinales y profundidad del R-Tree. @file rtree_validator.h @ingroup rtree */

#ifndef AEDAV_RTREE_VALIDATOR_H
#define AEDAV_RTREE_VALIDATOR_H

#include "rtree.h"
#include <optional>
#include <string>

namespace spatial {

/** @brief Resultado de validar un R-Tree: conteos y primer error encontrado. */
struct RTreeValidation {
    Size records{};
    Size pages{};
    Size height{};
    std::string error;
    explicit operator bool() const noexcept { return error.empty(); }
};

/** @brief Evalúa ocupación, roles, geometría exacta y profundidad sin modificar el índice. */
template <typename Traits>
RTreeValidation validateRTree(const BaseRTree<Traits>& tree) {
    using Page = RTreePage<Traits>;
    std::lock_guard lock(tree.mutex());
    RTreeValidation result;
    const auto expected = tree.size();
    const auto levels = tree.height();
    const auto capacity = tree.capacity();
    const auto minimum = tree.minimumOccupancy();
    const auto* root = tree.getRoot();
    if (!tree.validConfiguration(capacity, minimum)) {
        result.error = "Configuración R-Tree inválida";
        return result;
    }
    if (!root) {
        if (expected != 0 || levels != 0) result.error = "Raíz vacía con tamaño o altura no nulos";
        return result;
    }

    BaseVector<VectorAscTraits<bool>> seen;
    seen.reserve(expected);
    for (Index i{}; i < expected; ++i) seen.push_back(false);
    const auto visit = [&](this auto&& recurse, const Page& page, Size level) -> bool {
        const auto number = result.pages++;
        const auto fail = [&](std::string reason) {
            result.error = "Página " + std::to_string(number) + ", nivel " + std::to_string(level) +
                           ": " + std::move(reason);
            return false;
        };
        if (level > levels) return fail("profundidad excesiva o referencia cíclica");
        const auto lower = level == 1 ? (page.isLeaf() ? Size{1} : Size{2}) : minimum;
        if (page.size() < lower || page.size() > capacity) return fail("ocupación fuera del rango");
        if (!page.bounds().isValid()) return fail("MBR de página inválido");
        if (page.isLeaf() && level != levels) return fail("hoja fuera de la profundidad esperada");

        std::optional<typename Traits::Box> bounds;
        for (Index i{}; i < page.size(); ++i) {
            const auto& entry = page.entry(i);
            if (!entry.bounds().isValid() || !page.bounds().contains(entry.bounds()))
                return fail("entrada inválida o fuera del MBR");
            bounds = bounds ? bounds->unite(entry.bounds()) : entry.bounds();
            if (page.isLeaf()) {
                const auto* record = entry.record();
                if (entry.child() || !record || record->bounds != entry.bounds())
                    return fail("registro ausente o rol de hoja incoherente");
                if (record->ordinal >= expected || seen[record->ordinal].value())
                    return fail("ordinal de registro repetido o fuera de rango");
                seen[record->ordinal].value() = true;
                ++result.records;
            } else {
                const auto* child = entry.child();
                if (entry.record() || !child || entry.bounds() != child->bounds())
                    return fail("hijo ausente o MBR del hijo inexacto");
                if (!recurse(*child, level + 1)) return false;
            }
        }
        if (*bounds != page.bounds()) return fail("MBR de página inexacto");
        if (page.isLeaf()) result.height = level;
        return true;
    };

    if (visit(*root, 1) && (result.records != expected || result.height != levels))
        result.error = "Conteo o altura incoherente";
    return result;
}

}

#endif
