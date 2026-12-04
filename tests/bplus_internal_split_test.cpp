#include "../containers/trees/bplus_tree.h"
#include "bplus_test_support.h"
#include <algorithm>
#include <iostream>
#include <random>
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
    using typename Base::Page;
    using typename Base::value_type;
    using Base::Base;
    using Base::locate_leaf;
    const Page* root() const { return this->m_root.get(); }
    const Page* first() const { return this->m_firstLeaf; }
    const Page* last() const { return this->m_lastLeaf; }
    ForwardIterator begin() const override { return ForwardIterator(this->m_firstLeaf); }
    ForwardIterator end() const override { return ForwardIterator(); }

    // Raíz y ramas internas. Cada rama y cada hoja se llenan hasta su capacidad estable.
    void installFixture(Size branches) {
        auto root = this->make_page(Role::Internal);
        Page* previous = nullptr;
        TX key = 10;
        for (Index i{}; i < branches; ++i) {
            auto branch = this->make_page(Role::Internal);
            if (i) root->insertSeparator(root->separatorCount(), value_type{key});
            while (branch->childCount() < branch->childCapacity()) {
                auto leaf = this->make_page(Role::Leaf);
                if (branch->childCount()) branch->insertSeparator(branch->separatorCount(), value_type{key});
                while (leaf->recordCount() < leaf->recordCapacity()) {
                    leaf->insertRecord(leaf->recordCount(), value_type{key}, -key);
                    key += 10;
                    ++this->m_size;
                }
                if (previous) previous->linkNext(*leaf);
                else this->m_firstLeaf = leaf.get();
                previous = branch->insertChild(branch->childCount(), std::move(leaf));
            }
            root->insertChild(root->childCount(), std::move(branch));
        }
        this->m_lastLeaf = previous;
        this->m_root = std::move(root);
    }
};

using bplus_test::inspect;
using bplus_test::snapshot;

template <typename Tree>
void rootGrowth(Size order, TX direction) {
    Tree tree(order);
    const auto ceiling = order * (order - 1) + 1;
    std::unique_ptr<bool[]> expected(new bool[ceiling + 1]{});
    TX value = direction;
    bool grew = false;
    const TX limit = ceiling;
    for (TX n = 1; n <= limit && !grew; ++n, value += direction) {
        const auto height = tree.height();
        check(tree.insert(value, -value), "inserción nueva hasta dividir raíz interna");
        expected[n] = true;
        const Size expectedSize = n;
        const auto audit = inspect(tree, [&](const auto& node) {
            const auto key = node.getValue();
            const TX position = key * direction;
            return position > 0 && position <= n && expected[position] && node.getRef() == -key;
        });
        check(audit.valid && tree.size() == expectedSize, "invariantes y pares de referencia tras insertar");
        if (height == 2 && tree.height() > height) {
            grew = true;
            const Size left = (order + 1) / 2;
            const auto* root = tree.root();
            check(tree.height() == 3 && root->childCount() == 2 && root->separatorCount() == 1 &&
                  root->child(0)->childCount() == left && root->child(1)->childCount() == order + 1 - left,
                  "crecimiento y reparto exacto de hijos en la raíz interna");
            const auto before = snapshot(tree);
            const auto boundary = root->child(1)->separator(0);
            check(!tree.insert(boundary, 999) && snapshot(tree) == before,
                  "duplicado en un separador interno debajo de la raíz");
        }
    }
    check(grew, "se alcanzó división interna");
}

void internalPositions() {
    using Tree = Harness<BPlusAscTraits<TX>>;
    for (Index branch{}; branch < 3; ++branch) {
        Tree tree(4);
        tree.installFixture(3);
        const auto* root = tree.root();
        const typename Tree::Page* originals[] = {root->child(0), root->child(1), root->child(2)};
        const auto* last = tree.last();
        const Size count = tree.size();
        const TX group = branch;
        const TX key = group * 120 + 15;
        check(inspect(tree, [](const auto& node) { return node.getRef() == -node.getValue(); }).valid,
              "fixture de tres ramas válido");
        check(tree.insert(key, 777) && tree.root() == root && root->childCount() == 4 &&
              tree.size() == count + 1 && tree.height() == 3 && tree.last() == last,
              "divide interna primera, media o última sin elevar altura");
        bool conserved = true;
        for (Index i{}; i < 3; ++i)
            conserved = conserved && originals[i] == root->child(i + (i > branch));
        check(conserved && root->child(branch)->childCount() == 2 && root->child(branch + 1)->childCount() == 3,
              "conserva páginas y reparte cinco hijos");
        check(inspect(tree, [&](const auto& node) {
            const TX value = node.getValue();
            return value == key ? node.getRef() == 777 : value % 10 == 0 && node.getRef() == -value;
        }).valid, "conserva valores, padres, separadores y enlaces");
        const auto before = snapshot(tree);
        const auto sep = root->separator(branch);
        check(!tree.insert(sep, 999) && snapshot(tree) == before, "duplicado igual a separador multinivel");
    }
}

struct MagnitudeLess {
    bool operator()(TX a, TX b) const {
        const auto magnitude = [](TXX value) { return value < 0 ? -value : value; };
        return magnitude(a) < magnitude(b);
    }
};

template <typename Traits>
void scale(Size count, Size order, bool shuffled, bool negative) {
    Harness<Traits> tree(order);
    const TX maxKey = count;
    auto keys = std::make_unique<TX[]>(count);
    auto accepted = std::make_unique<bool[]>(count + 1);
    for (Index i{}; i < count; ++i) keys[i] = i + 1;
    if (shuffled) {
        std::mt19937 random(314159);
        std::shuffle(keys.get(), keys.get() + count, random);
    } else {
        for (Index i{}; i < count; ++i)
            keys[i] = i % 2 == 0 ? i / 2 + 1 : count - i / 2;
    }

    Size priorPages{}, largestCascade{};
    for (Index i{}; i < count; ++i) {
        const TX key = negative ? -keys[i] : keys[i];
        accepted[keys[i]] = true;
        check(tree.insert(key, -7 * key), "inserción reproducible");
        if (count <= 100 || (i + 1) % 100 == 0 || i + 1 == count) {
            const auto audit = inspect(tree, [&](const auto& node) {
                const TX actual = node.getValue();
                const TX magnitude = negative ? -actual : actual;
                if (magnitude <= 0 || magnitude > maxKey) return false;
                return accepted[magnitude] && node.getRef() == -7 * actual;
            });
            check(audit.valid && audit.records == i + 1, "invariantes y oráculo de escala");
            if (count <= 100 && audit.pages > priorPages)
                largestCascade = std::max(largestCascade, audit.pages - priorPages);
            priorPages = audit.pages;
        }
    }
    if (count == 100 && order == 3)
        check(tree.height() >= 5 && largestCascade >= 4, "al menos dos divisiones internas en una inserción");
    if (negative) {
        const auto before = snapshot(tree);
        check(!tree.insert(1, 999) && snapshot(tree) == before, "equivalente por magnitud conserva el original");
    }
    std::cout << "Escala: " << tree.size() << " registros, orden " << order
              << ", altura " << tree.height() << ", páginas " << priorPages << '\n';
}

struct Throwing {
    inline static std::optional<Size> budget;
    inline static std::optional<TX> failedComparisonKey;
    TX key{};
    static void step() {
        if (budget) {
            if (*budget == 0) throw std::runtime_error("fallo programado");
            --*budget;
        }
    }
    Throwing() { step(); }
    explicit Throwing(TX value) : key(value) {}
    Throwing(const Throwing& other) : key(other.key) { step(); }
    Throwing& operator=(const Throwing& other) {
        step();
        key = other.key;
        return *this;
    }
    friend bool operator<(const Throwing& left, const Throwing& right) {
        if (failedComparisonKey && left.key == *failedComparisonKey && right.key == 15)
            throw std::runtime_error("fallo programado en la comparación de hoja");
        return left.key < right.key;
    }
    friend std::ostream& operator<<(std::ostream& out, const Throwing& value) { return out << '[' << value.key << ']'; }
};

void exceptions() {
    using Tree = Harness<BPlusAscTraits<Throwing>>;
    Tree tree(3);
    tree.installFixture(3);
    const auto before = snapshot(tree);
    const auto verifyOld = [](const auto& node) { return node.getRef() == -node.getValue().key; };
    check(inspect(tree, verifyOld).valid, "fixture lleno antes de la cascada");
    // El descenso de hoja ahora compara referencias. Inyecta el fallo en el
    // comparador de cada candidato, pues esas consultas ya no copian valores.
    for (TX candidate : {20, 10}) {
        bool thrown = false;
        Throwing::failedComparisonKey = candidate;
        try {
            tree.insert(Throwing{15}, 999);
        } catch (const std::runtime_error&) {
            thrown = true;
        }
        Throwing::failedComparisonKey.reset();
        check(thrown && snapshot(tree) == before && inspect(tree, verifyOld).valid,
              "fallo al comparar en hoja conserva direcciones, registros y enlaces");
    }
    Size attempts{};
    bool inserted = false;
    for (Size budget{}; budget < 256 && !inserted; ++budget) {
        Throwing::budget = budget;
        try {
            inserted = tree.insert(Throwing{15}, 999);
        } catch (const std::runtime_error&) {
            Throwing::budget.reset();
            ++attempts;
            check(snapshot(tree) == before && inspect(tree, verifyOld).valid,
                  "fallo en preparación preserva direcciones, separadores, registros y enlaces");
        }
        Throwing::budget.reset();
    }
    check(attempts >= 20 && inserted && tree.height() == 4 && tree.size() == 19 &&
          inspect(tree, [&](const auto& node) {
              return node.getValue().key == 15 ? node.getRef() == 999 : verifyOld(node);
          }).valid, "reintento culmina cascada de hoja, dos internas y raíz nueva");
    std::cout << "Fallos de preparación inyectados: " << attempts << '\n';
}

} // namespace

TX main() {
    using Asc = Harness<BPlusAscTraits<TX>>;
    using Desc = Harness<BPlusDescTraits<TX>>;
    static_assert(!std::is_abstract_v<BaseBPlusTree<BPlusAscTraits<TX>>>);
    for (Size order : {Size{3}, Size{4}, Size{5}, Size{6}, Size{8}}) {
        rootGrowth<Asc>(order, 1);
        rootGrowth<Asc>(order, -1);
        rootGrowth<Desc>(order, -1);
    }
    internalPositions();
    scale<BPlusAscTraits<TX>>(100, 3, false, false);
    scale<BPlusDescTraits<TX>>(1000, 4, true, false);
    scale<BPlusTraits<TX, MagnitudeLess>>(10000, 8, true, true);
    exceptions();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
