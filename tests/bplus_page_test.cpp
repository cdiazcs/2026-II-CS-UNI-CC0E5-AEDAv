#include "../containers/trees/bplus_tree.h"
#include <iostream>
#include <string_view>
#include <type_traits>

namespace {

using Role = BPlusPageRole;
using Page = BPlusPage<TX>;
Size checks{}, failures{};

void check(bool ok, std::string_view label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

template <typename Error, typename Operation>
void rejects(Operation operation, std::string_view label) {
    try {
        operation();
        check(false, label);
    } catch (const Error&) {
        check(true, label);
    } catch (...) {
        check(false, label);
    }
}

void capacities() {
    for (const Size order : {Size{3}, Size{4}, Size{5}, Size{6}, Size{8}}) {
        Page leaf(Role::Leaf, order);
        Page internal(Role::Internal, order);
        check(leaf.role() == Role::Leaf && internal.role() == Role::Internal &&
              leaf.order() == order && internal.order() == order, "roles y orden configurados");
        check(leaf.recordCapacity() == order - 1 && leaf.minRecords() == order / 2 &&
              leaf.recordSlots() == order && leaf.childSlots() == 0 && leaf.separatorSlots() == 0,
              "capacidad estable y física de la hoja");
        check(internal.childCapacity() == order && internal.minChildren() == order / 2 + order % 2 &&
              internal.separatorCapacity() == order - 1 && internal.childSlots() == order + 1 &&
              internal.separatorSlots() == order && internal.recordSlots() == 0,
              "capacidad estable y física de la interna");
        check(leaf.recordCount() == 0 && leaf.separatorCount() == 0 && leaf.childCount() == 0 &&
              internal.recordCount() == 0 && internal.separatorCount() == 0 && internal.childCount() == 0,
              "páginas recién creadas vacías");
    }

    Page default_page(Role::Leaf);
    check(default_page.order() == 5, "orden predeterminado");
    for (const Size order : {Size{0}, Size{1}, Size{2}})
        rejects<std::invalid_argument>([&] { Page invalid(Role::Leaf, order); }, "rechaza orden menor que 3");

    const Size maximum = std::numeric_limits<Size>::max();
    for (const auto role : {Role::Leaf, Role::Internal})
        rejects<std::length_error>([&] { Page invalid(role, maximum); }, "rechaza orden máximo antes de sumar");
    rejects<std::length_error>([&] { Page invalid(Role::Leaf, maximum / sizeof(Page::Node) + 1); },
                              "rechaza el desbordamiento en bytes de los registros");
    rejects<std::length_error>([&] { Page invalid(Role::Internal, maximum - 1); },
                              "rechaza el desbordamiento en bytes de una página interna");
}

void records() {
    Page page(Role::Leaf, 4);
    page.insertRecord(0, 20, -200);
    page.insertRecord(0, 10, 100);
    page.insertRecord(2, 40, 400);
    page.insertRecord(2, 30, 300);
    check(page.recordCount() == 4 && page.record(0).getValue() == 10 &&
          page.record(1).getRef() == -200 && page.record(2).getRef() == 300 &&
          page.record(3).getValue() == 40, "inserción al principio, medio y final conserva pares");
    rejects<std::length_error>([&] { page.insertRecord(4, 50); }, "rechaza registros por encima del slot extra");
    rejects<std::out_of_range>([&] { page.insertRecord(5, 0); }, "rechaza posición de inserción inválida");
    rejects<std::out_of_range>([&] { page.record(4); }, "rechaza lectura fuera de rango");
    rejects<std::out_of_range>([&] { page.eraseRecord(4); }, "rechaza borrado fuera de rango");
    check(page.recordCount() == 4 && page.record(3).getRef() == 400, "rechazos preservan los registros");
    const auto removed = page.eraseRecord(1);
    check(removed.getValue() == 20 && removed.getRef() == -200 && page.recordCount() == 3 &&
          page.record(1).getValue() == 30 && page.record(2).getValue() == 40, "extracción de registro y desplazamiento");
    page.insertRecord(3, page.record(0).getValue(), -13);
    check(page.record(3).getValue() == 10 && page.record(3).getRef() == -13,
          "el almacenamiento local conserva la posición pedida");
    rejects<std::logic_error>([&] { page.separator(0); }, "hoja rechaza acceso a separador");
    rejects<std::logic_error>([&] { page.insertSeparator(0, 10); }, "hoja rechaza inserción de separador");
    rejects<std::logic_error>([&] { page.eraseSeparator(0); }, "hoja rechaza borrar separador");
    rejects<std::logic_error>([&] { page.childPosition(10); }, "hoja rechaza enrutamiento interno");
    rejects<std::logic_error>([&] { page.child(0); }, "hoja rechaza acceso a hijo");
    rejects<std::logic_error>([&] { page.extractChild(0); }, "hoja rechaza extracción de hijo");
}

struct AbsoluteLess {
    bool operator()(TX a, TX b) const {
        const auto absolute = [](TXX value) { return value < 0 ? -value : value; };
        return absolute(a) < absolute(b);
    }
};

template <typename Compare>
void boundaries(TX first, TX second, TX third, TX before, TX between, TX matching, TX after) {
    BPlusPage<TX, Compare> leaf(Role::Leaf, 3);
    BPlusPage<TX, Compare> internal(Role::Internal, 3);
    check(leaf.lowerBound(before) == 0 && internal.childPosition(before) == 0, "fronteras sobre páginas vacías");
    for (const TX value : {first, second, third}) {
        leaf.insertRecord(leaf.recordCount(), value);
        internal.insertSeparator(internal.separatorCount(), value);
    }
    check(leaf.lowerBound(before) == 0 && internal.childPosition(before) == 0, "busca antes del primero");
    check(leaf.lowerBound(between) == 1 && internal.childPosition(between) == 1, "busca entre valores");
    check(leaf.lowerBound(matching) == 1 && internal.childPosition(matching) == 2,
          "equivalencia retiene el registro y enruta al siguiente hijo");
    check(leaf.lowerBound(after) == 3 && internal.childPosition(after) == 3, "busca después del último");
}

void separators() {
    Page page(Role::Internal, 3);
    page.insertSeparator(0, 30);
    page.insertSeparator(0, 10);
    page.insertSeparator(1, 20);
    check(page.separatorCount() == 3 && page.separator(0) == 10 && page.separator(1) == 20 &&
          page.separator(2) == 30, "separadores insertados en posiciones explícitas");
    rejects<std::length_error>([&] { page.insertSeparator(3, 40); }, "separadores saturados con slot extra");
    rejects<std::out_of_range>([&] { page.insertSeparator(4, 40); }, "rechaza posición inválida");
    rejects<std::out_of_range>([&] { page.separator(3); }, "acceso fuera de rango");
    rejects<std::out_of_range>([&] { page.eraseSeparator(3); }, "extracción fuera de rango");
    check(page.eraseSeparator(1) == 20 && page.separatorCount() == 2 &&
          page.separator(1) == 30, "extracción desplaza separadores activos");
    page.insertSeparator(2, page.separator(0));
    check(page.separator(2) == 10, "reutiliza slot desocupado");
    rejects<std::logic_error>([&] { page.record(0); }, "interna rechaza acceso a registro");
    rejects<std::logic_error>([&] { page.insertRecord(0, 1); }, "interna rechaza insertar registro");
    rejects<std::logic_error>([&] { page.eraseRecord(0); }, "interna rechaza borrar registro");
    rejects<std::logic_error>([&] { page.lowerBound(1); }, "interna rechaza búsqueda de registros");

    boundaries<std::less<TX>>(10, 20, 30, 0, 15, 20, 40);
    boundaries<std::greater<TX>>(30, 20, 10, 40, 25, 20, 0);
    boundaries<AbsoluteLess>(10, 20, 30, 0, -15, -20, -40);
}

void ownership() {
    auto root = std::make_unique<Page>(Role::Internal, 3);
    auto branch = std::make_unique<Page>(Role::Internal, 3);
    auto leaf = std::make_unique<Page>(Role::Leaf);
    auto* branch_address = branch.get();
    auto* leaf_address = leaf.get();
    check(root->insertChild(0, std::move(branch)) == branch_address && !branch &&
          branch_address->parent() == root.get(), "inserta hijo y actualiza el padre");
    check(root->insertChild(0, std::move(leaf)) == leaf_address && root->child(1) == branch_address &&
          root->child(0) == leaf_address && leaf_address->parent() == root.get(), "desplaza propietarios sin mover páginas");

    Page::PageOwner null;
    rejects<std::invalid_argument>([&] { root->insertChild(0, std::move(null)); }, "rechaza propietario nulo");
    auto spare = std::make_unique<Page>(Role::Leaf);
    auto* spare_address = spare.get();
    rejects<std::out_of_range>([&] { root->insertChild(3, std::move(spare)); }, "rechaza índice de hijo incorrecto");
    check(spare.get() == spare_address && !spare->parent(), "índice inválido preserva propietario");
    rejects<std::logic_error>([&] { leaf_address->insertChild(0, std::move(spare)); }, "una hoja rechaza ser propietaria");
    check(spare.get() == spare_address, "rol incorrecto preserva propietario");
    auto* root_address = root.get();
    rejects<std::invalid_argument>([&] { branch_address->insertChild(0, std::move(root)); }, "rechaza un ciclo de propiedad");
    check(root.get() == root_address && branch_address->parent() == root.get(), "ciclo rechazado preserva árbol y propietario");

    root->insertChild(2, std::make_unique<Page>(Role::Leaf));
    root->insertChild(3, std::make_unique<Page>(Role::Leaf));
    rejects<std::length_error>([&] { root->insertChild(4, std::move(spare)); }, "rechaza exceder los hijos físicos");
    check(spare.get() == spare_address && root->childCount() == 4 && root->child(3)->parent() == root.get(),
          "capacidad agotada preserva hijo y padres");
    rejects<std::out_of_range>([&] { root->extractChild(4); }, "extracción fuera de rango");
    rejects<std::out_of_range>([&] { root->child(4); }, "acceso a hijo fuera de rango");
    auto extracted = root->extractChild(0);
    check(extracted.get() == leaf_address && !extracted->parent() && root->child(0) == branch_address &&
          branch_address->parent() == root.get(), "al extraer se limpia el padre y se desplazan propietarios");
    check(root->insertChild(2, std::move(extracted)) == leaf_address && !extracted &&
          leaf_address->parent() == root.get(), "reinserción conserva la identidad");
}

void neighbors() {
    Page first(Role::Leaf), last(Role::Leaf), internal(Role::Internal);
    {
        Page middle(Role::Leaf);
        first.linkNext(middle);
        middle.linkNext(last);
        check(first.next() == &middle && middle.prev() == &first && middle.next() == &last &&
              last.prev() == &middle, "enlaces recíprocos sin propiedad");
        rejects<std::invalid_argument>([&] { last.linkNext(first); }, "rechaza ciclo de enlaces");
        rejects<std::logic_error>([&] { last.linkNext(internal); }, "rechaza enlazar una interna");
    }
    check(first.next() == &last && last.prev() == &first, "destrucción de hoja reconecta vecinos");
    last.unlinkLeaf();
    check(!first.next() && !last.prev(), "desenlace explícito limpia observadores");
}

struct Instrumented {
    inline static Size alive{};
    inline static std::optional<Size> assignmentsBeforeFailure;
    TX key{};

    explicit Instrumented(TX value = 0) : key(value) { ++alive; }
    Instrumented(const Instrumented& other) : key(other.key) { ++alive; }
    ~Instrumented() { --alive; }

    Instrumented& operator=(const Instrumented& other) {
        if (assignmentsBeforeFailure) {
            if (*assignmentsBeforeFailure == 0) throw std::runtime_error("asignación instrumentada");
            --*assignmentsBeforeFailure;
        }
        key = other.key;
        return *this;
    }
};

void lifetime() {
    using TrackedPage = BPlusPage<Instrumented>;
    {
        TrackedPage root(Role::Internal, 3);
        check(Instrumented::alive == 0, "una interna no construye registros ni separadores inactivos");
        auto leaf = std::make_unique<TrackedPage>(Role::Leaf, 3);
        check(Instrumented::alive == 3, "la hoja reserva exactamente tres nodos del tipo instrumentado");
        auto* address = leaf.get();
        Instrumented value(8);
        leaf->insertRecord(0, value, -2);
        root.insertChild(0, std::move(leaf));
        root.insertSeparator(0, value);
        const auto before = Instrumented::alive;
        Instrumented::assignmentsBeforeFailure = 0;
        rejects<std::runtime_error>([&] { root.insertSeparator(0, value); }, "excepción durante desplazamiento de separador");
        Instrumented::assignmentsBeforeFailure = 1;
        rejects<std::runtime_error>([&] { address->insertRecord(0, value); }, "excepción durante desplazamiento de registro");
        Instrumented::assignmentsBeforeFailure.reset();
        check(root.separatorCount() == 1 && address->recordCount() == 1 &&
              Instrumented::alive == before, "excepciones preservan contadores y liberan el slot temporal");
        const auto removed = root.eraseSeparator(0);
        check(removed.key == 8 && root.separatorCount() == 0, "slot de separador coherente tras excepción");
    }
    check(Instrumented::alive == 0, "libera registros y separadores al destruir la raíz y sus hijos");
}

void traits() {
    using Asc = BPlusAscTraits<TX>;
    using Desc = BPlusDescTraits<TX>;
    using Custom = BPlusTraits<TX, AbsoluteLess>;
    using Base = BaseBPlusTree<Asc>;
    static_assert(std::is_same_v<Asc::value_type, TX>);
    static_assert(std::is_same_v<Asc::Compare, std::less<TX>>);
    static_assert(std::is_same_v<Desc::Compare, std::greater<TX>>);
    static_assert(std::is_same_v<Custom::Compare, AbsoluteLess>);
    static_assert(std::is_same_v<Asc::Node, GeneralNode<TX>>);
    static_assert(std::is_same_v<Asc::Page, Page>);
    static_assert(std::is_same_v<Desc::Page, BPlusPage<TX, std::greater<TX>>>);
    static_assert(std::is_same_v<Asc::ForwardIterator, BPlusIterator<TX, Asc::Compare, Direction::Asc>>);
    static_assert(std::is_same_v<Asc::BackwardIterator, BPlusIterator<TX, Asc::Compare, Direction::Desc>>);
    static_assert(std::is_base_of_v<GeneralContainer<Asc>, Base>);
    static_assert(!std::is_abstract_v<Base>);
    static_assert(!std::is_copy_constructible_v<Page> && !std::is_move_constructible_v<Page>);
    check(Asc::Compare{}(1, 2) && Desc::Compare{}(2, 1) && Custom::Compare{}(-1, 2), "comparadores asociados a Traits");
}

} // namespace

TX main() {
    capacities();
    records();
    separators();
    ownership();
    neighbors();
    lifetime();
    traits();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
