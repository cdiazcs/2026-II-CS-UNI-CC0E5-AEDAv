#include "../containers/trees/bplus_tree.h"
#include <iostream>
#include <optional>
#include <string_view>
#include <type_traits>

namespace {

using Role = BPlusPageRole;
Size checks{}, failures{};

void check(bool condition, std::string_view description) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FALLO: " << description << '\n';
    }
}

template <typename Traits>
class Harness : public BaseBPlusTree<Traits> {
    using Base = BaseBPlusTree<Traits>;

public:
    using typename Base::Page;
    using typename Base::value_type;
    using typename Base::ForwardIterator;
    using typename Base::InsertResult;
    using Base::Base;
    using Base::first_record;
    using Base::insert_without_split;
    using Base::locate_leaf;
    using Base::repair_first_value;

    const Page* root() const { return this->m_root.get(); }
    const Page* first() const { return this->m_firstLeaf; }
    const Page* last() const { return this->m_lastLeaf; }

    ForwardIterator begin() const override { return ForwardIterator(this->m_firstLeaf); }
    ForwardIterator end() const override { return ForwardIterator(); }

    void push_back(const value_type& value, Ref ref = 0) override {
        if (insert_without_split(value, ref) == InsertResult::NeedsSplit)
            throw std::length_error("El árbol de prueba requiere una división");
    }

    void eraseFixtureFirst(Page& leaf) {
        leaf.eraseRecord(0);
        --this->m_size;
    }

    // Escenario de tres niveles, con tres ramas y dos hojas por rama.
    Page* installScenario(TX sign) {
        auto root = this->make_page(Role::Internal);
        Page* last = nullptr;
        Page* changed = nullptr;
        for (TX group{}; group < 3; ++group) {
            auto branch = this->make_page(Role::Internal);
            for (TX offset{}; offset < 2; ++offset) {
                const TX first = 1 + group * 10 + offset * 4;
                auto leaf = this->make_page(Role::Leaf);
                leaf->insertRecord(0, sign * first, -first);
                leaf->insertRecord(1, sign * (first + 2), first * 10);
                if (last) last->linkNext(*leaf);
                else this->m_firstLeaf = leaf.get();
                last = leaf.get();
                if (group == 1 && offset == 0) changed = last;
                if (offset != 0) branch->insertSeparator(0, sign * first);
                branch->insertChild(branch->childCount(), std::move(leaf));
            }
            if (group != 0) root->insertSeparator(root->separatorCount(), sign * (1 + group * 10));
            root->insertChild(root->childCount(), std::move(branch));
        }
        this->m_root = std::move(root);
        this->m_lastLeaf = last;
        this->m_size = 12;
        return changed;
    }
};

template <typename Traits>
void rootInsertion(TX sign) {
    using Tree = Harness<Traits>;
    using Result = typename Tree::InsertResult;
    for (const Size order : {Size{3}, Size{4}, Size{5}, Size{6}, Size{8}}) {
        Tree tree(order);
        check(tree.empty() && !tree.root() && !tree.first() && !tree.last() &&
              tree.height() == 0 && tree.size() == 0 && tree.order() == order,
              "estado inicial y orden de configuración");
        check(!tree.locate_leaf(1).leaf && tree.locate_leaf(1).index == 0, "localización desde árbol vacío");
        const TX value = 0;
        check(tree.insert_without_split(value, -10) == Result::Inserted &&
              tree.root() == tree.first() && tree.first() == tree.last() &&
              tree.root()->isLeaf() && tree.root()->order() == order &&
              !tree.root()->parent() && !tree.root()->prev() && !tree.root()->next() &&
              tree.root()->record(0).getRef() == -10 && tree.height() == 1 && tree.size() == 1,
              "primera raíz publicada con referencia, tamaño y extremos");
        const auto* root = tree.root();
        check(tree.insert_without_split(value, -10) == Result::Duplicate, "duplicado exacto");
        Size inserted = 1;
        for (const TX key : {-6, 6, -3, 3, -1, 1}) {
            if (inserted == order - 1) break;
            check(tree.insert_without_split(sign * key, key * 10) == Result::Inserted,
                  "inserción local con capacidad");
            const auto result = tree.locate_leaf(sign * key);
            check(result.leaf->record(result.index).getValue() == sign * key &&
                  result.leaf->record(result.index).getRef() == key * 10, "posición y referencia del registro");
            ++inserted;
        }
        bool ordered = true;
        for (Index i = 1; i < root->recordCount(); ++i)
            ordered = ordered && typename Traits::Compare{}(root->record(i - 1).getValue(), root->record(i).getValue());
        check(ordered && inserted == tree.size() && tree.size() == root->recordCapacity(),
              "la hoja llena mantiene orden y capacidad estable");
        check(tree.insert_without_split(value, 999) == Result::Duplicate &&
              tree.locate_leaf(value).leaf->record(tree.locate_leaf(value).index).getRef() == -10,
              "duplicado con otra referencia en hoja llena conserva registro");
        check(tree.insert_without_split(99, 12) == Result::NeedsSplit && tree.root() == root &&
              tree.size() == inserted && root->recordCount() == inserted && tree.height() == 1 &&
              tree.locate_leaf(99).index <= inserted, "necesidad de división preserva página y tamaño");
        tree.clear();
        check(tree.empty() && !tree.root() && !tree.first() && !tree.last() &&
              tree.height() == 0 && tree.size() == 0 && tree.begin() == tree.end(), "limpieza restablece observadores");
        tree.push_back(5, 8);
        check(!tree.empty() && tree.size() == 1 && (*tree.begin()).getRef() == 8, "reinserción real del arnés");
    }
}

struct AbsoluteLess {
    bool operator()(TX left, TX right) const {
        const auto absolute = [](TXX value) { return value < 0 ? -value : value; };
        return absolute(left) < absolute(right);
    }
};

template <typename Traits>
void descendAndRepair(TX sign) {
    using Tree = Harness<Traits>;
    using Result = typename Tree::InsertResult;
    Tree tree(4);
    auto* changed = tree.installScenario(sign);
    const auto* root = tree.root();
    check(tree.height() == 3 && tree.size() == 12 && !tree.empty(), "escenario de tres niveles");
    check(tree.locate_leaf(sign).leaf == tree.first(), "descenso por primer hijo");
    check(tree.locate_leaf(sign * 11).leaf == changed && tree.locate_leaf(sign * 11).index == 0,
          "igualdad con separador raíz baja al hijo correspondiente");
    const auto midpoint = tree.locate_leaf(sign * 12);
    check(midpoint.leaf == changed && midpoint.index == 1, "posición dentro de hoja de rama intermedia");
    const auto last = tree.locate_leaf(sign * 25);
    check(last.leaf == tree.last() && last.index == 0, "igualdad interna alcanza la última hoja");
    check(tree.locate_leaf(sign * 100).leaf == last.leaf && tree.locate_leaf(sign * 100).index == 2,
          "descenso por último hijo con búsqueda ausente");
    check(Tree::first_record(*root).getValue() == sign &&
          Tree::first_record(*root->child(1)).getValue() == sign * 11, "primer registro de subárbol según Compare");
    check(tree.insert_without_split(sign * 12, -400) == Result::Inserted && tree.size() == 13 &&
          root->separator(0) == sign * 11 && changed->record(1).getRef() == -400,
          "inserción ordinaria en rama positiva conserva el límite");
    check(tree.insert_without_split(0, -12) == Result::Inserted && tree.size() == 14 &&
          tree.first()->record(0).getValue() == 0 && root->separator(0) == sign * 11 &&
          root->separator(1) == sign * 21 && root->child(0)->separator(0) == sign * 5,
          "nuevo primer valor global no altera separadores");

    // Emula la pérdida del primer registro durante una operación futura y repara su límite.
    tree.eraseFixtureFirst(*changed);
    tree.repair_first_value(*changed);
    check(root->separator(0) == sign * 12 && root->separator(1) == sign * 21 &&
          changed->parent()->separator(0) == sign * 15 &&
          tree.locate_leaf(sign * 12).leaf == changed, "repara límite ascendiendo desde el hijo cero");
    auto* next = changed->next();
    check(tree.insert_without_split(sign * 18, 180) == Result::Inserted, "prepara hoja donante dentro de capacidad");
    tree.eraseFixtureFirst(*next);
    tree.repair_first_value(*next);
    check(changed->parent()->separator(0) == sign * 17 && root->separator(0) == sign * 12 &&
          tree.locate_leaf(sign * 17).leaf == next, "reparación directa conserva el resto de separadores");
    auto* first = changed->prev()->prev();
    tree.eraseFixtureFirst(*first);
    tree.repair_first_value(*first);
    check(Tree::first_record(*root).getValue() == sign && root->separator(0) == sign * 12 &&
          root->child(0)->separator(0) == sign * 5, "propagación por hijos cero termina en raíz");

    Size count{};
    for (auto it = tree.begin(); it != tree.end(); ++it) ++count;
    check(count == 12 && count == tree.size() && tree.first()->prev() == nullptr && tree.last()->next() == nullptr,
          "cursor real cruza hojas y termina en centinela");
}

struct ThrowingValue {
    TX value{};
    inline static std::optional<Size> assignments;

    explicit ThrowingValue(TX key = 0) : value(key) {}
    ThrowingValue(const ThrowingValue&) = default;
    ThrowingValue& operator=(const ThrowingValue& other) {
        if (assignments) {
            if (*assignments == 0) throw std::runtime_error("asignación instrumentada");
            --*assignments;
        }
        value = other.value;
        return *this;
    }
    friend bool operator<(const ThrowingValue& a, const ThrowingValue& b) { return a.value < b.value; }
};

template <typename Op>
bool throwsAssignment(Size successful, Op operation) {
    ThrowingValue::assignments = successful;
    bool thrown = false;
    try { operation(); }
    catch (const std::runtime_error&) { thrown = true; }
    ThrowingValue::assignments.reset();
    return thrown;
}

void exceptions() {
    Harness<BPlusAscTraits<ThrowingValue>> tree(5);
    check(throwsAssignment(0, [&] { tree.insert_without_split(ThrowingValue{1}, -10); }) &&
          tree.empty() && tree.size() == 0 && tree.height() == 0 && !tree.root() && !tree.first() && !tree.last(),
          "fallo de raíz provisional conserva el árbol vacío");
    tree.push_back(ThrowingValue{2}, 20);
    tree.push_back(ThrowingValue{4}, 40);
    const auto* root = tree.root();
    check(throwsAssignment(2, [&] { tree.insert_without_split(ThrowingValue{3}, 30); }) &&
          tree.root() == root && tree.size() == 2 && tree.first() == root && tree.last() == root &&
          root->record(0).getValue().value == 2 && root->record(0).getRef() == 20 &&
          root->record(1).getValue().value == 4 && root->record(1).getRef() == 40,
          "fallo después de preparar parte de la hoja preserva valores y propiedad");
    tree.push_back(ThrowingValue{3}, 30);
    check(root->record(1).getValue().value == 3 && root->record(1).getRef() == 30 && tree.size() == 3,
          "reintento lógico conserva identidad de la página");
}

} // namespace

TX main() {
    static_assert(!std::is_abstract_v<BaseBPlusTree<BPlusAscTraits<TX>>>);
    rootInsertion<BPlusAscTraits<TX>>(1);
    rootInsertion<BPlusDescTraits<TX>>(-1);
    Harness<BPlusTraits<TX, AbsoluteLess>> custom(3);
    custom.push_back(-3, 33);
    check(custom.insert_without_split(3, 300) == decltype(custom)::InsertResult::Duplicate &&
          custom.size() == 1 && (*custom.begin()).getValue() == -3 && (*custom.begin()).getRef() == 33,
          "valores distintos equivalentes conservan el par original");
    descendAndRepair<BPlusAscTraits<TX>>(1);
    descendAndRepair<BPlusDescTraits<TX>>(-1);
    exceptions();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
