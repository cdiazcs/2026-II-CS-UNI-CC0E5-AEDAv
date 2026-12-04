/** @brief Inserción, borrado, búsqueda, copia e impresión concurrentes en árboles B y B*. @details Comprueba el tamaño, el orden de recorrido y las invariantes al reunir los hilos. @file btree_concurrency_test.cpp @ingroup trees */

#include "../containers/trees/btree.h"
#include "../containers/trees/bstar_tree.h"
#include "../types.h"
#include "../containers/trees/btree_validator.h"
#include <atomic>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr TX Inserters = 8;        /**< Hilos insertores. */
constexpr TX Removers  = 2;        /**< Hilos borradores. */
constexpr TX Searchers = 2;        /**< Hilos buscadores. */
constexpr TX Block     = 1000;     /**< Claves por hilo insertor. */
constexpr TX Preload   = 100000;   /**< Base de las claves precargadas que se borran. */
constexpr TX Copies    = 20;       /**< Copias que realiza el hilo copiador. */

Size g_checks   = 0;   /**< Verificaciones ejecutadas (solo hilo principal). */
Size g_failures = 0;   /**< Verificaciones fallidas (solo hilo principal). */

/** @brief Registra una verificación e informa si falla. */
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::cout << "  [FALLA] " << what << '\n';
    }
}

/** @brief `true` si el recorrido (con `call`, que bloquea) está estrictamente ordenado y tiene `size()` claves. */
template <typename Tree>
bool sortedTraversal(const Tree& tree) {
    std::vector<TX> values;
    tree.call([](const typename Tree::Node& n, std::vector<TX>& out) { out.push_back(n.getValue()); }, values);
    for (Index i = 1; i < values.size(); ++i)
        if (!(values[i - 1] < values[i])) return false;
    return values.size() == tree.size();
}

/** @brief Ejecuta el escenario concurrente completo sobre un tipo de árbol. @tparam Tree `BTree<...>` o `BStarTree<...>`. @param name Nombre a mostrar en los mensajes. */
template <typename Tree>
void runConcurrency(const std::string& name) {
    std::cout << "== Concurrencia " << name << " ==\n";
    const std::string tag = name + ": ";
    Tree tree(5);
    for (TX v = 1; v <= Removers * Block; ++v) tree.insert(Preload + v, v);

    std::atomic<bool> go{false};
    std::atomic<Size> insertFailures{0}, removeFailures{0}, badCopies{0}, found{0};
    std::vector<std::thread> workers;

    auto waitStart = [&] { while (!go.load()) std::this_thread::yield(); };

    for (TX t = 0; t < Inserters; ++t)
        workers.emplace_back([&, t] {
            waitStart();
            for (TX v = 1 + t * Block; v <= (t + 1) * Block; ++v)
                if (!tree.insert(v, v)) ++insertFailures;
        });

    for (TX t = 0; t < Removers; ++t)
        workers.emplace_back([&, t] {
            waitStart();
            for (TX v = 1 + t * Block; v <= (t + 1) * Block; ++v)
                if (!tree.remove(Preload + v)) ++removeFailures;
        });

    for (TX t = 0; t < Searchers; ++t)
        workers.emplace_back([&, t] {
            waitStart();
            for (TX round = 0; round < 3; ++round)
                for (TX v = 1 + t; v <= Inserters * Block; v += Searchers)
                    if (tree.find(v) || tree.find(Preload + v)) ++found;
        });

    workers.emplace_back([&] {
        waitStart();
        for (TX i = 0; i < Copies; ++i) {
            Tree snapshot(tree);   // copia bajo scoped_lock: instantánea consistente
            if (!validateBTree(snapshot).empty() || !sortedTraversal(snapshot)) ++badCopies;
            std::ostringstream os;
            os << tree;            // Printable bloquea durante todo el recorrido
            if (os.str().empty() || os.str().front() != '[' || os.str().back() != ']') ++badCopies;
        }
    });

    go = true;
    for (std::thread& w : workers) w.join();

    const Size expected = Size{8000};
    check(insertFailures.load() == Size{} && removeFailures.load() == Size{}, tag + "todas las inserciones y borrados tuvieron exito");
    check(badCopies.load() == Size{}, tag + "cada copia concurrente es un arbol valido y la impresion es completa");
    check(found.load() > Size{}, tag + "los buscadores encontraron claves durante la ejecucion");
    check(tree.size() == expected, tag + "size() exacto tras la concurrencia (8000)");
    check(sortedTraversal(tree), tag + "recorrido final ordenado con size() claves");
    std::string error = validateBTree(tree);
    check(error.empty(), tag + "BTreeValidator sobre el arbol final" + (error.empty() ? "" : " -> " + error));
    bool allPresent = true, noneLeft = true;
    for (TX v = 1; v <= Inserters * Block; ++v) allPresent = allPresent && tree.find(v);
    for (TX v = 1; v <= Removers * Block; ++v)  noneLeft   = noneLeft && !tree.find(Preload + v);
    check(allPresent && noneLeft, tag + "estan todas las insertadas y ninguna de las borradas");
}

// Un hilo lee getRoot, begin y rbegin mientras otro inserta y borra; revisa cada lectura bajo el mutex.
template <typename Tree>
void runReaders(const std::string& name) {
    std::cout << "== Lectores " << name << " ==\n";
    const std::string tag = name + " lectores: ";
    constexpr TX Fixed = 500;     // Claves que nunca se borran.
    constexpr TX Extra = 1000;    // Última clave que el escritor inserta y borra.
    constexpr TX Rounds = 20;     // Vueltas de inserción y borrado del escritor.
    Tree tree(4);
    for (TX v = 1; v <= Fixed; ++v) tree.insert(v, v);

    std::atomic<bool> go{false}, done{false};
    std::atomic<Size> reads{0}, badReads{0}, writeFailures{0};

    std::thread writer([&] {
        while (!go.load()) std::this_thread::yield();
        for (TX round = 0; round < Rounds; ++round) {
            for (TX v = Fixed + 1; v <= Extra; ++v) if (!tree.insert(v, v)) ++writeFailures;
            for (TX v = Fixed + 1; v <= Extra; ++v) if (!tree.remove(v)) ++writeFailures;
        }
        done = true;
    });

    std::thread reader([&] {
        while (!go.load()) std::this_thread::yield();
        do {
            // Llamadas sueltas: deben poder convivir con el escritor sin carreras.
            const bool hasRoot = tree.getRoot() != nullptr;
            const bool hasFirst = tree.begin() != tree.end();
            const bool hasLast = tree.rbegin() != tree.rend();
            if (!hasRoot || !hasFirst || !hasLast) ++badReads;

            // Para usar lo devuelto se mantiene el mutex durante todo el recorrido.
            std::lock_guard lock(tree.mutex());
            Size count{};
            TX previous{};
            bool ordered = true;
            for (auto it = tree.begin(); it != tree.end(); ++it, ++count) {
                if (count != Size{} && !(previous < (*it).getValue())) ordered = false;
                previous = (*it).getValue();
            }
            auto last = tree.rbegin();
            const bool ends = tree.getRoot() != nullptr && (*tree.begin()).getValue() == 1 &&
                              last != tree.rend() && (*last).getValue() == previous &&
                              previous >= Fixed && previous <= Extra;
            if (!ordered || !ends || count != tree.size()) ++badReads;
            ++reads;
        } while (!done.load());
    });

    go = true;
    writer.join();
    reader.join();

    check(writeFailures.load() == Size{}, tag + "el escritor inserto y borro todas sus claves");
    check(reads.load() > Size{}, tag + "el lector hizo al menos una lectura");
    check(badReads.load() == Size{}, tag + "cada lectura vio un arbol ordenado con raiz, inicio y fin coherentes");
    check(tree.size() == Size{Fixed}, tag + "solo quedan las claves fijas");
    std::string error = validateBTree(tree);
    check(error.empty(), tag + "BTreeValidator sobre el arbol final" + (error.empty() ? "" : " -> " + error));
}

} // namespace

TX main() {
    runConcurrency<BTree<BTreeAscTraits<TX>>>("BTree");
    runConcurrency<BStarTree<BTreeAscTraits<TX>>>("BStarTree");
    runReaders<BTree<BTreeAscTraits<TX>>>("BTree");
    runReaders<BStarTree<BTreeAscTraits<TX>>>("BStarTree");
    std::cout << "Verificaciones: " << g_checks << ", fallas: " << g_failures << '\n';
    if (g_failures == 0) return 0;
    return 1;
}
