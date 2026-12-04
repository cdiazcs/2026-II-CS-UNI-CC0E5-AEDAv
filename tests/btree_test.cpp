/** @brief Suite de `btree_suite.h` para el árbol B clásico (`BTree`), órdenes 3..16. @file btree_test.cpp @ingroup trees */

#include "btree_suite.h"

namespace {

// Indica si dos árboles tienen los mismos pares (valor, ref) en el mismo orden.
template <typename A, typename B>
bool samePairs(const A& a, const B& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
        [](const auto& x, const auto& y) { return x.getValue() == y.getValue() && x.getRef() == y.getRef(); });
}

// Asigna árboles con distinto orden, del mismo tipo y entre BTree y BStarTree, y revisa que queden válidos.
void runOrderAssignment() {
    using Traits = BTreeAscTraits<TX>;
    using Tree = BTree<Traits>;
    using Star = BStarTree<Traits>;
    const std::string tag = "BTree asignacion entre ordenes: ";

    // Mismo tipo: el destino adopta el orden y la forma del origen.
    const Size pairs[][2]{{3, 16}, {16, 3}, {5, 7}, {7, 4}};
    for (const auto& pair : pairs) {
        const std::string where = tag + "orden " + std::to_string(pair[0]) + " -> " + std::to_string(pair[1]) + ": ";
        Tree source(pair[0]);
        for (TX v : shuffled(300, 11)) source.insert(v, v * 2);
        Tree target(pair[1]);
        for (TX v = 1000; v < 1100; ++v) target.insert(v, v);
        target = source;
        check(target.order() == pair[0] && target.size() == source.size() && target.height() == source.height(),
              where + "copia orden, tamano y altura");
        check(samePairs(target, source) && !target.find(1000), where + "mismos pares y sin restos del destino");
        checkValid(target, where + "destino valido tras asignar");
        for (TX v = 301; v <= 600; ++v) target.insert(v, v);
        for (TX v = 1; v <= 200; ++v) target.remove(v);
        checkValid(target, where + "destino valido tras insertar y borrar");
        check(source.size() == Size{300} && source.find(1) && !source.find(301), where + "el origen no cambia");
        checkValid(source, where + "origen valido");

        Tree moved(pair[1]);
        moved.insert(-1, 0);
        moved = std::move(target);
        check(moved.order() == pair[0] && target.size() == Size{} && !moved.find(-1), where + "la asignacion por movimiento adopta el orden");
        checkValid(moved, where + "destino del movimiento valido");
    }

    // Tipos distintos: el destino conserva su orden y sus reglas, y recibe las claves del origen.
    Tree small(3);
    for (TX v : shuffled(300, 17)) small.insert(v, v);
    Star star(6);
    star.insert(-7, 0);
    Tree& starAsBase = star;
    starAsBase = small;
    check(star.order() == Size{6} && star.size() == small.size() && samePairs(star, small) && !star.find(-7),
          tag + "BStarTree(6) = BTree(3) conserva orden 6 y copia las claves");
    checkValid(star, tag + "BStarTree valido tras recibir un BTree");
    for (TX v = 301; v <= 700; ++v) star.insert(v, v);
    for (TX v = 1; v <= 250; ++v) star.remove(v);
    checkValid(star, tag + "BStarTree valido tras insertar y borrar");

    Star wide(9);
    for (TX v : shuffled(400, 23)) wide.insert(v, v + 1);
    Tree narrow(3);
    narrow.insert(-3, 0);
    narrow = wide;
    check(narrow.order() == Size{3} && narrow.size() == wide.size() && samePairs(narrow, wide),
          tag + "BTree(3) = BStarTree(9) conserva orden 3 y copia las claves");
    checkValid(narrow, tag + "BTree valido tras recibir un BStarTree");
    checkValid(wide, tag + "el BStarTree de origen sigue valido");

    Star target(5);
    Tree& targetAsBase = target;
    targetAsBase = std::move(narrow);
    check(target.order() == Size{5} && target.size() == Size{400} && narrow.size() == Size{} && narrow.getRoot() == nullptr,
          tag + "movimiento entre tipos: destino con las claves y origen vacio");
    checkValid(target, tag + "BStarTree valido tras recibir un BTree por movimiento");
    check(narrow.insert(1, 1) && narrow.size() == Size{1}, tag + "el origen movido se puede reutilizar");
    checkValid(narrow, tag + "origen movido valido");
    std::cout << "== BTree asignacion entre ordenes lista ==\n";
}

} // namespace

TX main() {
    runOrderAssignment();
    return runSuite<BTree>("BTree", {3, 4, 5, 6, 7, 16});
}
