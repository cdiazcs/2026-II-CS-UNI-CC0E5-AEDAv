#include "../containers/trees/bplus_tree_validator.h"
#include "bplus_test_support.h"
#include <iostream>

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

struct Magnitude {
    bool operator()(TX a, TX b) const {
        const auto absolute = [](TXX n) { return n < 0 ? -n : n; };
        return absolute(a) < absolute(b);
    }
};

template <typename Traits>
class Fixture : public BPlusTree<Traits> {
    using Base = BPlusTree<Traits>;
public:
    using typename Base::Page;
    using Base::Base;
    Page* root() { return this->m_root.get(); }
    const Page* root() const { return this->m_root.get(); }
    const Page* first() const { return this->m_firstLeaf; }
    const Page* last() const { return this->m_lastLeaf; }

    void wrongEndpoint() { this->m_firstLeaf = this->m_lastLeaf; }
    void wrongLast() { this->m_lastLeaf = this->m_firstLeaf; }
    void wrongSize() { ++this->m_size; }

    void differentDepths() {
        auto root = this->make_page(Role::Internal);
        auto internal = this->make_page(Role::Internal);
        auto first = this->make_page(Role::Leaf);
        auto second = this->make_page(Role::Leaf);
        auto last = this->make_page(Role::Leaf);
        first->insertRecord(0, 1);
        second->insertRecord(0, 2);
        last->insertRecord(0, 3);
        first->linkNext(*second);
        second->linkNext(*last);
        this->m_firstLeaf = first.get();
        this->m_lastLeaf = last.get();
        internal->insertChild(0, std::move(second));
        auto extra = this->make_page(Role::Leaf);
        extra->insertRecord(0, 4);
        last->linkNext(*extra);
        this->m_lastLeaf = extra.get();
        internal->insertChild(1, std::move(last));
        internal->insertChild(2, std::move(extra));
        internal->insertSeparator(0, 3);
        internal->insertSeparator(1, 4);
        root->insertChild(0, std::move(first));
        root->insertChild(1, std::move(internal));
        root->insertSeparator(0, 2);
        this->m_size = 4;
        this->m_root = std::move(root);
    }
};
using Asc = Fixture<BPlusAscTraits<TX>>;

template <typename Traits>
void validTrees(TX sign) {
    for (Size order : {3, 4, 5, 6, 8}) {
        Fixture<Traits> tree(order);
        BPlusTreeValidator validator(tree);
        check(validator.run() && validator.statistics().pages == 0, "árbol vacío");
        tree.push_back(sign, -sign);
        check(validator.run() && validator.statistics().leaves == 1 && validator.statistics().height == 1,
              "una hoja y estadísticas");
        for (TX i = 2; i <= 120; ++i) tree.push_back(sign * i, -sign * i);
        check(validator.run() && validator.statistics().height >= 3 && validator.statistics().records == 120,
              "árbol multinivel tras inserción");
        for (TX i = 2; i <= 120; i += 2) tree.remove(sign * i);
        check(validator.run() && validator.statistics().records == 60 &&
              bplus_test::inspect(tree, [](const auto& node) {
                  return node.value() % 2 != 0 && node.getRef() == -node.value();
              }).valid, "borrado y oráculo independiente");
        auto copy = tree;
        auto moved = std::move(copy);
        check(validateBPlusTree(tree).empty() && validateBPlusTree(copy).empty() &&
              validateBPlusTree(moved).empty(), "valida origen, copia y destino movido");
    }
}

void rejects(std::string_view expected, auto corrupt) {
    Asc tree(3);
    for (TX key : {1, 2, 3, 4}) tree.insert(key);
    corrupt(tree);
    const auto message = validateBPlusTree(tree);
    check(message.starts_with("Nivel ") && message.find(expected) != std::string::npos, expected);
}

// Vista controlada sin propiedad: la raíz candidata sigue teniendo su padre real.
struct RootView {
    using Page = Asc::Page;
    using Node = Asc::Node;
    using Compare = Asc::Compare;
    struct Root {
        const Page* pointer;
        const Page* get() const { return pointer; }
        explicit operator bool() const { return pointer; }
    };

    const Asc& tree;
    Root m_root;
    const Page* m_firstLeaf{};
    const Page* m_lastLeaf{};
    auto& mutex() const { return tree.mutex(); }
    Size order() const { return tree.order(); }
    Size size() const { return tree.size(); }
    Size height() const { return tree.height(); }
};

void invalidTrees() {
    rejects("separador distinto", [](Asc& tree) { tree.root()->replaceSeparator(0, -9); });
    rejects("ocupacion", [](Asc& tree) { tree.root()->child(0)->eraseRecord(0); });
    rejects("cantidad de separadores", [](Asc& tree) { tree.root()->eraseSeparator(0); });
    rejects("cadena de hojas", [](Asc& tree) { tree.root()->child(1)->unlinkLeaf(); });
    rejects("cadena de hojas", [](Asc& tree) { tree.wrongEndpoint(); });
    rejects("extremo final", [](Asc& tree) { tree.wrongLast(); });
    rejects("tamano", [](Asc& tree) { tree.wrongSize(); });
    rejects("claves equivalentes", [](Asc& tree) {
        tree.root()->child(0)->record(0).value() = tree.root()->child(1)->record(0).value();
    });
    Asc tree(3);
    tree.differentDepths();
    check(validateBPlusTree(tree).find("profundidad") != std::string::npos, "profundidad desigual");
    const RootView view{tree, {tree.root()->child(0)}};
    check(validateBPlusTree(view).find("padre incorrecto") != std::string::npos,
          "padre incorrecto sin fabricar un segundo propietario");

    Asc missingChild(3);
    for (TX key : {1, 2, 3, 4}) missingChild.insert(key);
    auto detached = missingChild.root()->extractChild(2);
    check(validateBPlusTree(missingChild).find("cantidad de separadores") != std::string::npos,
          "retirar un hijo sin separador rompe la relación de cantidades");
    missingChild.root()->insertChild(2, std::move(detached));
    check(validateBPlusTree(missingChild).empty(), "restaura la propiedad del hijo de prueba");
}
} // namespace

TX main() {
    validTrees<BPlusAscTraits<TX>>(1);
    validTrees<BPlusDescTraits<TX>>(1);
    validTrees<BPlusTraits<TX, Magnitude>>(-1);
    invalidTrees();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
