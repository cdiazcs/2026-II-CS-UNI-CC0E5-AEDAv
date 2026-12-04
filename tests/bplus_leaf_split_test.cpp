#include "../containers/trees/bplus_tree.h"
#include <iostream>
#include <sstream>
#include <string_view>

namespace {
using Role = BPlusPageRole;
Size checks{}, failures{};
void check(bool ok, std::string_view label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

template <typename Traits>
class Harness : public BaseBPlusTree<Traits> {
    using Base = BaseBPlusTree<Traits>;
public:
    using typename Base::ForwardIterator;
    using typename Base::InsertResult;
    using typename Base::Page;
    using typename Base::value_type;
    using Base::Base;
    using Base::insert_with_leaf_split;
    using Base::locate_leaf;

    const Page* root() const { return this->m_root.get(); }
    const Page* first() const { return this->m_firstLeaf; }
    const Page* last() const { return this->m_lastLeaf; }

    ForwardIterator begin() const override { return ForwardIterator(this->m_firstLeaf); }
    ForwardIterator end() const override { return ForwardIterator(); }

    void push_back(const value_type& value, Ref ref = 0) override {
        if (insert_with_leaf_split(value, ref) == InsertResult::NeedsInternalSplit)
            throw std::length_error("El escenario excede las divisiones de hoja");
    }

    void installParent(Size children, TX direction) {
        auto parent = this->make_page(Role::Internal);
        Page* previous = nullptr;
        for (Index i{}; i < children; ++i) {
            const TX slot = i;
            const TX origin = direction * (slot * 10 + 1);
            auto leaf = this->make_page(Role::Leaf);
            for (TX j{}; j < 4; ++j) {
                const TX key = origin + direction * j;
                leaf->insertRecord(leaf->recordCount(), value_type{key}, -key);
            }
            if (previous) {
                parent->insertSeparator(parent->separatorCount(), value_type{origin});
                previous->linkNext(*leaf);
            } else {
                this->m_firstLeaf = leaf.get();
            }
            previous = parent->insertChild(i, std::move(leaf));
        }
        this->m_lastLeaf = previous;
        this->m_size = children * 4;
        this->m_root = std::move(parent);
    }
};

template <typename Tree, typename Compare>
bool structure(const Tree& tree, Compare compare) {
    const auto* root = tree.root();
    if (!root || root->isLeaf() || root->parent() || root->childCount() < 2 ||
        root->childCount() > root->childCapacity() || root->childCount() != root->separatorCount() + 1)
        return false;

    const auto* previous = tree.last();
    for (Index i = root->childCount(); i > 0; --i) {
        if (!previous || previous != root->child(i - 1)) return false;
        previous = previous->prev();
    }
    if (previous) return false;

    const auto* leaf = tree.first();
    previous = nullptr;
    Size count{};
    for (Index i{}; i < root->childCount(); ++i) {
        if (!leaf || root->child(i) != leaf || !leaf->isLeaf() || leaf->parent() != root ||
            leaf->prev() != previous || leaf->recordCount() < leaf->minRecords() ||
            leaf->recordCount() > leaf->recordCapacity()) return false;
        if (i != 0) {
            const auto first = leaf->record(0).getValue();
            const auto& sep = root->separator(i - 1);
            if (compare(first, sep) || compare(sep, first) ||
                !compare(previous->record(previous->recordCount() - 1).getValue(), first)) return false;
        }
        for (Index j = 1; j < leaf->recordCount(); ++j)
            if (!compare(leaf->record(j - 1).getValue(), leaf->record(j).getValue())) return false;
        count += leaf->recordCount();
        previous = leaf;
        leaf = leaf->next();
    }
    return !leaf && previous == tree.last() && count == tree.size() && tree.height() == 2;
}

template <typename Tree>
std::string snapshot(const Tree& tree) {
    std::ostringstream out;
    const auto* root = tree.root();
    out << root << ' ' << tree.size() << ' ' << tree.height() << ' ' << tree.first() << ' ' << tree.last();
    if (!root) return out.str();
    if (!root->isLeaf()) {
        for (Index i{}; i < root->separatorCount(); ++i) out << ' ' << root->separator(i);
        for (Index i{}; i < root->childCount(); ++i) out << ' ' << root->child(i);
    }
    Size visited{};
    for (const auto* leaf = tree.first(); leaf && visited <= tree.size(); leaf = leaf->next(), ++visited) {
        out << ' ' << leaf << ' ' << leaf->parent() << ' ' << leaf->prev() << ' ' << leaf->next();
        for (Index i{}; i < leaf->recordCount(); ++i) out << leaf->record(i);
    }
    return out.str();
}

template <typename Traits>
void rootSplits(TX sign) {
    using Tree = Harness<Traits>;
    using Result = typename Tree::InsertResult;
    for (Size order : {Size{3}, Size{4}, Size{5}, Size{6}, Size{8}}) {
        for (Index omitted : {Index{}, order / 2, order - 1}) {
            Tree tree(order);
            for (Index i{}; i < order; ++i) {
                if (i == omitted) continue;
                const TX position = i;
                const TX key = sign * (position - 4);
                check(tree.insert_with_leaf_split(key, -10 * key) == Result::Inserted, "prepara raíz hoja");
            }
            const TX position = omitted;
            const TX key = sign * (position - 4);
            const auto before = snapshot(tree);
            const TX existing = sign * (omitted == 0 ? -3 : -4);
            check(tree.insert_with_leaf_split(existing, 999) == Result::Duplicate && snapshot(tree) == before,
                  "duplicado con otro Ref en raíz llena");
            check(tree.insert_with_leaf_split(key, -10 * key) == Result::SplitRootLeaf, "divide raíz hoja");
            check(tree.root()->childCount() == 2 && tree.root()->separatorCount() == 1 &&
                  tree.first()->recordCount() == order / 2 && tree.last()->recordCount() == order - order / 2 &&
                  tree.size() == order && structure(tree, typename Traits::Compare{}), "reparto, padres y cadena");
            const TX split = order / 2;
            const TX sep = sign * (split - 4);
            const auto location = tree.locate_leaf(sep);
            check(tree.root()->separator(0) == sep && location.leaf == tree.last() && location.index == 0,
                  "separador conservado como registro derecho");
            Index i{};
            bool pairs = true;
            for (const auto& node : tree) {
                const TX position = i++;
                const TX expected = sign * (position - 4);
                pairs = pairs && node.getValue() == expected && node.getRef() == -10 * expected;
            }
            check(pairs && i == order, "todos los pares recuperados en orden");
            const auto after = snapshot(tree);
            check(tree.insert_with_leaf_split(sep, 999) == Result::Duplicate && snapshot(tree) == after,
                  "igualdad con separador detecta duplicado sin mutación");
        }
    }
}

template <typename Traits>
void slots(TX sign) {
    using Tree = Harness<Traits>;
    using Result = typename Tree::InsertResult;
    for (Index i{}; i < 3; ++i) {
        Tree tree(5);
        tree.installParent(3, sign);
        check(structure(tree, typename Traits::Compare{}), "padre inicial válido");
        const auto* root = tree.root();
        const auto* left = root->child(i);
        const TX position = i;
        const TX value = sign * (position * 10 + 5);
        check(tree.insert_with_leaf_split(value, value * 10) == Result::SplitLeaf &&
              tree.size() == 13 && tree.root() == root && root->child(i) == left &&
              root->childCount() == 4 && structure(tree, typename Traits::Compare{}),
              "divide hoja inicial, media o final y conserva identidad a la izquierda");
        bool separators = true;
        for (Index slot{}; slot < 3; ++slot) {
            const TX current = slot;
            const TX expected = slot == i ? position * 10 + 3 : slot < i ? (current + 1) * 10 + 1 : current * 10 + 1;
            separators = separators && root->separator(slot) == sign * expected;
        }
        check(separators, "separador nuevo y separadores previos en su posición");
        TX expected_key = 1;
        bool pairs = true;
        for (const auto& node : tree) {
            const TX group = (expected_key - 1) / 10;
            const TX group_last = group * 10 + (group == position ? 5 : 4);
            const TX signed_key = sign * expected_key;
            pairs = pairs && node.getValue() == signed_key &&
                    node.getRef() == (signed_key == value ? value * 10 : -signed_key);
            expected_key = expected_key == group_last ? (group + 1) * 10 + 1 : expected_key + 1;
        }
        check(pairs && expected_key == 31, "mantiene todos los registros y referencias tras desplazar hijos");
    }

    Tree full(5);
    full.installParent(5, sign);
    const auto before = snapshot(full);
    check(full.insert_with_leaf_split(sign * 25, 999) == Result::NeedsInternalSplit &&
          snapshot(full) == before && structure(full, typename Traits::Compare{}),
          "padre lleno conserva páginas, pares y enlaces");
    check(full.insert_with_leaf_split(sign * 21, 999) == Result::Duplicate && snapshot(full) == before,
          "duplicado conserva precedencia sobre padre lleno");
}

struct MagnitudeLess {
    bool operator()(TX a, TX b) const {
        const auto magnitude = [](TXX x) { return x < 0 ? -x : x; };
        return magnitude(a) < magnitude(b);
    }
};

struct Throwing {
    TX value{};
    inline static std::optional<Size> defaultsBeforeFailure;
    inline static std::optional<Size> matchingCopiesBeforeFailure;
    inline static std::optional<TX> copyKey;
    inline static std::optional<TX> assignmentKey;

    Throwing() {
        if (defaultsBeforeFailure) {
            if (*defaultsBeforeFailure == 0) throw std::runtime_error("construcción de slot de hoja");
            --*defaultsBeforeFailure;
        }
    }
    explicit Throwing(TX key) : value(key) {}
    Throwing(const Throwing& other) : value(other.value) {
        if (copyKey && value == *copyKey) {
            if (*matchingCopiesBeforeFailure == 0) throw std::runtime_error("copia instrumentada");
            --*matchingCopiesBeforeFailure;
        }
    }
    Throwing& operator=(const Throwing& other) {
        if (assignmentKey && other.value == *assignmentKey) throw std::runtime_error("asignación de separador");
        value = other.value;
        return *this;
    }
    friend bool operator<(const Throwing& a, const Throwing& b) { return a.value < b.value; }
    friend std::ostream& operator<<(std::ostream& out, const Throwing& key) { return out << key.value; }
};

template <typename Tree, typename Inject>
void expectFailure(Tree& tree, TX key, Inject inject, std::string_view label) {
    const auto before = snapshot(tree);
    inject();
    bool thrown = false;
    try { tree.insert_with_leaf_split(Throwing{key}, 777); }
    catch (const std::runtime_error&) { thrown = true; }
    Throwing::defaultsBeforeFailure.reset();
    Throwing::copyKey.reset();
    Throwing::matchingCopiesBeforeFailure.reset();
    Throwing::assignmentKey.reset();
    check(thrown && snapshot(tree) == before, label);
}

void exceptions() {
    using Tree = Harness<BPlusAscTraits<Throwing>>;
    using Result = Tree::InsertResult;
    Tree root(3);
    root.push_back(Throwing{10}, -1);
    root.push_back(Throwing{30}, -3);
    expectFailure(root, 20, [] { Throwing::defaultsBeforeFailure = 4; },
                  "fallo al construir slots de la segunda hoja preserva la raíz");
    expectFailure(root, 20, [] { Throwing::copyKey = 30; Throwing::matchingCopiesBeforeFailure = 0; },
                  "fallo copiando registros de la raíz preserva los originales");
    expectFailure(root, 20, [] { Throwing::copyKey = 20; Throwing::matchingCopiesBeforeFailure = 2; },
                  "fallo al construir el separador de la nueva raíz preserva la original");
    check(root.insert_with_leaf_split(Throwing{20}, -2) == Result::SplitRootLeaf &&
          structure(root, std::less<Throwing>{}), "reintento de división de raíz tras fallos");

    Tree tree(5);
    tree.installParent(3, 1);
    expectFailure(tree, 5, [] { Throwing::copyKey = 4; Throwing::matchingCopiesBeforeFailure = 0; },
                  "fallo copiando registros de una hoja no raíz preserva árbol");
    expectFailure(tree, 5, [] { Throwing::assignmentKey = 11; },
                  "fallo desplazando separadores del padre preserva todo el árbol");
    check(tree.insert_with_leaf_split(Throwing{5}, -5) == Result::SplitLeaf &&
          structure(tree, std::less<Throwing>{}), "reintento de división no raíz tras fallos");
}
} // namespace

TX main() {
    rootSplits<BPlusAscTraits<TX>>(1);
    rootSplits<BPlusDescTraits<TX>>(-1);
    slots<BPlusAscTraits<TX>>(1);
    slots<BPlusDescTraits<TX>>(-1);
    Harness<BPlusTraits<TX, MagnitudeLess>> custom(3);
    custom.push_back(-2, 2);
    custom.push_back(-6, 6);
    check(custom.insert_with_leaf_split(4, -4) == decltype(custom)::InsertResult::SplitRootLeaf &&
          structure(custom, MagnitudeLess{}) && custom.root()->separator(0) == 4,
          "divide según magnitud en lugar de orden numérico");
    const auto before = snapshot(custom);
    check(custom.insert_with_leaf_split(-4, 99) == decltype(custom)::InsertResult::Duplicate &&
          snapshot(custom) == before, "equivalencia con separador personalizado preserva Ref");
    exceptions();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
