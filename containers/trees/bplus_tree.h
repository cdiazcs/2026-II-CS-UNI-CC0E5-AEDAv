/** @brief Árbol B+ con registros en hojas enlazadas, rangos y snapshot concurrente. @file bplus_tree.h @ingroup bplus */

#ifndef AEDAV_BPLUS_TREE_H
#define AEDAV_BPLUS_TREE_H

#include "bplus_page.h"
#include "../core/direction.h"
#include "../core/general_container.h"
#include "../core/general_iterator.h"
#include "../core/mixins.h"

template <typename T, typename Cmp, Direction Dir>
class BPlusIterator : public GeneralIterator<BPlusIterator<T, Cmp, Dir>, GeneralNode<T>> {
    using Parent = GeneralIterator<BPlusIterator<T, Cmp, Dir>, GeneralNode<T>>;
    using Page = BPlusPage<T, Cmp>;
    Page* m_leaf{};
    Index m_index{};

    void sync() {
        this->m_ptr = m_leaf ? &m_leaf->record(m_index) : nullptr;
    }

    void enter(Page* leaf) {
        while (leaf && leaf->recordCount() == 0)
            leaf = Dir == Direction::Asc ? leaf->next() : leaf->prev();
        m_leaf = leaf;
        m_index = leaf && Dir == Direction::Desc ? leaf->recordCount() - 1 : Index{};
        sync();
    }

public:
    explicit BPlusIterator(Page* leaf = nullptr) : Parent(nullptr) { enter(leaf); }

    BPlusIterator& operator++() {
        if (!m_leaf) return *this;
        if constexpr (Dir == Direction::Asc) {
            if (m_index + 1 == m_leaf->recordCount()) enter(m_leaf->next());
            else {
                ++m_index;
                sync();
            }
        } else {
            if (m_index == 0) enter(m_leaf->prev());
            else {
                --m_index;
                sync();
            }
        }
        return *this;
    }
};

template <typename T, typename Cmp>
struct BPlusTraits : DefaultTraits<T, Cmp> {
    using Node = GeneralNode<T>;
    using Page = BPlusPage<T, Cmp>;
    using ForwardIterator = BPlusIterator<T, Cmp, Direction::Asc>;
    using BackwardIterator = BPlusIterator<T, Cmp, Direction::Desc>;
};

template <typename T>
using BPlusAscTraits = BPlusTraits<T, typename AscendingTraits<T>::Compare>;

template <typename T>
using BPlusDescTraits = BPlusTraits<T, typename DescendingTraits<T>::Compare>;

/** @brief Base de árboles B+ con registros en hojas enlazadas. */
template <typename Traits, template <typename> typename... Mixins>
class BaseBPlusTree : public GeneralContainer<Traits, Mixins...> {
public:
    using Parent = GeneralContainer<Traits, Mixins...>;
    using typename Parent::Node;
    using typename Parent::value_type;
    using typename Parent::ForwardIterator;
    using BackwardIterator = typename Traits::BackwardIterator;
    using RangeResult = BaseVector<VectorAscTraits<value_type>>;
    using Compare = typename Traits::Compare;
    using Page = typename Traits::Page;
    using PageOwner = typename Page::PageOwner;
    using PagePtr = typename Page::PagePtr;

    static constexpr Size MinOrder = Page::MinOrder;
    static constexpr Size DefaultOrder = Page::DefaultOrder;

private:
    template <typename Tree>
    friend class BPlusTreeValidator;

    Size m_order;

protected:
    Size m_size{};
    PageOwner m_root;
    PagePtr m_firstLeaf{};
    PagePtr m_lastLeaf{};

    enum class InsertResult { Inserted, Duplicate, NeedsSplit, SplitRootLeaf, SplitLeaf, NeedsInternalSplit };

    struct LeafLocation {
        const Page* leaf;
        Index index;
    };

    PageOwner make_page(BPlusPageRole role) const {
        return std::make_unique<Page>(role, m_order);
    }

    // Los descensos auxiliares requieren que el llamador mantenga el bloqueo si comparte el árbol.
    LeafLocation locate_leaf(const value_type& value) const {
        const Page* root = m_root.get();
        const auto [leaf, index] = find_leaf_position(root, value);
        return {leaf, index};
    }

    static bool equivalent(const value_type& a, const value_type& b) {
        const Compare compare{};
        return !compare(a, b) && !compare(b, a);
    }

    static const Node& first_record(const Page& page) {
        const auto* leaf = &page;
        while (!leaf->isLeaf()) leaf = leaf->child(0);
        return leaf->record(0);
    }

    /** @brief Publica el nuevo límite del subárbol tras un cambio de su primer registro. */
    void repair_first_value(Page& subtree) {
        std::lock_guard lock(this->mutex());
        if (subtree.parent()) repair_separator(subtree, first_record(subtree).value());
    }

    InsertResult insert_without_split(const value_type& value, Ref ref = 0) {
        std::lock_guard lock(this->mutex());
        const auto [leaf, index] = find_leaf_position(m_root.get(), value);
        return insert_locally(leaf, index, value, ref);
    }

    /** @brief Inserción interna con división únicamente si el padre tiene espacio estable. */
    InsertResult insert_with_leaf_split(const value_type& value, Ref ref = 0) {
        return insert_coordinated(value, ref, false);
    }

private:
    static void repair_separator(Page& subtree, const value_type& value) {
        auto* page = &subtree;
        while (auto* parent = page->parent()) {
            const Index index = parent->childIndex(*page).value();
            if (index != 0) {
                parent->replaceSeparator(index - 1, value);
                return;
            }
            page = parent;
        }
    }

    struct RemovalChild {
        PageOwner* owner{};
        const value_type* first{};
    };

    struct RemovalPage {
        Page* original;
        PageOwner prepared;
        std::unique_ptr<RemovalChild[]> children;
        Size count{};
        std::unique_ptr<RemovalPage> next;
    };

    struct Balance {
        Index left;
        Size leftCount;
        bool merge;
    };

    static Size occupancy(const Page& page) {
        return page.isLeaf() ? page.recordCount() : page.childCount();
    }

    static Size minimum(const Page& page) {
        return page.isLeaf() ? page.minRecords() : page.minChildren();
    }

    // Se prefiere préstamo izquierdo, después derecho. Toda fusión conserva la izquierda.
    static Balance choose_balance(Page& parent, Index index, Size remaining) {
        auto* left = index ? parent.child(index - 1) : nullptr;
        auto* right = index + 1 < parent.childCount() ? parent.child(index + 1) : nullptr;
        if (left && occupancy(*left) > minimum(*left)) return {index - 1, occupancy(*left) - 1, false};
        if (right && occupancy(*right) > minimum(*right)) return {index, remaining + 1, false};
        if (left) return {index - 1, occupancy(*left) + remaining, true};
        return {index, remaining + occupancy(*right), true};
    }

    std::unique_ptr<RemovalPage> removal_page(Page& page) const {
        auto staged = std::make_unique<RemovalPage>();
        staged->original = &page;
        staged->prepared = make_page(page.role());
        if (!page.isLeaf()) staged->children = std::make_unique<RemovalChild[]>(page.childSlots());
        return staged;
    }

    std::unique_ptr<RemovalPage> describe_children(Page& page) const {
        auto staged = removal_page(page);
        staged->count = page.childCount();
        for (Index i{}; i < staged->count; ++i)
            staged->children[i] = {&page.m_children[i], i ? &page.separator(i - 1) : nullptr};
        return staged;
    }

    static void append_record(Page& page, const Node& node) {
        page.insertRecord(page.recordCount(), node.value(), node.getRef());
    }

    static void stage_removal(std::unique_ptr<RemovalPage>& plan, std::unique_ptr<RemovalPage> page) {
        if (page->children) {
            for (Index i = 1; i < page->count; ++i)
                page->prepared->insertSeparator(i - 1, *page->children[i].first);
        }
        page->next = std::move(plan);
        plan = std::move(page);
    }

    static void update_pair(RemovalPage& parent, const Balance& balance,
                            const value_type* leftFirst, const value_type* rightFirst) {
        parent.children[balance.left].first = leftFirst;
        if (balance.merge) {
            for (Index i = balance.left + 2; i < parent.count; ++i)
                parent.children[i - 1] = parent.children[i];
            --parent.count;
        } else {
            parent.children[balance.left + 1].first = rightFirst;
        }
    }

    std::unique_ptr<RemovalPage> balance_leaves(Page& leaf, Page& erased, Page*& retired,
                                               std::unique_ptr<RemovalPage>& plan) const {
        auto& parent = *leaf.parent();
        const auto balance = choose_balance(parent, parent.childIndex(leaf).value(), erased.recordCount());
        auto& leftPage = *parent.child(balance.left);
        auto& rightPage = *parent.child(balance.left + 1);
        auto left = removal_page(leftPage);
        auto right = balance.merge ? nullptr : removal_page(rightPage);
        const auto& leftSource = &leftPage == &leaf ? erased : leftPage;
        const auto& rightSource = &rightPage == &leaf ? erased : rightPage;
        Index index{};
        auto append = [&](const Page& source) {
            for (Index i{}; i < source.recordCount(); ++i)
                append_record(index++ < balance.leftCount ? *left->prepared : *right->prepared,
                              source.record(i));
        };
        append(leftSource);
        append(rightSource);

        auto next = describe_children(parent);
        update_pair(*next, balance, &left->prepared->record(0).value(),
                    right ? &right->prepared->record(0).value() : nullptr);
        if (right) stage_removal(plan, std::move(right));
        else retired = &rightPage;
        stage_removal(plan, std::move(left));
        return next;
    }

    std::unique_ptr<RemovalPage> balance_internals(std::unique_ptr<RemovalPage> current,
                                                  std::unique_ptr<RemovalPage>& plan) const {
        auto& page = *current->original;
        auto& parent = *page.parent();
        const Index position = parent.childIndex(page).value();
        const auto balance = choose_balance(parent, position, current->count);
        auto& leftPage = *parent.child(balance.left);
        auto& rightPage = *parent.child(balance.left + 1);

        auto sibling = describe_children(&leftPage == &page ? rightPage : leftPage);
        auto& leftSource = &leftPage == &page ? *current : *sibling;
        auto& rightSource = &rightPage == &page ? *current : *sibling;
        if (balance.left && !leftSource.children[0].first)
            leftSource.children[0].first = &parent.separator(balance.left - 1);
        // El primer hijo derecho pasa a ser un separador si se mueve al grupo izquierdo.
        if (!rightSource.children[0].first)
            rightSource.children[0].first = &parent.separator(balance.left);

        auto left = removal_page(leftPage);
        auto right = balance.merge ? nullptr : removal_page(rightPage);
        Index index{};
        auto append = [&](const RemovalPage& source) {
            for (Index i{}; i < source.count; ++i) {
                auto& target = index++ < balance.leftCount ? *left : *right;
                target.children[target.count++] = source.children[i];
            }
        };
        append(leftSource);
        append(rightSource);

        auto next = describe_children(parent);
        update_pair(*next, balance, left->children[0].first,
                    right ? right->children[0].first : nullptr);
        if (right) stage_removal(plan, std::move(right));
        stage_removal(plan, std::move(left));
        return next;
    }

    void publish_removal(const std::unique_ptr<RemovalPage>& plan, Page* retired) noexcept {
        // Los slots origen siguen en su sitio hasta que todos los propietarios se transfieren.
        for (auto* page = plan.get(); page; page = page->next.get())
            for (Index i{}; i < page->count; ++i)
                page->prepared->adoptDetachedChild(i, std::move(*page->children[i].owner));
        for (auto* page = plan.get(); page; page = page->next.get())
            page->original->publishRemoval(*page->prepared);

        if (retired) {
            if (m_lastLeaf == retired) m_lastLeaf = retired->prev();
            retired->unlinkLeaf();
        }
        if (!m_root->isLeaf() && m_root->childCount() == 1)
            m_root = m_root->detachChild(0);
        --m_size;
    }

    static bool matches_record(const Page& leaf, Index index, const value_type& value) {
        return index < leaf.recordCount() && equivalent(leaf.record(index).value(), value);
    }

    // La dirección observada solo es válida mientras el llamador retiene el mutex.
    const Node* matching_record(const value_type& value) const {
        const auto [leaf, index] = locate_leaf(value);
        return leaf && matches_record(*leaf, index, value) ? &leaf->record(index) : nullptr;
    }

    struct InternalSplit {
        Page* original;
        Index childIndex;
        PageOwner left;
        PageOwner right;
        std::unique_ptr<InternalSplit> next;
    };

    InsertResult insert_coordinated(const value_type& value, Ref ref, bool allowCascade) {
        std::lock_guard lock(this->mutex());
        const auto [leaf, index] = find_leaf_position(m_root.get(), value);
        const auto result = insert_locally(leaf, index, value, ref);
        if (result != InsertResult::NeedsSplit) return result;

        auto* parent = leaf->parent();
        if (!allowCascade && parent && internal_full(*parent)) return InsertResult::NeedsInternalSplit;

        auto [left, right] = prepare_leaf_split(*leaf, index, value, ref);
        const auto leafBoundary = right->record(0).getValue();
        const auto* boundary = &leafBoundary;
        auto* affected = leaf;

        // Los hijos activos permanecen en sus páginas durante toda la preparación.
        std::unique_ptr<InternalSplit> splits;
        auto* tail = &splits;
        while (parent && internal_full(*parent)) {
            const Index position = parent->childIndex(*affected).value();
            const auto& promoted = prepare_internal_split(*parent, position, *boundary, *tail);
            boundary = &promoted;
            tail = &(*tail)->next;
            affected = parent;
            parent = parent->parent();
        }

        PageOwner newRoot;
        Index position{};
        if (parent) {
            position = parent->childIndex(*affected).value();
            // Última operación potencialmente lanzable sobre una página publicada.
            parent->insertSeparator(position, *boundary);
        } else {
            newRoot = make_page(BPlusPageRole::Internal);
            newRoot->insertSeparator(0, *boundary);
        }

        // Publicación de abajo arriba: a partir de aquí solo se mueven propietarios.
        leaf->publishLeafSplit(*left, *right);
        if (m_lastLeaf == leaf) m_lastLeaf = right.get();
        for (auto* level = splits.get(); level; level = level->next.get()) {
            level->original->publishInternalSplit(level->childIndex, std::move(right),
                                                  *level->left, *level->right);
            right = std::move(level->right);
        }
        if (parent) {
            parent->adoptDetachedChild(position + 1, std::move(right));
        } else {
            newRoot->adoptDetachedChild(0, std::move(m_root));
            newRoot->adoptDetachedChild(1, std::move(right));
            m_root = std::move(newRoot);
        }
        ++m_size;
        return leaf == affected && !parent ? InsertResult::SplitRootLeaf : InsertResult::SplitLeaf;
    }

    static PageOwner clone_page(const Page& source, PagePtr& first, PagePtr& last) {
        auto page = std::make_unique<Page>(source.role(), source.order());
        if (source.isLeaf()) {
            for (Index i{}; i < source.recordCount(); ++i)
                append_record(*page, source.record(i));
            if (last) last->linkNext(*page);
            else first = page.get();
            last = page.get();
        } else {
            for (Index i{}; i < source.separatorCount(); ++i)
                page->insertSeparator(i, source.separator(i));
            for (Index i{}; i < source.childCount(); ++i)
                page->adoptDetachedChild(i, clone_page(*source.child(i), first, last));
        }
        return page;
    }

    // Los mutex pertenecen a sus objetos y permanecen fuera del intercambio.
    void swap_state(BaseBPlusTree& other) noexcept {
        m_root.swap(other.m_root);
        std::swap(m_order, other.m_order);
        std::swap(m_size, other.m_size);
        std::swap(m_firstLeaf, other.m_firstLeaf);
        std::swap(m_lastLeaf, other.m_lastLeaf);
    }

    void take_state(BaseBPlusTree& other) noexcept {
        m_root = std::move(other.m_root);
        m_order = other.m_order;
        m_size = std::exchange(other.m_size, Size{});
        m_firstLeaf = std::exchange(other.m_firstLeaf, nullptr);
        m_lastLeaf = std::exchange(other.m_lastLeaf, nullptr);
    }

    static bool internal_full(const Page& page) {
        return page.childCount() >= page.childCapacity() ||
               page.separatorCount() >= page.separatorCapacity();
    }

    const value_type& prepare_internal_split(Page& page, Index position, const value_type& boundary,
                                              std::unique_ptr<InternalSplit>& level) const {
        level = std::make_unique<InternalSplit>(InternalSplit{
            &page, position + 1, make_page(BPlusPageRole::Internal), make_page(BPlusPageRole::Internal), nullptr
        });
        const Index middle = (m_order + 1) / 2 - 1;
        const auto key = [&](Index i) -> const value_type& {
            return i == position ? boundary : page.separator(i - (i > position));
        };
        // El separador central es el límite del primer hijo derecho; no queda en ninguna mitad.
        for (Index i{}; i < middle; ++i) level->left->insertSeparator(i, key(i));
        for (Index i = middle + 1; i < m_order; ++i)
            level->right->insertSeparator(level->right->separatorCount(), key(i));
        return key(middle);
    }

    std::pair<PageOwner, PageOwner> prepare_leaf_split(const Page& leaf, Index index,
                                                       const value_type& value, Ref ref) const {
        auto left = make_page(BPlusPageRole::Leaf);
        auto right = make_page(BPlusPageRole::Leaf);
        const Size leftCount = m_order / 2;
        Index source{};
        for (Index i{}; i < m_order; ++i) {
            auto& target = i < leftCount ? *left : *right;
            if (i == index) target.insertRecord(target.recordCount(), value, ref);
            else {
                const auto& node = leaf.record(source++);
                target.insertRecord(target.recordCount(), node.getValue(), node.getRef());
            }
        }
        return {std::move(left), std::move(right)};
    }

    InsertResult insert_locally(Page* leaf, Index index, const value_type& value, Ref ref) {
        if (!leaf) {
            auto first = make_page(BPlusPageRole::Leaf);
            first->insertRecord(0, value, ref);
            m_root = std::move(first);
            m_firstLeaf = m_root.get();
            m_lastLeaf = m_root.get();
        } else {
            if (index < leaf->recordCount() && equivalent(leaf->record(index).getValue(), value))
                return InsertResult::Duplicate;
            if (leaf->recordCount() == leaf->recordCapacity()) return InsertResult::NeedsSplit;
            leaf->insertRecord(index, value, ref);
        }
        ++m_size;
        return InsertResult::Inserted;
    }

    template <typename PageType>
    static std::pair<PageType*, Index> find_leaf_position(PageType* root, const value_type& value) {
        auto* leaf = descend(root, value, [](const Page&) {});
        return {leaf, leaf ? leaf->lowerBound(value) : Index{}};
    }

    template <typename PageType, typename Visit>
    static PageType* descend(PageType* page, const value_type& value, Visit visitInternal) {
        while (page && !page->isLeaf()) {
            visitInternal(*page);
            page = page->child(page->childPosition(value));
        }
        return page;
    }

public:
    explicit BaseBPlusTree(Size order = DefaultOrder)
        : m_order(Page::validatedOrder(order, BPlusPageRole::Internal)) {
        Page::validatedOrder(order, BPlusPageRole::Leaf);
    }

    BaseBPlusTree(const BaseBPlusTree& other) : Parent::Core(), Parent(), m_order(DefaultOrder) {
        std::lock_guard lock(other.mutex());
        PagePtr first{};
        PagePtr last{};
        if (other.m_root) m_root = clone_page(*other.m_root, first, last);
        m_order = other.m_order;
        m_size = other.m_size;
        m_firstLeaf = first;
        m_lastLeaf = last;
    }

    BaseBPlusTree(BaseBPlusTree&& other) : m_order(DefaultOrder) {
        std::lock_guard lock(other.mutex());
        take_state(other);
    }

    BaseBPlusTree& operator=(const BaseBPlusTree& other) {
        if (this == &other) return *this;
        BaseBPlusTree staged(other);
        std::lock_guard lock(this->mutex());
        swap_state(staged);
        return *this;
    }

    BaseBPlusTree& operator=(BaseBPlusTree&& other) {
        if (this == &other) return *this;
        PageOwner retired;
        {
            std::scoped_lock lock(this->mutex(), other.mutex());
            retired = std::move(m_root);
            take_state(other);
        }
        return *this;
    }

    ~BaseBPlusTree() override = default;

    /** @brief Reconstruye el índice conservando el primer registro equivalente; ante excepción conserva el estado. */
    void rebuild() override {
        std::lock_guard lock(this->mutex());
        BaseBPlusTree staged(m_order);
        for (const Page* leaf = m_firstLeaf; leaf; leaf = leaf->next()) {
            for (Index i{}; i < leaf->recordCount(); ++i) {
                const auto& node = leaf->record(i);
                staged.insert(node.value(), node.getRef());
            }
        }
        swap_state(staged);
    }

    /** @brief Inserta un registro o devuelve false si ya existe una clave equivalente. */
    bool insert(const value_type& value, Ref ref = 0) {
        return insert_coordinated(value, ref, true) != InsertResult::Duplicate;
    }

    /** @brief Elimina una clave equivalente y publica la reparación bajo un solo bloqueo. */
    bool remove(const value_type& value) {
        std::lock_guard lock(this->mutex());
        const auto [leaf, index] = find_leaf_position(m_root.get(), value);
        if (!leaf || index == leaf->recordCount() || !equivalent(leaf->record(index).value(), value))
            return false;

        if (!leaf->parent() && leaf->recordCount() == 1) {
            m_firstLeaf = m_lastLeaf = nullptr;
            m_root.reset();
            --m_size;
            return true;
        }

        auto erased = removal_page(*leaf);
        for (Index i{}; i < leaf->recordCount(); ++i)
            if (i != index) append_record(*erased->prepared, leaf->record(i));

        std::unique_ptr<RemovalPage> plan;
        Page* retired = nullptr;
        if (!leaf->parent() || erased->prepared->recordCount() >= leaf->minRecords()) {
            if (leaf->parent() && index == 0)
                repair_separator(*leaf, erased->prepared->record(0).value());
            stage_removal(plan, std::move(erased));
        } else {
            auto current = balance_leaves(*leaf, *erased->prepared, retired, plan);
            while (current->original->parent() && current->count < current->original->minChildren())
                current = balance_internals(std::move(current), plan);

            auto* page = current->original;
            const auto* first = current->children[0].first;
            stage_removal(plan, std::move(current));
            if (page->parent() && first) repair_separator(*page, *first);
        }
        publish_removal(plan, retired);
        return true;
    }

    void push_back(const value_type& value, Ref ref = 0) override {
        insert(value, ref);
    }

    /// Devuelve una copia del registro bajo el mutex; la Ref es parte del nodo copiado.
    std::optional<Node> find(const value_type& value) const {
        std::lock_guard lock(this->mutex());
        if (const auto* node = matching_record(value)) return *node;
        return std::nullopt;
    }

    bool contains(const value_type& value) const {
        std::lock_guard lock(this->mutex());
        return matching_record(value) != nullptr;
    }

private:
    // Materializa count registros consecutivos desde una posición conocida bajo el mutex.
    static RangeResult copy_records(const Page* leaf, Index index, Size count) {
        RangeResult result;
        result.reserve(count);
        while (count != 0) {
            if (index == leaf->recordCount()) {
                leaf = leaf->next();
                index = 0;
            } else {
                const auto& node = leaf->record(index++);
                result.push_back(node.value(), node.getRef());
                --count;
            }
        }
        return result;
    }

public:
    /** @brief Copia independiente de registros y Ref en orden de Compare, O(n); si una copia lanza, el árbol no cambia. */
    RangeResult snapshot() const {
        std::lock_guard lock(this->mutex());
        return copy_records(m_firstLeaf, 0, m_size);
    }

    /** @brief Copia el intervalo [desde, hasta) según Compare. */
    RangeResult rangeSearch(const value_type& desde, const value_type& hasta) const {
        std::lock_guard lock(this->mutex());
        const Compare compare{};
        if (!compare(desde, hasta)) return RangeResult{};

        const auto [first, start] = locate_leaf(desde);
        Size count{};
        const auto* leaf = first;
        Index index = start;
        while (leaf) {
            if (index == leaf->recordCount()) {
                leaf = leaf->next();
                index = 0;
            } else if (!compare(leaf->record(index).value(), hasta)) {
                break;
            } else {
                ++count;
                ++index;
            }
        }

        return copy_records(first, start, count);
    }

    /** @brief Iteradores prestados: cualquier mutación los invalida; use snapshot() o retenga el mutex. */
    ForwardIterator begin() const override {
        std::lock_guard lock(this->mutex());
        return ForwardIterator(m_firstLeaf);
    }
    ForwardIterator end() const override { return ForwardIterator(); }

    BackwardIterator rbegin() const {
        std::lock_guard lock(this->mutex());
        return BackwardIterator(m_lastLeaf);
    }
    BackwardIterator rend() const { return BackwardIterator(); }

    /** @brief Observador prestado de la raíz. Retener el mutex durante su uso. */
    const Page* getRoot() const {
        std::lock_guard lock(this->mutex());
        return m_root.get();
    }

    /** @brief Visita bajo bloqueo el camino hasta la hoja; el callback solo consulta y no retiene referencias. */
    template <typename Visit>
    bool visitSearchPath(const value_type& value, Visit&& visit) const {
        std::lock_guard lock(this->mutex());
        const auto* leaf = descend(getRoot(), value, [&](const Page& page) {
            visit(page, std::optional<Index>{});
        });
        if (!leaf) return false;
        const Index index = leaf->lowerBound(value);
        const bool found = matches_record(*leaf, index, value);
        visit(*leaf, found ? std::optional<Index>{index} : std::nullopt);
        return found;
    }

    Size order() const {
        std::lock_guard lock(this->mutex());
        return m_order;
    }

    Size size() const {
        std::lock_guard lock(this->mutex());
        return m_size;
    }

    bool empty() const override {
        std::lock_guard lock(this->mutex());
        return !m_root;
    }

    Size height() const {
        std::lock_guard lock(this->mutex());
        Size levels{};
        for (const Page* page = m_root.get(); page; page = page->isLeaf() ? nullptr : page->child(0))
            ++levels;
        return levels;
    }

    void clear() override {
        std::lock_guard lock(this->mutex());
        m_firstLeaf = nullptr;
        m_lastLeaf = nullptr;
        m_root.reset();
        m_size = 0;
    }
};

/** @brief Árbol B+ operativo con consultas, flujos, recorrido y visualización. */
template <typename Traits>
using BPlusTree = BaseBPlusTree<Traits, Callable, Searchable, Printable, Readable, Reversible, Drawable>;

/** @brief Nombre conservado para los arneses de consulta existentes. */
template <typename Traits>
using BPlusQueryBase = BaseBPlusTree<Traits, Callable, Searchable, Printable, Readable, Reversible>;

#endif
