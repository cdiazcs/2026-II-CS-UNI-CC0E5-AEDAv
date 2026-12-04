#include "../containers/trees/bplus_tree.h"
#include "bplus_test_support.h"
#include <algorithm>
#include <iostream>
#include <random>
#include <string_view>

namespace {
using Role = BPlusPageRole;
using bplus_test::inspect;
using bplus_test::snapshot;
Size checks{}, failures{};
void check(bool ok, std::string_view label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

template <typename Traits>
class Tree : public BPlusQueryBase<Traits> {
    using Base = BPlusQueryBase<Traits>;
public:
    using typename Base::Page;
    using Value = typename Base::value_type;

private:
    using typename Base::PageOwner;
    TX nextKey{};
    TX sign{1};

    PageOwner leaf(Size count) {
        auto page = this->make_page(Role::Leaf);
        for (Index i{}; i < count; ++i) {
            const TX key = nextKey++ * sign;
            page->insertRecord(i, Value{key}, -key);
            ++this->m_size;
        }
        if (this->m_lastLeaf) this->m_lastLeaf->linkNext(*page);
        else this->m_firstLeaf = page.get();
        this->m_lastLeaf = page.get();
        return page;
    }

    void attach(Page& parent, PageOwner child) {
        if (parent.childCount())
            parent.insertSeparator(parent.separatorCount(), this->first_record(*child).value());
        parent.insertChild(parent.childCount(), std::move(child));
    }

    PageOwner minimumTree(Size height) {
        if (height == 1) return leaf(2);
        auto page = this->make_page(Role::Internal);
        attach(*page, minimumTree(height - 1));
        attach(*page, minimumTree(height - 1));
        return page;
    }

public:
    using Base::Base;
    const Page* root() const { return this->m_root.get(); }
    const Page* first() const { return this->m_firstLeaf; }
    const Page* last() const { return this->m_lastLeaf; }

    void leaves(std::initializer_list<Size> counts, TX direction = 1) {
        sign = direction;
        auto parent = this->make_page(Role::Internal);
        for (Size count : counts) attach(*parent, leaf(count));
        this->m_root = std::move(parent);
    }

    void branches(std::initializer_list<Size> counts) {
        auto root = this->make_page(Role::Internal);
        for (Size count : counts) {
            auto branch = this->make_page(Role::Internal);
            for (Index i{}; i < count; ++i) attach(*branch, leaf(2));
            attach(*root, std::move(branch));
        }
        this->m_root = std::move(root);
    }

    void cascade() { this->m_root = minimumTree(4); }
};

using Asc = Tree<BPlusAscTraits<TX>>;
using Desc = Tree<BPlusDescTraits<TX>>;

template <typename BPlus>
bool valid(const BPlus& tree) {
    return inspect(tree, [](const auto& node) { return node.getRef() == -node.value(); }).valid;
}

void local() {
    Asc tree(5);
    check(!tree.remove(1), "eliminar del vacío");
    for (TX key : {1, 2, 3, 4}) tree.push_back(key, -key);
    check(!tree.remove(9) && tree.size() == 4, "clave ausente");
    check(tree.remove(2) && tree.remove(4) && tree.remove(1) && tree.size() == 1 &&
          tree.find(3)->getRef() == -3 && valid(tree), "borrado medio, final e inicial de raíz hoja");
    check(!tree.remove(2) && tree.remove(3) && tree.empty() && !tree.root() && !tree.first() &&
          !tree.last() && tree.height() == 0, "borrar último y repetir ausencia");
    check(tree.insert(2, -2) && valid(tree), "reinserción tras vaciado");

    Asc ordered(4);
    ordered.leaves({2, 3, 2});
    const auto* root = ordered.root();
    check(ordered.remove(2) && root->separator(0) == 3 && root->separator(1) == 5 &&
          ordered.size() == 6 && valid(ordered), "repara solo separador del primer registro borrado");
}

void leafBalance() {
    {
        Asc tree(4);
        tree.leaves({3, 2, 3});
        const auto* middle = tree.root()->child(1);
        check(tree.remove(3) && tree.first()->recordCount() == 2 && middle->record(0).value() == 2 &&
              middle->record(0).getRef() == -2 && tree.last()->recordCount() == 3 && valid(tree),
              "ambos donantes disponibles: elige el izquierdo");
    }
    {
        Desc tree(4);
        tree.leaves({2, 3}, -1);
        check(tree.remove(0) && tree.first()->record(1).value() == -2 &&
              tree.root()->separator(0) == -3 && valid(tree), "préstamo derecho con comparador descendente");
    }
    {
        Asc tree(4);
        tree.leaves({2, 2, 3});
        check(tree.remove(2) && tree.first()->recordCount() == 2 && tree.root()->child(1)->record(1).value() == 4 &&
              valid(tree), "izquierda al mínimo: presta la derecha");
    }
    for (Index position{}; position < 3; ++position) {
        Asc tree(4);
        tree.leaves({2, 2, 2});
        const auto* first = tree.first();
        const auto* expectedLast = tree.root()->child(position == 2 ? 1 : 2);
        const TX key = tree.root()->child(position)->record(0).value();
        check(tree.remove(key) && tree.first() == first && tree.last() == expectedLast &&
              tree.root()->childCount() == 2 && tree.size() == 5 && valid(tree),
              "fusión en hoja inicial, intermedia o final: conserva izquierda y repara extremos");
    }
    Asc tree(4);
    tree.leaves({2, 2});
    check(tree.remove(0) && tree.root() == tree.first() && tree.first() == tree.last() &&
          tree.height() == 1 && valid(tree), "fusión de hojas y contracción de raíz");
}

void internalBalance() {
    {
        Asc tree(4);
        tree.branches({3, 2, 3});
        const auto* borrowed = tree.root()->child(0)->child(2);
        check(tree.remove(6) && tree.root()->child(1)->child(0) == borrowed &&
              borrowed->parent() == tree.root()->child(1) && tree.root()->child(2)->childCount() == 3 &&
              tree.root()->separator(0) == 4 && valid(tree), "préstamo interno desde izquierda conserva identidad");
    }
    {
        Asc tree(4);
        tree.branches({2, 2, 3});
        const auto* borrowed = tree.root()->child(2)->child(0);
        check(tree.remove(5) && tree.root()->child(1)->child(1) == borrowed &&
              borrowed->parent() == tree.root()->child(1) && tree.root()->separator(1) == 10 &&
              valid(tree), "préstamo interno derecho conserva el límite de una rama positiva");
    }
    for (Index position : {Index{0}, Index{1}}) {
        Asc tree(4);
        tree.branches({2, 2, 2});
        const auto* first = tree.root()->child(0);
        const TX key = tree.root()->child(position)->child(0)->record(0).value();
        check(tree.remove(key) && tree.root()->childCount() == 2 && tree.root()->child(0) == first &&
              first->childCount() == 3 && tree.height() == 3 && valid(tree),
              "fusión interna a izquierda o derecha");
    }
    {
        Asc tree(4);
        tree.branches({2, 3});
        check(tree.remove(4) && tree.root()->separator(0) == 5 && tree.root()->child(1)->separator(0) == 8 &&
              valid(tree), "reparación del límite desde hijo cero sin cambiar otro separador");
    }
    Asc tree(4);
    tree.cascade();
    const auto* successor = tree.root()->child(0);
    check(tree.remove(0) && tree.root() == successor && tree.height() == 3 &&
          tree.size() == 15 && valid(tree), "dos fusiones internas y contracción en cascada");
    Size contractions = 1;
    for (TX key = 1; key < 16; ++key) {
        const Size height = tree.height();
        const bool removed = tree.remove(key);
        contractions += tree.height() < height;
        check(removed && !tree.contains(key) && valid(tree), "vaciado válido tras cada eliminación");
    }
    check(contractions == 4 && !tree.first() && !tree.last() && tree.insert(10, -10) &&
          valid(tree), "contracciones sucesivas y reinserción");
}

struct Magnitude {
    bool operator()(TX a, TX b) const {
        const auto magnitude = [](TXX v) { return v < 0 ? -v : v; };
        return magnitude(a) < magnitude(b);
    }
};

template <typename BPlus>
void mixed(Size order, Size seed, TX sign) {
    BPlus tree(order);
    constexpr TX domain = 130;
    bool present[domain]{};
    std::mt19937 random(seed);
    std::uniform_int_distribution<TX> pick(0, domain - 1);
    std::uniform_int_distribution<TX> operation(0, 3);
    Size size{};
    for (Size step{}; step < 650; ++step) {
        const TX id = pick(random);
        const TX key = sign * id;
        bool agreed = true;
        switch (operation(random)) {
        case 0:
            agreed = tree.insert(key, -key) == !present[id];
            if (!present[id]) ++size;
            present[id] = true;
            break;
        case 1:
            agreed = tree.remove(key) == present[id];
            if (present[id]) --size;
            present[id] = false;
            break;
        case 2: {
            const auto node = tree.find(key);
            agreed = tree.contains(key) == present[id] && node.has_value() == present[id] &&
                     (!node || (node->value() == key && node->getRef() == -key));
            break;
        }
        case 3: {
            const TX a = pick(random);
            const TX b = pick(random);
            const auto result = tree.rangeSearch(sign * a, sign * b);
            Index i{};
            if (a < b)
                for (TX j = a; j < b; ++j)
                    if (present[j]) {
                        agreed = agreed && i < result.size() && result[i].value() == sign * j &&
                                 result[i].getRef() == -sign * j;
                        ++i;
                    }
            agreed = agreed && i == result.size();
            break;
        }
        }
        const auto audit = inspect(tree, [&](const auto& value) {
            const TX id = sign * value.value();
            return id >= 0 && id < domain && present[id] && value.getRef() == -value.value();
        });
        check(agreed && audit.valid && audit.records == size, "secuencia mixta contra oráculo e invariantes");
    }
}

void views() {
    Tree<BPlusTraits<TX, Magnitude>> tree(4);
    for (TX key : {-1, -2, -3, -4, -5}) tree.push_back(key, -key);
    check(tree.remove(3) && !tree.find(-3) && tree.contains(4) && valid(tree),
          "elimina equivalente por magnitud");
    const auto result = tree.rangeSearch(2, 5);
    std::ostringstream forward, reverse;
    forward << tree;
    reverse << tree.reversed();
    check(result.size() == 2 && result[0].value() == -2 && result[0].getRef() == 2 &&
          result[1].value() == -4 && forward.str() == "[(-1,1),(-2,2),(-4,4),(-5,5)]" &&
          reverse.str() == "[(-5,5),(-4,4),(-2,2),(-1,1)]", "rangeSearch, recorridos y Printable tras borrar");
}

void scale(TX count, TX sequence) {
    Asc tree(4);
    auto keys = std::make_unique<TX[]>(count);
    auto live = std::make_unique<bool[]>(count);
    for (TX i{}; i < count; ++i) {
        tree.insert(i, -i);
        keys[i] = sequence == 1 ? count - i - 1 : i;
        live[i] = true;
    }
    if (sequence == 2) {
        std::mt19937 generator(9001);
        std::shuffle(keys.get(), keys.get() + count, generator);
    }
    const Size height = tree.height();
    Size contractions{};
    for (TX i{}; i < count; ++i) {
        const Size previousHeight = tree.height();
        const auto key = keys[i];
        const bool removed = tree.remove(key);
        live[key] = false;
        contractions += tree.height() < previousHeight;
        check(removed && !tree.contains(key), "borrado de escala");
        if ((i + 1) % 100 == 0) {
            const auto audit = inspect(tree, [&](const auto& node) {
                return live[node.value()] && node.getRef() == -node.value();
            });
            const Size expected = count - i - 1;
            check(audit.valid && audit.records == expected, "oráculo de escala por lotes");
        }
    }
    check(tree.empty() && contractions == height, "escala termina vacía y contabiliza todas las contracciones");
    std::cout << "Escala: " << count << " registros, altura " << height << ", contracciones " << contractions << '\n';
}

struct Throwing {
    inline static std::optional<Size> budget;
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
    Throwing& operator=(const Throwing& other) { step(); key = other.key; return *this; }
    friend bool operator<(const Throwing& left, const Throwing& right) { step(); return left.key < right.key; }
    friend std::ostream& operator<<(std::ostream& out, const Throwing& value) { return out << '[' << value.key << ']'; }
};

void exceptionFixture(std::string_view name, TX key, auto install) {
    Tree<BPlusAscTraits<Throwing>> tree(4);
    install(tree);
    const auto before = snapshot(tree);
    const auto verify = [](const auto& node) { return node.getRef() == -node.value().key; };
    Size faults{};
    bool removed = false;
    for (Size budget{}; budget < 300 && !removed; ++budget) {
        Throwing::budget = budget;
        try { removed = tree.remove(Throwing{key}); }
        catch (const std::runtime_error&) {
            Throwing::budget.reset();
            ++faults;
            check(snapshot(tree) == before && inspect(tree, verify).valid,
                  "excepción en preparación conserva todos los propietarios, registros y enlaces");
        }
        Throwing::budget.reset();
    }
    check(faults > 0 && removed && inspect(tree, verify).valid && !tree.contains(Throwing{key}),
          "reintento exitoso tras fallos de preparación");
    std::cout << "Fallos inyectados (" << name << "): " << faults << '\n';
}
} // namespace

TX main() {
    local();
    leafBalance();
    internalBalance();
    views();
    for (Size order : {Size{3}, Size{4}, Size{5}, Size{6}, Size{8}}) {
        mixed<Asc>(order, order + 17, 1);
        mixed<Desc>(order, order + 31, -1);
    }
    mixed<Tree<BPlusTraits<TX, Magnitude>>>(5, 77, -1);
    scale(100, 0);
    scale(1000, 1);
    scale(10000, 2);
    exceptionFixture("local y separador", 2, [](auto& tree) { tree.leaves({2, 3, 2}); });
    exceptionFixture("préstamo de hoja", 3, [](auto& tree) { tree.leaves({3, 2, 3}); });
    exceptionFixture("fusión de hoja", 2, [](auto& tree) { tree.leaves({2, 2, 2}); });
    exceptionFixture("préstamo interno", 5, [](auto& tree) { tree.branches({2, 2, 3}); });
    exceptionFixture("cascada y raíz", 0, [](auto& tree) { tree.cascade(); });
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
