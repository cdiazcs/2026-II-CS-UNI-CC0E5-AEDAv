#include "../containers/trees/bplus_tree_validator.h"
#include <iostream>
#include <sstream>
#include <type_traits>

namespace {
Size checks{}, failures{};

void check(bool ok, std::string_view label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

auto text(const auto& value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

struct Magnitude {
    bool operator()(TX a, TX b) const {
        const auto absolute = [](TXX n) { return n < 0 ? -n : n; };
        return absolute(a) < absolute(b);
    }
};

template <typename Traits>
void reverseKeys() {
    BPlusTree<Traits> tree(3);
    tree.rebuild();
    check(tree.empty() && tree.order() == 3 && validateBPlusTree(tree).empty(), "reconstrucción vacía");
    tree.push_back(1, -10);
    tree.rebuild();
    check(tree.size() == 1 && tree.find(1)->getRef() == -10, "reconstrucción de un registro");
    for (TX key = 2; key <= 80; ++key) tree.push_back(key, -10 * key);
    const auto before = text(tree);
    auto oldCopy = tree;
    tree.rebuild();
    check(text(tree) == before && tree.order() == 3 && validateBPlusTree(tree).empty(),
          "reconstrucción multinivel sin cambios de registros");
    tree.call([](auto& node) { node.value() = -node.value(); });
    tree.rebuild();
    bool paired = true;
    for (const auto& node : tree)
        paired = paired && node.value() < 0 && node.getRef() == 10 * node.value();
    const auto& found = tree.FirstThat([](const auto& node) { return node.value() == -73; });
    check(tree.size() == 80 && paired && found.getRef() == -730 && text(oldCopy) == before &&
          validateBPlusTree(tree).empty(), "invierte claves y conserva referencias, copia y Searchable");

    const auto compare = typename Traits::Compare{};
    const TX start = compare(-50, -40) ? -50 : -40;
    const TX end = start == -50 ? -40 : -50;
    const auto range = tree.rangeSearch(start, end);
    check(range.size() == 10 && range[0].getRef() == 10 * start && tree.remove(-73) &&
          tree.insert(-81, -810) && validateBPlusTree(tree).empty(), "rango, inserción y borrado tras reconstruir");
    auto reverse = tree.reversed();
    check((*reverse.begin()).value() == (*tree.rbegin()).value() &&
          (*reverse.begin()).getRef() == (*tree.rbegin()).getRef(), "Reversible con árbol reconstruido");
}

void collisions() {
    BPlusTree<BPlusTraits<TX, Magnitude>> tree(3);
    for (TX key : {-1, 2, -3, 4, -5, 6}) tree.insert(key, 10 * key);
    tree.call([](auto& node) {
        if (node.value() == 2) node.value() = 1;
        if (node.value() == 4) node.value() = 3;
    });
    tree.rebuild();
    const auto one = tree.find(1);
    const auto three = tree.find(3);
    check(tree.size() == 4 && one && one->value() == -1 && one->getRef() == -10 &&
          three && three->value() == -3 && three->getRef() == -30 &&
          validateBPlusTree(tree).empty(), "colisiones conservan el primer registro según Compare");
}

void stringAlias() {
    using Tree = BPlusTree<BPlusAscTraits<std::string>>;
    static_assert(!std::is_abstract_v<Tree>);
    static_assert(!std::is_abstract_v<BPlusTree<BPlusDescTraits<TX>>>);
    Tree source(3);
    source.insert("z", -3);
    source.push_back(R"(a, "b")", 5);
    source.insert("m", -9);
    Tree destination;
    std::stringstream stream;
    stream << source;
    stream >> destination;
    auto copy = destination;
    Tree moved = std::move(copy);
    moved.rebuild();
    const auto node = moved.find(R"(a, "b")");
    check(stream && destination.order() == 5 && text(source) == text(destination) &&
          moved.order() == 5 && node && node->getRef() == 5 && copy.empty() &&
          validateBPlusTree(moved).empty(), "alias de cadenas, flujo, copia, movimiento y rebuild");
    check(moved.remove("z") && !moved.contains("z") && moved.begin() != moved.end() &&
          moved.rbegin() != moved.rend(), "operaciones públicas y recorridos de cadenas");
}

struct Throwing {
    inline static bool failCopy{};
    TX key{};
    explicit Throwing(TX key = 0) : key(key) {}
    Throwing(const Throwing& other) : key(other.key) {
        if (failCopy) throw std::runtime_error("copia rechazada");
    }
    Throwing& operator=(const Throwing&) = default;
    friend bool operator<(const Throwing& a, const Throwing& b) { return a.key < b.key; }
    friend std::ostream& operator<<(std::ostream& out, const Throwing& value) { return out << value.key; }
};

void exceptions() {
    BPlusTree<BPlusAscTraits<Throwing>> tree(3);
    for (TX key = 1; key <= 21; ++key) tree.insert(Throwing{key}, -key);
    for (const bool altered : {false, true}) {
        if (altered) tree.call([](auto& node) { node.value().key = -node.value().key; });
        const auto old = text(tree);
        const auto begin = tree.begin();
        Throwing::failCopy = true;
        bool thrown = false;
        try { tree.rebuild(); }
        catch (const std::runtime_error&) { thrown = true; }
        Throwing::failCopy = false;
        check(thrown && text(tree) == old && tree.begin() == begin && tree.size() == 21 &&
              validateBPlusTree(tree).empty() == !altered,
              "fallo conserva estado previo tanto válido como modificado");
    }
    tree.rebuild();
    const auto found = tree.find(Throwing{-21});
    check(validateBPlusTree(tree).empty() && found && found->getRef() == -21,
          "reintento reconstruye claves editadas y conserva referencias");
}
} // namespace

TX main() {
    reverseKeys<BPlusAscTraits<TX>>();
    reverseKeys<BPlusDescTraits<TX>>();
    collisions();
    stringAlias();
    exceptions();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
