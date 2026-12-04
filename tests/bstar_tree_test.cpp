/** @brief Pruebas específicas del árbol B*: orden mínimo, división de raíz 1→3, división 3→4, absorción de la raíz, polimorfismo a través de `BTree<Traits>&` y medición de ocupación frente al árbol B clásico. @details Las pruebas masivas, de ciclo de vida, de mixins y de concurrencia del B* están en `btree_test.cpp`, `btree_mixins_test.cpp` y `btree_concurrency_test.cpp` (parametrizadas por tipo de árbol). Retorna 0 si todo pasa; 1 en caso contrario. @file bstar_tree_test.cpp @ingroup trees */

#include "../containers/trees/btree.h"
#include "../containers/trees/bstar_tree.h"
#include "../types.h"
#include "../containers/trees/btree_validator.h"
#include "../utilities/btree_metrics.h"
#include <algorithm>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

Size g_checks   = 0;   /**< Verificaciones ejecutadas. */
Size g_failures = 0;   /**< Verificaciones fallidas. */

/** @brief Registra una verificación e informa si falla. */
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::cout << "  [FALLA] " << what << '\n';
    }
}

/** @brief Valida invariantes (vía la interfaz que reciba: tipo concreto o `BTree<Traits>&`). */
template <typename Tree>
bool checkValid(const Tree& tree, const std::string& what) {
    std::string error = validateBTree(tree);
    check(error.empty(), what + (error.empty() ? "" : " -> " + error));
    return error.empty();
}

/** @brief Claves 1..n barajadas con semilla fija. */
std::vector<TX> shuffled(TX n, std::mt19937::result_type seed) {
    std::vector<TX> values(n);
    std::iota(values.begin(), values.end(), TX{1});
    std::mt19937 rng(seed);
    std::shuffle(values.begin(), values.end(), rng);
    return values;
}

/** @brief Aplica la misma secuencia a cualquier árbol a través de la interfaz base `BTree<Traits>&`. @return `true` si todas las inserciones y borrados tuvieron éxito y el árbol quedó válido tras cada operación. */
template <typename Traits>
bool feedThroughBase(BTree<Traits>& tree, const std::vector<TX>& inserts, const std::vector<TX>& removals) {
    bool ok = true;
    for (TX v : inserts)  ok = tree.insert(v, v) && validateBTree(tree).empty() && ok;
    for (TX v : removals) ok = tree.remove(v) && validateBTree(tree).empty() && ok;
    return ok;
}

/** @brief Orden mínimo, fórmulas de capacidad/mínimo y división de raíz 1→3 / absorción. */
template <typename Traits>
void runStructure(const std::string& name) {
    using Star = BStarTree<Traits>;
    const std::string tag = name + " estructura B*: ";

    bool thrown = false;
    try { Star bad(3); } catch (const std::invalid_argument&) { thrown = true; }
    check(thrown, tag + "orden 3 lanza invalid_argument (minimo 4)");
    thrown = false;
    try { Star ok(4); } catch (const std::invalid_argument&) { thrown = true; }
    check(!thrown, tag + "orden 4 es valido");

    for (Size m : std::vector<Size>{4, 5, 7, 10, 20}) {
        Star tree(m);
        tree.insert(1, 1);
        check(tree.capacityFor(true) == 2 * m - 1 && tree.capacityFor(false) == m - 1,
              tag + "capacidades R = 2m-1 y C = m-1 para m=" + std::to_string(m));
        // Página no raíz ficticia para consultar el mínimo: hija de una raíz temporal.
        typename Star::Page root(1);
        root.insertChild(0, std::make_unique<typename Star::Page>(m - 1));
        check(tree.minKeysFor(*root.child(0)) == 2 * (m - 1) / 3 && tree.minKeysFor(root) == Size{1},
              tag + "minimo L = 2(m-1)/3 para m=" + std::to_string(m));
    }

    // Raíz hoja hasta R = 7 claves (m = 4); la octava inserción la divide en 3 páginas con 2 separadores.
    Star tree(4);
    for (TX v = 1; v <= 7; ++v) tree.insert(v, v);
    check(tree.height() == Size{1} && tree.getRoot()->keyCount() == Size{7}, tag + "la raiz hoja admite R = 7 claves");
    tree.insert(8, 8);
    check(tree.height() == Size{2} && tree.getRoot()->keyCount() == Size{2} && tree.getRoot()->childCount() == Size{3},
          tag + "SplitRoot 1->3: raiz con 2 claves y 3 hijos");
    checkValid(tree, tag + "invariantes tras SplitRoot");

    // Crecer y luego borrar todo: la altura debe volver a bajar por absorción de la raíz.
    for (TX v : shuffled(400, 3)) tree.insert(v + 8, v);
    Size grown = tree.height();
    check(grown >= Size{3}, tag + "el arbol crece a 3+ niveles");
    Size previous = grown;
    bool monotone = true, valid = true;
    for (TX v : shuffled(408, 4)) {
        tree.remove(v);
        valid    = valid && validateBTree(tree).empty();
        monotone = monotone && tree.height() <= previous;
        previous = tree.height();
    }
    check(valid, tag + "invariantes tras cada borrado (absorciones incluidas)");
    check(monotone && tree.size() == Size{} && tree.height() == Size{}, tag + "la altura baja hasta 0 al vaciar");
}

/** @brief División 3→4: la página que desborda y sus dos hermanos están llenos (m = 4, C = 3). @details Tras {10..80} la raíz se divide 1→3; 15, 45 y 75 llenan las tres hojas. Insertar 5 desborda una hoja extrema sin hermano con espacio: 3C = 9 claves se reparten en 4 hojas. */
template <typename Traits>
void runSplit34(const std::string& name) {
    using Star = BStarTree<Traits>;
    const std::string tag = name + " division 3->4: ";

    Star tree(4);
    Ref ref = 1;
    for (TX v : std::vector<TX>{10, 20, 30, 40, 50, 60, 70, 80, 15, 45, 75}) tree.insert(v, ref++);
    const auto* root = tree.getRoot();
    bool full = root->childCount() == Size{3};
    for (Index i{}; full && i < root->childCount(); ++i)
        full = root->child(i)->keyCount() == tree.capacityFor(false);
    check(full, tag + "antes: raiz con 3 hojas llenas (C = 3)");
    Size kidsBefore = root->childCount();

    check(tree.insert(5, ref), tag + "insert(5) exitoso");
    checkValid(tree, tag + "invariantes tras la division 3->4");
    root = tree.getRoot();
    check(tree.height() == Size{2} && root->childCount() == kidsBefore + 1,
          tag + "el padre gana exactamente un hijo (3 -> 4)");
    bool aboveMin = true;
    for (Index i{}; i < root->childCount(); ++i)
        aboveMin = aboveMin && root->child(i)->keyCount() >= tree.minKeysFor(*root->child(i));
    check(aboveMin, tag + "cada pagina no raiz con al menos min_keys() claves");
    check(tree.size() == Size{12}, tag + "size() = 12");
}

// Árbol B* que observa cada desborde y cuenta los repartos 3→4 y las divisiones 2→3 que reconoce por las páginas nuevas.
template <typename Traits>
class OverflowProbe : public BStarTree<Traits> {
public:
    using Base = BStarTree<Traits>;
    using typename Base::Page;
    using typename Base::PagePtr;
    using Keys = std::vector<std::vector<typename Page::value_type>>;

    Size splits34 = 0;     // Desbordes con al menos 3 hijos que dejaron 4 páginas nuevas: reparto 3→4 seguro.
    Size splits23 = 0;     // Desbordes con 2 hijos que dejaron 3 páginas nuevas: división 2→3.
    Size lastNew  = 0;     // Páginas nuevas que dejó el último desborde.

    // Crea el árbol observado con el orden indicado.
    explicit OverflowProbe(Size order) : Base(order) {}

    // Expone el cálculo de la ventana de 3 hermanos para probarlo directamente.
    static Index window(Index pos, Size kids) { return Base::window_of_three(pos, kids); }

    // Copia las claves de cada hijo de una página.
    static Keys childKeys(const Page& parent) {
        Keys out;
        for (Index i{}; i < parent.childCount(); ++i) {
            out.emplace_back();
            for (Index k{}; k < parent.child(i)->keyCount(); ++k) out.back().push_back(parent.child(i)->key(k).getValue());
        }
        return out;
    }

protected:
    // Compara los hijos del padre antes y después del desborde para clasificar cómo se resolvió.
    void handle_overflow(PagePtr page) override {
        PagePtr parent = page->parent();
        const bool rootSplit = parent->keyCount() == 0 && parent->childCount() == 1;
        const Keys before = childKeys(*parent);
        Base::handle_overflow(page);
        const Keys after = childKeys(*parent);
        lastNew = 0;
        for (const auto& keys : after)
            if (std::find(before.begin(), before.end(), keys) == before.end()) ++lastNew;
        if (rootSplit || after.size() != before.size() + 1) return;
        if (before.size() >= Size{3} && lastNew == Size{4}) ++splits34;
        if (before.size() == Size{2} && lastNew == Size{3}) ++splits23;
    }
};

// Llena cada hoja hija de la raíz hasta su capacidad C con claves entre su primera y su última clave.
template <typename Tree>
void fillLeaves(Tree& tree) {
    for (Index i{}; i < tree.getRoot()->childCount(); ++i) {
        while (tree.getRoot()->child(i)->keyCount() < tree.capacityFor(false)) {
            const auto* leaf = tree.getRoot()->child(i);
            const TX first = leaf->key(0).getValue();
            const TX last = leaf->key(leaf->keyCount() - 1).getValue();
            TX v = std::min(first, last) + 1;
            while (tree.find(v)) ++v;
            tree.insert(v, v);
        }
    }
}

// Reparto 3→4 con m = 5 (C = 4, L = 2): una hoja llena desborda con sus dos hermanos llenos en cada posición.
template <typename Traits>
void runWindow34(const std::string& name) {
    using Probe = OverflowProbe<Traits>;
    const std::string tag = name + " reparto 3->4: ";
    check(Probe::window(0, 3) == Index{0} && Probe::window(1, 3) == Index{0} && Probe::window(2, 3) == Index{0} &&
          Probe::window(0, 6) == Index{0} && Probe::window(3, 6) == Index{2} && Probe::window(5, 6) == Index{3},
          tag + "la ventana de 3 hermanos contiene a la pagina y no se sale del padre");

    for (Index target{}; target < Index{3}; ++target) {
        const std::string where = tag + "desborde en la hoja " + std::to_string(target) + ": ";
        Probe tree(5);
        for (TX v = 10; v <= 100; v += 10) tree.insert(v, v);
        fillLeaves(tree);
        const auto* root = tree.getRoot();
        bool full = tree.height() == Size{2} && root->childCount() == Size{3};
        for (Index i{}; full && i < root->childCount(); ++i) full = root->child(i)->keyCount() == tree.capacityFor(false);
        check(full, where + "antes: raiz con 3 hojas llenas (C = 4)");
        const auto before = Probe::childKeys(*root);
        const Size sizeBefore = tree.size();
        const Size countBefore = tree.splits34;

        const auto* leaf = root->child(target);
        TX v = std::min(leaf->key(0).getValue(), leaf->key(1).getValue()) + 1;
        while (tree.find(v)) ++v;
        check(tree.insert(v, v), where + "insercion que desborda");
        checkValid(tree, where + "validateBTree sin errores tras el reparto");
        root = tree.getRoot();
        const Size least = 2 * (tree.order() - 1) / 3;
        bool aboveL = true;
        for (Index i{}; i < root->childCount(); ++i) aboveL = aboveL && root->child(i)->keyCount() >= least;
        check(tree.height() == Size{2} && root->childCount() == Size{4}, where + "4 paginas en el nivel de las hojas");
        check(aboveL && least == Size{2}, where + "cada hoja con al menos L = 2 claves");
        check(root->childCount() == Size{4} && tree.splits34 == countBefore + 1,
              where + "el contador de repartos 3->4 aumenta en 1 con un desborde entre 3 hijos");
        check(tree.splits34 == Size{1} && tree.splits23 == Size{} && tree.lastNew == Size{4},
              where + "se reparten las 3 hojas en 4 paginas nuevas (no es una division 2->3)");
        const auto after = Probe::childKeys(*root);
        bool noneKept = true;
        for (const auto& keys : before) noneKept = noneKept && std::find(after.begin(), after.end(), keys) == after.end();
        check(noneKept, where + "tambien cambia la hoja que no es vecina de la que desborda");
        check(tree.size() == sizeBefore + 1, where + "size() aumenta en 1");
    }
}

// Inserción masiva: miles de claves barajadas pasan varias veces por el reparto 3→4 y el árbol sigue válido.
template <typename Traits>
void runMassive34(const std::string& name) {
    using Probe = OverflowProbe<Traits>;
    for (Size order : std::vector<Size>{5, 7, 10}) {
        const std::string tag = name + " insercion masiva 3->4 (orden " + std::to_string(order) + "): ";
        Probe tree(order);
        bool valid = true;
        Size inserted{};
        for (TX v : shuffled(6000, 31)) {
            valid = tree.insert(v, v) && valid;
            if (++inserted % 500 == 0) valid = validateBTree(tree).empty() && valid;
        }
        check(valid && checkValid(tree, tag + "arbol final"), tag + "valido durante y despues de las inserciones");
        check(tree.size() == Size{6000}, tag + "size() = 6000");
        check(tree.splits34 > Size{1}, tag + "el reparto 3->4 ocurre varias veces (" + std::to_string(tree.splits34) + ")");
        BTreeShape shape = btree_shape(tree, tree);
        check(shape.belowMin == Size{}, tag + "ninguna pagina no raiz bajo L");
        std::cout << "  " << tag << tree.splits34 << " repartos 3->4, " << tree.splits23 << " divisiones 2->3\n";
    }
}

/** @brief Polimorfismo: misma secuencia vía `BTree<Traits>&` sobre un `BTree` y un `BStarTree`. */
template <typename Traits>
void runPolymorphism(const std::string& name) {
    using Classic = BTree<Traits>;
    using Star    = BStarTree<Traits>;
    const std::string tag = name + " polimorfismo: ";
    const Size order = 7;

    Classic classic(order);
    Star    star(order);
    std::vector<BTree<Traits>*> trees{&classic, &star};   // ambos a través de la interfaz base

    const std::vector<TX> inserts  = shuffled(1500, 11);
    std::vector<TX>       removals = shuffled(1500, 12);
    removals.resize(500);
    bool fed = true;
    for (BTree<Traits>* tree : trees) fed = feedThroughBase(*tree, inserts, removals) && fed;
    check(fed, tag + "misma secuencia valida tras cada operacion en ambos (via BTree&)");

    BTree<Traits>& asBase = star;
    check(asBase.capacityFor(true) == 2 * order - 1 && classic.capacityFor(true) == order - 1,
          tag + "capacityFor despacha al gancho de cada tipo");
    check(classic.size() == star.size() && std::equal(classic.begin(), classic.end(), star.begin(), star.end(),
          [](const auto& a, const auto& b) { return a.getValue() == b.getValue() && a.getRef() == b.getRef(); }),
          tag + "mismo contenido y recorrido");

    BTreeShape classicShape = btree_shape(classic, star);   // mínimo de referencia: el 2/3 del B*
    BTreeShape starShape    = btree_shape(star, star);
    check(starShape.belowMin == Size{}, tag + "el B* no deja paginas no raiz bajo 2/3");
    check(classicShape.belowMin > Size{}, tag + "el clasico si tiene paginas no raiz bajo 2/3");
    check(starShape.pages < classicShape.pages, tag + "el B* usa menos paginas");

    // Destrucción polimórfica a través de la base.
    std::unique_ptr<BTree<Traits>> owned = std::make_unique<Star>(5);
    for (TX v = 1; v <= 200; ++v) owned->insert(v, v);
    check(owned->capacityFor(true) == Size{9} && checkValid(*owned, tag + "B* via unique_ptr<BTree> valido"),
          tag + "B* administrado por unique_ptr<BTree>");
    owned.reset();
}

/** @brief Medición: 10 000 claves aleatorias; altura, páginas y ocupación no raíz tras insertar. */
template <typename Traits>
void runMeasurement(const std::string& name) {
    using Classic = BTree<Traits>;
    using Star    = BStarTree<Traits>;
    const std::vector<TX> keys = shuffled(10000, 2026);

    std::cout << "\n  Medicion " << name << " (10 000 claves aleatorias, semilla 2026, tras insertar)\n";
    std::cout << "  " << std::left << std::setw(7) << "Orden" << std::setw(11) << "Arbol"
              << std::right << std::setw(7) << "Altura" << std::setw(9) << "Paginas" << std::setw(20) << "Ocupacion no raiz" << '\n';
    for (Size order : std::vector<Size>{7, 10, 20}) {
        Classic classic(order);
        Star    star(order);
        for (TX v : keys) { classic.insert(v, v); star.insert(v, v); }
        BTreeShape  c  = btree_shape(classic, classic);
        BTreeShape  s  = btree_shape(star, star);
        Size   oc = btree_occupancy_tenths(c, classic.capacityFor(false));
        Size   os = btree_occupancy_tenths(s, star.capacityFor(false));
        auto row = [&](const std::string& kind, const BTreeShape& shape, Size tenths) {
            std::cout << "  " << std::left << std::setw(7) << order << std::setw(11) << kind << std::right
                      << std::setw(7) << shape.height << std::setw(9) << shape.pages << std::setw(20) << btree_percent(tenths) << '\n';
        };
        row("BTree", c, oc);
        row("BStarTree", s, os);
        check(checkValid(classic, name + " medicion BTree") && checkValid(star, name + " medicion BStarTree"),
              name + " medicion: ambos arboles validos (orden " + std::to_string(order) + ")");
        check(os > oc, name + " medicion: B* con mayor ocupacion que B (orden " + std::to_string(order) + ")");
        check(os >= Size{800}, name + " medicion: B* con ocupacion >= 80% (orden " + std::to_string(order) + ")");
        check(s.pages < c.pages, name + " medicion: B* con menos paginas (orden " + std::to_string(order) + ")");
    }
}

} // namespace

TX main() {
    runStructure<BTreeAscTraits<TX>>("Asc");
    runStructure<BTreeDescTraits<TX>>("Desc");
    runSplit34<BTreeAscTraits<TX>>("Asc");
    runSplit34<BTreeDescTraits<TX>>("Desc");
    runWindow34<BTreeAscTraits<TX>>("Asc");
    runWindow34<BTreeDescTraits<TX>>("Desc");
    runMassive34<BTreeAscTraits<TX>>("Asc");
    runMassive34<BTreeDescTraits<TX>>("Desc");
    runPolymorphism<BTreeAscTraits<TX>>("Asc");
    runPolymorphism<BTreeDescTraits<TX>>("Desc");
    runMeasurement<BTreeAscTraits<TX>>("Asc");
    runMeasurement<BTreeDescTraits<TX>>("Desc");
    std::cout << "\nVerificaciones: " << g_checks << ", fallas: " << g_failures << '\n';
    if (g_failures == 0) return 0;
    return 1;
}
