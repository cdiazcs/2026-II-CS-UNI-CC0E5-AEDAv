/** @brief Página B+: hojas con registros enlazados e internas con separadores. @file bplus_page.h @ingroup bplus */

#ifndef AEDAV_BPLUS_PAGE_H
#define AEDAV_BPLUS_PAGE_H

#include "../vector.h"
#include "../../types.h"
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

enum class BPlusPageRole { Leaf, Internal };

template <typename Traits, template <typename> typename... Mixins>
class BaseBPlusTree;

template <typename Tree>
class BPlusTreeValidator;

/** @brief Almacenamiento local de una página B+, con un slot transitorio de desbordamiento. */
template <typename T, typename Cmp = std::less<T>>
class BPlusPage {
public:
    using value_type = T;
    using Compare = Cmp;
    using Node = GeneralNode<T>;
    using Separator = T;
    using PagePtr = BPlusPage*;
    using PageOwner = std::unique_ptr<BPlusPage>;

    static constexpr Size MinOrder = 3;
    static constexpr Size DefaultOrder = 5;

private:
    template <typename Traits, template <typename> typename... Mixins>
    friend class BaseBPlusTree;

    template <typename Tree>
    friend class BPlusTreeValidator;

    using Records = BaseVector<VectorAscTraits<T>>;
    using SeparatorSlot = std::optional<Separator>;

    const BPlusPageRole m_role;
    const Size m_order;
    std::unique_ptr<Records> m_records;
    std::unique_ptr<SeparatorSlot[]> m_separators;
    std::unique_ptr<PageOwner[]> m_children;
    Size m_separatorCount{};
    Size m_childCount{};
    PagePtr m_parent{};
    PagePtr m_prev{};
    PagePtr m_next{};

    template <typename Element>
    static void checkBytes(Size count) {
        if (count > std::numeric_limits<Size>::max() / sizeof(Element))
            throw std::length_error("La reserva de pagina B+ excede Size en bytes");
    }

    void requireRole(BPlusPageRole role) const {
        if (m_role != role) throw std::logic_error("Operacion incompatible con el rol de la pagina B+");
    }

    static void checkIndex(Index index, Size bound) {
        if (index >= bound) throw std::out_of_range("Indice fuera de la pagina B+");
    }

    template <typename PrecedesBoundary>
    static Index partitionBoundary(Size count, PrecedesBoundary precedes) {
        Index first{};
        Index last = count;
        while (first < last) {
            const Index mid = first + (last - first) / 2;
            if (precedes(mid)) first = mid + 1;
            else last = mid;
        }
        return first;
    }

    // El llamador comprueba la capacidad, la posición y la propiedad antes de publicar.
    PagePtr adoptDetachedChild(Index index, PageOwner&& owner) noexcept {
        for (Index i = childCount(); i > index; --i)
            m_children[i] = std::move(m_children[i - 1]);
        m_children[index] = std::move(owner);
        ++m_childCount;
        m_children[index]->m_parent = this;
        return m_children[index].get();
    }

    PageOwner detachChild(Index index) noexcept {
        auto removed = std::move(m_children[index]);
        for (Index i = index + 1; i < childCount(); ++i)
            m_children[i - 1] = std::move(m_children[i]);
        --m_childCount;
        removed->m_parent = nullptr;
        return removed;
    }

    // La página preparada ya contiene los datos y propietarios de reemplazo.
    void publishRemoval(BPlusPage& prepared) noexcept {
        if (isLeaf()) {
            m_records.swap(prepared.m_records);
        } else {
            m_children.swap(prepared.m_children);
            m_separators.swap(prepared.m_separators);
            std::swap(m_childCount, prepared.m_childCount);
            std::swap(m_separatorCount, prepared.m_separatorCount);
            for (Index i{}; i < childCount(); ++i) m_children[i]->m_parent = this;
        }
    }

    // Publica una división preparada. La izquierda conserva su identidad.
    void publishLeafSplit(BPlusPage& preparedLeft, BPlusPage& right) noexcept {
        m_records.swap(preparedLeft.m_records);
        right.m_next = m_next;
        right.m_prev = this;
        if (m_next) m_next->m_prev = &right;
        m_next = &right;
    }

    // Los separadores de ambas mitades ya están preparados; solo se mueven propietarios.
    void publishInternalSplit(Index childIndex, PageOwner&& pending,
                              BPlusPage& preparedLeft, BPlusPage& right) noexcept {
        adoptDetachedChild(childIndex, std::move(pending));
        m_separators.swap(preparedLeft.m_separators);
        std::swap(m_separatorCount, preparedLeft.m_separatorCount);

        const Size leftChildren = separatorCount() + 1;
        for (Index i = leftChildren; i < m_childCount; ++i)
            right.adoptDetachedChild(right.childCount(), std::move(m_children[i]));
        m_childCount = leftChildren;
    }

public:
    /** @brief Valida la capacidad física y su tamaño en bytes antes de reservar. */
    static Size validatedOrder(Size order, BPlusPageRole role) {
        if (order < MinOrder) throw std::invalid_argument("El orden B+ debe ser al menos 3");
        if (order == std::numeric_limits<Size>::max())
            throw std::length_error("El orden B+ no deja espacio para el desbordamiento");
        switch (role) {
        case BPlusPageRole::Leaf:
            checkBytes<Node>(order);
            break;
        case BPlusPageRole::Internal:
            checkBytes<SeparatorSlot>(order);
            checkBytes<PageOwner>(order + 1);
            break;
        default:
            throw std::invalid_argument("Rol de pagina B+ desconocido");
        }
        return order;
    }

    explicit BPlusPage(BPlusPageRole role, Size order = DefaultOrder)
        : m_role(role), m_order(validatedOrder(order, role)) {
        if (isLeaf()) {
            m_records = std::make_unique<Records>();
            m_records->reserve(recordSlots());
        } else {
            m_separators = std::make_unique<SeparatorSlot[]>(separatorSlots());
            m_children = std::make_unique<PageOwner[]>(childSlots());
        }
    }

    BPlusPage(const BPlusPage&) = delete;
    BPlusPage& operator=(const BPlusPage&) = delete;
    BPlusPage(BPlusPage&&) = delete;
    BPlusPage& operator=(BPlusPage&&) = delete;
    ~BPlusPage() { unlinkLeaf(); }

    BPlusPageRole role() const noexcept { return m_role; }
    bool isLeaf() const noexcept { return m_role == BPlusPageRole::Leaf; }
    bool isRoot() const noexcept { return m_parent == nullptr; }
    Size order() const noexcept { return m_order; }

    Size recordCapacity() const noexcept { return isLeaf() ? m_order - 1 : 0; }
    Size minRecords() const noexcept { return isLeaf() ? m_order / 2 : 0; }
    Size separatorCapacity() const noexcept { return isLeaf() ? 0 : m_order - 1; }
    Size childCapacity() const noexcept { return isLeaf() ? 0 : m_order; }
    Size minChildren() const noexcept { return isLeaf() ? 0 : m_order / 2 + m_order % 2; }

    Size recordSlots() const noexcept { return isLeaf() ? m_order : 0; }
    Size separatorSlots() const noexcept { return isLeaf() ? 0 : m_order; }
    Size childSlots() const noexcept { return isLeaf() ? 0 : m_order + 1; }

    Size recordCount() const noexcept { return isLeaf() ? m_records->size() : 0; }
    Size separatorCount() const noexcept { return m_separatorCount; }
    Size childCount() const noexcept { return m_childCount; }

    const Node& record(Index index) const {
        requireRole(BPlusPageRole::Leaf);
        return std::as_const(*m_records)[index];
    }

    Node& record(Index index) {
        requireRole(BPlusPageRole::Leaf);
        return (*m_records)[index];
    }

    const Separator& separator(Index index) const {
        requireRole(BPlusPageRole::Internal);
        checkIndex(index, separatorCount());
        return *m_separators[index];
    }

    const BPlusPage* child(Index index) const {
        requireRole(BPlusPageRole::Internal);
        checkIndex(index, childCount());
        return m_children[index].get();
    }

    PagePtr child(Index index) {
        requireRole(BPlusPageRole::Internal);
        checkIndex(index, childCount());
        return m_children[index].get();
    }

    std::optional<Index> childIndex(const BPlusPage& page) const {
        requireRole(BPlusPageRole::Internal);
        for (Index i{}; i < childCount(); ++i)
            if (m_children[i].get() == &page) return i;
        return std::nullopt;
    }

    PagePtr parent() noexcept { return m_parent; }
    const BPlusPage* parent() const noexcept { return m_parent; }
    PagePtr prev() noexcept { return m_prev; }
    const BPlusPage* prev() const noexcept { return m_prev; }
    PagePtr next() noexcept { return m_next; }
    const BPlusPage* next() const noexcept { return m_next; }

    /** @brief Une el final de una cadena con el inicio de otra, sin transferir propiedad. */
    void linkNext(BPlusPage& successor) {
        requireRole(BPlusPageRole::Leaf);
        successor.requireRole(BPlusPageRole::Leaf);
        if (m_next || successor.m_prev) throw std::invalid_argument("Los extremos de las hojas ya estan enlazados");
        for (auto* page = &successor; page; page = page->m_next)
            if (page == this) throw std::invalid_argument("El enlace de hojas no puede formar un ciclo");
        m_next = &successor;
        successor.m_prev = this;
    }

    /** @brief Retira la hoja y reconecta sus vecinos; también se usa al destruirla. */
    void unlinkLeaf() noexcept {
        if (m_prev) m_prev->m_next = m_next;
        if (m_next) m_next->m_prev = m_prev;
        m_prev = nullptr;
        m_next = nullptr;
    }

    /** @brief Inserta por posición y conserva los registros activos si la preparación lanza. */
    void insertRecord(Index index, const T& value, Ref ref = 0) {
        requireRole(BPlusPageRole::Leaf);
        const Size count = recordCount();
        checkIndex(index, count + 1);
        if (count == recordSlots()) throw std::length_error("Pagina hoja B+ sin espacio fisico");
        if (index == count) {
            m_records->push_back(value, ref);
            return;
        }

        if constexpr (std::is_nothrow_copy_assignable_v<Node>) {
            const Node inserted(value, ref);
            auto& records = *m_records;
            records.push_back(value, ref);
            for (Index i = count; i > index; --i)
                records[i] = records[i - 1];
            records[index] = inserted;
        } else {
            auto staged = std::make_unique<Records>();
            staged->reserve(recordSlots());
            for (Index i{}; i <= count; ++i) {
                if (i == index) staged->push_back(value, ref);
                if (i < count) {
                    const auto& node = record(i);
                    staged->push_back(node.getValue(), node.getRef());
                }
            }
            m_records.swap(staged);
        }
    }

    Node eraseRecord(Index index) {
        const Node removed = record(index);
        auto& records = *m_records;
        for (Index i = index + 1; i < recordCount(); ++i)
            records[i - 1] = records[i];
        records.pop_back();
        return removed;
    }

    /** @brief Inserta un separador y preserva las claves activas si la preparación falla. */
    void insertSeparator(Index index, const Separator& value) {
        requireRole(BPlusPageRole::Internal);
        const Size count = separatorCount();
        checkIndex(index, count + 1);
        if (count == separatorSlots()) throw std::length_error("Pagina interna B+ sin slots de separadores");

        if (index == count) {
            m_separators[count].emplace(value);
        } else {
            const Separator inserted(value);
            auto shift = [&](auto& slots) {
                slots[count].emplace(*slots[count - 1]);
                for (Index i = count - 1; i > index; --i) *slots[i] = *slots[i - 1];
                *slots[index] = inserted;
            };
            if constexpr (std::is_nothrow_copy_assignable_v<Separator>) {
                shift(m_separators);
            } else {
                auto staged = std::make_unique<SeparatorSlot[]>(separatorSlots());
                for (Index i{}; i < count; ++i) staged[i].emplace(separator(i));
                shift(staged);
                m_separators.swap(staged);
            }
        }
        ++m_separatorCount;
    }

    /** @brief Sustituye una clave activa sin alterar los separadores si la preparación falla. */
    void replaceSeparator(Index index, const Separator& value) {
        requireRole(BPlusPageRole::Internal);
        checkIndex(index, separatorCount());
        if constexpr (std::is_nothrow_copy_assignable_v<Separator>) {
            *m_separators[index] = value;
        } else {
            auto staged = std::make_unique<SeparatorSlot[]>(separatorSlots());
            for (Index i{}; i < separatorCount(); ++i)
                staged[i].emplace(i == index ? value : separator(i));
            m_separators.swap(staged);
        }
    }

    Separator eraseSeparator(Index index) {
        const Separator removed = separator(index);
        for (Index i = index + 1; i < separatorCount(); ++i)
            *m_separators[i - 1] = *m_separators[i];
        m_separators[--m_separatorCount].reset();
        return removed;
    }

    /** @brief Transfiere el propietario solo después de validar todas las precondiciones. */
    PagePtr insertChild(Index index, PageOwner&& owner) {
        requireRole(BPlusPageRole::Internal);
        checkIndex(index, childCount() + 1);
        if (childCount() == childSlots()) throw std::length_error("Pagina interna B+ sin slots de hijos");
        if (!owner || owner->m_parent) throw std::invalid_argument("El hijo B+ debe existir y estar desligado");
        for (auto* ancestor = this; ancestor; ancestor = ancestor->m_parent)
            if (ancestor == owner.get()) throw std::invalid_argument("La insercion formaria un ciclo de propiedad");

        return adoptDetachedChild(index, std::move(owner));
    }

    PageOwner extractChild(Index index) {
        requireRole(BPlusPageRole::Internal);
        checkIndex(index, childCount());
        return detachChild(index);
    }

    /// Busca por partición binaria la primera posición compatible con Compare.
    Index lowerBound(const T& value) const {
        requireRole(BPlusPageRole::Leaf);
        const Compare compare{};
        return partitionBoundary(recordCount(), [&](Index i) { return compare(record(i).value(), value); });
    }

    Index childPosition(const T& value) const {
        requireRole(BPlusPageRole::Internal);
        const Compare compare{};
        return partitionBoundary(separatorCount(), [&](Index i) { return !compare(value, separator(i)); });
    }
};

#endif
