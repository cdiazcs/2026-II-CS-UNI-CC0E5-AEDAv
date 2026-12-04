#include "../utilities/persistence/bplus_tree_persistence.h"
#include "../utilities/layouts/bplus_tree_layout.h"
#include <atomic>
#include <barrier>
#include <iostream>
#include <thread>

namespace {
using Tree = BPlusTree<BPlusAscTraits<TX>>;
namespace fs = std::filesystem;
Size checks{}, failures{};

void check(bool passed, std::string_view label) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

// La barrera incluye al lanzador. Si crear un hilo falla, libera a los ya iniciados.
void run_workers(TX count, auto action) {
    std::barrier start{count + 1};
    bool launchedAll{};
    auto threads = std::make_unique<std::jthread[]>(count);
    TX launched{};
    try {
        for (; launched < count; ++launched)
            threads[launched] = std::jthread([&, id = launched] {
                start.arrive_and_wait();
                if (launchedAll) action(id);
            });
    } catch (...) {
        for (TX missing = launched; missing < count; ++missing) start.arrive_and_drop();
        start.arrive_and_drop();
        throw;
    }
    launchedAll = true;
    start.arrive_and_wait();
}

bool ordered_records(const auto& records) {
    std::optional<TX> previous;
    for (const auto& node : records) {
        if ((previous && *previous >= node.value()) || node.getRef() != -TXX{node.value()}) return false;
        previous = node.value();
    }
    return true;
}

void writes(TX workers, TX total) {
    Tree tree(5);
    std::atomic<Size> inserted{}, removed{}, nonexistent{};
    run_workers(workers, [&](TX id) {
        for (TX key = id; key < total; key += workers)
            inserted += tree.insert(key, -TXX{key});
    });
    const auto saved = tree.snapshot();
    check(std::cmp_equal(inserted.load(), total) && std::cmp_equal(tree.size(), total), "todas las inserciones disjuntas");
    check(std::cmp_equal(saved.size(), total) && ordered_records(saved), "registros y referencias disjuntos");
    check(validateBPlusTree(tree).empty() && tree.height() > 1, "árbol multinivel válido");
    run_workers(workers, [&](TX id) {
        for (TX key = id; key < total; key += workers)
            removed += tree.remove(key);
        nonexistent += tree.remove(-1);
    });
    check(std::cmp_equal(removed.load(), total) && nonexistent == 0, "borrados disjuntos e inexistentes");
    check(tree.empty() && tree.height() == 0 && validateBPlusTree(tree).empty(), "contracción y vaciado");
    check(std::cmp_equal(saved.size(), total) && ordered_records(saved), "snapshot sigue independiente");
}

void shared_keys() {
    Tree tree(5);
    constexpr TX keys = 128, workers = 4;
    std::atomic<Size> inserted{}, removed{};
    auto winning = std::make_unique<std::atomic<Ref>[]>(keys);
    run_workers(workers, [&](TX id) {
        for (TX key{}; key < keys; ++key) {
            const Ref ref = id + 1;
            if (tree.insert(key, ref)) {
                winning[key] = ref;
                ++inserted;
            }
        }
    });
    check(inserted == keys && tree.size() == keys, "exactamente una inserción por clave");
    for (TX key{}; key < keys; ++key) {
        const auto node = tree.find(key);
        check(node && node->getRef() == winning[key], "referencia ganadora");
    }
    run_workers(workers, [&](TX) {
        for (TX key{}; key < keys; ++key) removed += tree.remove(key);
    });
    check(removed == keys && tree.empty() && validateBPlusTree(tree).empty(), "borrado único por clave compartida");
}

struct Directory {
    fs::path path;
    Directory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (Size attempt{}; ; ++attempt) {
            path = fs::temp_directory_path() /
                ("aedav-bplus-concurrent-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (fs::create_directory(path)) break;
        }
    }
    ~Directory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void mixed() {
    Tree active(5), destination(7);
    for (TX key{}; key < 32; ++key) active.insert(key, -TXX{key});
    const Directory work;
    const auto archive = work.path / "special.txt";
    const auto generic = work.path / "generic.txt";
    std::barrier round{4};
    std::atomic<Size> errors{}, completed{};
    run_workers(4, [&](TX id) {
        for (TX step{}; step < 32; ++step) {
            round.arrive_and_wait();
            if (id == 0) {
                errors += !active.insert(32 + step, -TXX{32 + step});
                errors += !active.remove(step);
                destination.insert(100 + step, -TXX{100 + step});
                destination.remove(100 + step);
            } else if (id == 1) {
                const auto found = active.find(step);
                if (found) errors += found->value() != step || found->getRef() != -TXX{step};
                errors += active.contains(-1);
                const auto range = active.rangeSearch(8, 45);
                errors += !ordered_records(range);
                for (const auto& node : range) errors += node.value() < 8 || node.value() >= 45;
                errors += !ordered_records(active.snapshot());
            } else if (id == 2) {
                Tree copy(active);
                errors += !validateBPlusTree(copy).empty();
                errors += !validateBPlusTree(active).empty();
                const auto graph = BPlusTreeLayout<TX>{step}(active);
                errors += graph.nodes.empty() || graph.width == 0 || graph.height == 0;
                errors += !validateBPlusTree(destination).empty();
            } else {
                Tree loaded(9);
                if (!FilePersistence::save(active, generic) || !FilePersistence::load(loaded, generic)) {
                    ++errors;
                } else {
                    errors += loaded.order() != 9 || !ordered_records(loaded.snapshot()) ||
                              !validateBPlusTree(loaded).empty();
                }
                if (!BPlusTreePersistence::save(active, archive) ||
                    !BPlusTreePersistence::load(destination, archive)) ++errors;
                else errors += destination.order() != 5 || !ordered_records(destination.snapshot());
            }
            ++completed;
        }
    });
    check(errors == 0 && completed == 128, "lecturas, copias, validación, layout y persistencia durante escritura");
    Tree restored;
    check(bool(BPlusTreePersistence::load(restored, archive)) &&
          validateBPlusTree(restored).empty() && ordered_records(restored.snapshot()) &&
          validateBPlusTree(destination).empty(), "archivo y publicación completos");
}

void assignments() {
    Tree a(4), b(7);
    for (TX key{}; key < 20; ++key) {
        a.insert(key, -TXX{key});
        b.insert(20 + key, -TXX{20 + key});
    }
    check(&a.mutex() != &b.mutex(), "mutex independientes");
    run_workers(2, [&](TX id) {
        for (Size step{}; step < 64; ++step) {
            if (id == 0) a = b;
            else b = a;
        }
    });
    check(a.size() == 20 && b.size() == 20 && validateBPlusTree(a).empty() &&
          validateBPlusTree(b).empty(), "asignaciones cruzadas por copia");
    auto* alias = &a;
    a = *alias;
    a = std::move(*alias);
    check(a.size() == 20 && validateBPlusTree(a).empty(), "autoasignación y automovimiento");
    run_workers(2, [&](TX id) {
        for (Size step{}; step < 64; ++step) {
            if (id == 0) a = std::move(b);
            else b = std::move(a);
        }
    });
    check(a.size() + b.size() <= 20 && validateBPlusTree(a).empty() &&
          validateBPlusTree(b).empty(), "movimientos cruzados");
    Tree moved(std::move(a));
    check(&moved.mutex() != &a.mutex() && a.empty() && validateBPlusTree(moved).empty(),
          "constructor de movimiento");
}
}

TX main() {
    writes(2, 1000);
    writes(4, 1000);
    writes(8, 10000);
    shared_keys();
    mixed();
    assignments();
    std::cout << "Hilos: 2, 4 y 8. Escala disjunta: 1000 y 10000 inserciones y borrados.\n"
              << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
