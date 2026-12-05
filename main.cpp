/** @brief Punto de entrada: ejecuta las demos por defecto o las elegidas con banderas (`--help` las lista). @file main.cpp @ingroup demos */

#include "demos.h"
#include "demos/studio/studio.h"
#include <iostream>
#include <string_view>

using namespace std;

namespace {

/** @brief Demo registrada: bandera de línea de comandos, nombre, función y si corre sin argumentos. */
struct DemoEntry {
    string_view flag;
    string_view name;
    bool (*run)();
    bool byDefault;
    bool available = true;
};

#ifdef AEDAV_WITH_VTK
constexpr bool HasVTK = true;
#else
constexpr bool HasVTK = false;
#endif

/** @brief Adapta una demo sin resultado (void) al patrón bool: true si terminó sin excepción. */
template <void (*Demo)()>
bool Completed() {
    Demo();
    return true;
}

/** @brief Registro único de demos; las marcadas por defecto conservan el orden histórico de make run. */
constexpr DemoEntry Demos[] = {
    {"--vector", "DemoVector", Completed<DemoVector>, true},
    {"--race", "DemoRaceCondition", Completed<DemoRaceCondition>, true},
    {"--list", "DemoLinkedList", Completed<DemoLinkedList>, true},
    {"--heap", "DemoHeap", Completed<DemoHeap>, true},
    {"--binary-tree", "DemoBinaryTree", Completed<DemoBinaryTree>, true},
    {"--hash", "DemoHashTable", Completed<DemoHashTable>, true},
    {"--merkle", "DemoMerkleTree", Completed<DemoMerkleTree>, true},
    {"--gotoxy", "DemoGotoxy", Completed<DemoGotoxy>, true},
    {"--btree", "DemoBTree", Completed<DemoBTree>, true},
    {"--bstar", "DemoBStarTree", Completed<DemoBStarTree>, true},
    {"--btree-comparison", "DemoBTreeComparison", Completed<DemoBTreeComparison>, true},
    {"--btree-concurrency", "DemoBTreeConcurrency", Completed<DemoBTreeConcurrency>, true},
    {"--rtree", "DemoRTree", DemoRTree, false},
    {"--bplus", "DemoBPlusTree", DemoBPlusTree, false},
    {"--bplus-persistence", "DemoBPlusPersistence", DemoBPlusPersistence, false},
    {"--bplus-concurrency", "DemoBPlusConcurrency", DemoBPlusConcurrency, false},
    {"--graph", "DemoGraph", DemoGraph, false},
    {"--graph-persistence", "DemoGraphPersistence", DemoGraphPersistence, false},
    {"--graph-concurrency", "DemoGraphConcurrency", DemoGraphConcurrency, false},
    {"--astar", "DemoAStar", DemoAStar, false},
    {"--vtk-graph", "DemoVTKGraph", DemoVTKGraph, false, HasVTK},
    {"--vtk-rtree", "DemoVTKRTree", DemoVTKRTree, false, HasVTK},
};

/** @brief Lista las banderas; --demos corre las no predeterminadas y --all todas. */
void Usage(ostream& out) {
    out << "Uso: ./main [bandera...]   (sin banderas: demos por defecto)\n"
        << "  --demos  demos adicionales (make demos)\n  --all    todas las demos\n"
        << "  --studio [bplus|containers|graph|astar|rtree]\n";
    for (const auto& demo : Demos)
        out << "  " << demo.flag << string(22 - demo.flag.size(), ' ') << demo.name
            << (demo.byDefault ? "  [por defecto]" : "")
            << (!demo.available ? "  [requiere VTK]" : "") << '\n';
}

/** @brief Ejecuta una demo, atrapa excepciones e imprime su resultado en una línea. */
bool Run(const DemoEntry& demo) {
    bool ok = false;
    try {
        ok = demo.run();
    } catch (const exception& error) {
        cout << "  excepción: " << error.what() << '\n';
    }
    cout << (ok ? "\033[92m" : "\033[91m") << "[" << (ok ? "OK" : "FALLO") << "] " << demo.name << " (" << demo.flag
         << ")\033[0m\n";
    return ok;
}

} // namespace

/** @brief Ejecuta las demos seleccionadas e informa las omisiones por falta de VTK. */
TX main(TX argc, Char** argv) {
    bool ok = true;
    bool requestedUnavailable = false;
    Size ran{};
    Size skipped{};
    const auto select = [&](auto&& wanted, bool explicitFlag = false) {
        for (const auto& demo : Demos) {
            if (!wanted(demo)) continue;
            if (!demo.available) {
                cout << "[OMITIDA] " << demo.name << " (" << demo.flag
                     << "): requiere VTK. Compile con make vtk.\n";
                ++skipped;
                requestedUnavailable = requestedUnavailable || explicitFlag;
                continue;
            }
            ok = Run(demo) && ok;
            ++ran;
        }
    };
    if (argc == 1) {
        select([](const DemoEntry& demo) { return demo.byDefault; });
    }
    for (TX i = 1; i < argc; ++i) {
        const string_view flag = argv[i];
        if (flag == "--help") { Usage(cout); return 0; }
        if (flag == "--studio") {
            string_view module;
            if (i + 1 < argc && !string_view(argv[i + 1]).starts_with("--")) module = argv[++i];
            const TX result = aedav::studio::run(module);
            if (result != 0) return result;
            continue;
        }
        const Size before = ran + skipped;
        if (flag == "--all") select([](const DemoEntry&) { return true; });
        else if (flag == "--demos") select([](const DemoEntry& demo) { return !demo.byDefault; });
        else select([&](const DemoEntry& demo) { return demo.flag == flag; }, true);
        if (ran + skipped == before) {
            cerr << "Bandera desconocida: " << flag << "\n";
            Usage(cerr);
            return 2;
        }
    }
    if (ran || skipped) {
        cout << "Demos ejecutadas: " << ran << ", omitidas: " << skipped << ", resultado: "
             << (!ok ? "FALLO" : skipped ? (ran ? "OK con omisiones" : "OMITIDO") : "OK") << '\n';
    }
    // Una solicitud directa sin VTK devuelve el código de omisión.
    if (!ok) return 1;
    return requestedUnavailable ? 77 : 0;
}
