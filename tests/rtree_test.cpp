#include "../containers/trees/rtree_validator.h"

#include <chrono>
#include <iostream>
#include <random>

namespace {
using namespace spatial;
using Traits = RTreeTraits<TX, TX>;
using Tree = RTree<Traits>;
using Box = Traits::Box;
Size checks{}, failures{};
void check(bool pass, const Char* message) {
    ++checks;
    if (!pass) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
}

void structure() {
    bool badConfig{};
    try { Tree wrong(4, 3); } catch (const std::invalid_argument&) { badConfig = true; }
    check(badConfig, "ocupación incompatible");
    Tree tree(3);
    check(tree.empty() && tree.height() == 0 && bool(validateRTree(tree)), "vacío");
    tree.insert({-3, -3, -1, -1}, 12, -12);
    check(tree.size() == 1 && tree.height() == 1 && tree.getRoot()->isLeaf(), "primera inserción");
    tree.insert({0, 0, 0, 0}, 13, 24);
    tree.insert({3, 3, 5, 5}, 14, 35);
    check(tree.height() == 1 && tree.statistics().leafSplits == 0, "inserción sin división");
    tree.insert({4, 4, 6, 6}, 15, 44);
    check(tree.height() == 2 && tree.statistics().rootSplits == 1 && tree.statistics().leafSplits == 1,
          "primera división y crecimiento de raíz");
    const auto bounds = tree.getRoot()->bounds();
    check(bounds == Box{-3, -3, 6, 6} && bool(validateRTree(tree)), "AdjustTree con MBR exacto");
    const auto tangent = tree.searchIntersecting({-1,-1,0,0});
    check(tangent.size() == 2, "intersección tangente entre subárboles");
    check(tree.searchIntersecting({0,0,0,0}).size() == 1, "coincidencia exacta");
    check(tree.searchIntersecting({50,50,51,51}).empty(), "sin resultados");
    tree.insert({0,0,0,0}, 13, 24);
    tree.insert({0,0,0,0}, 13, -24);
    check(tree.searchIntersecting({0,0,0,0}).size() == 3, "multiplicidad incluso con valor y Ref iguales");
    bool invalid{};
    try { tree.insert({1,0,0,0}, 99); } catch (const std::invalid_argument&) { invalid = true; }
    check(invalid && tree.size() == 6, "inserción inválida preserva estado");
    invalid = false;
    try { (void) tree.searchIntersecting({1,0,0,0}); } catch (const std::invalid_argument&) { invalid = true; }
    check(invalid, "consulta inválida");

    Tree copy(tree), moved(std::move(copy)), assigned;
    check(copy.empty() && bool(validateRTree(copy)), "origen reutilizable tras mover");
    assigned = moved;
    copy = std::move(assigned);
    tree.clear();
    check(moved.size() == 6 && copy.size() == 6 && tree.empty() && tangent.size() == 2 &&
          bool(validateRTree(moved)), "copia, asignaciones, resultados independientes y vaciado");
    tree.insert({0, 0, 1, 1}, 1);
    check(tree.size() == 1 && tree.height() == 1 && tree.statistics().rootSplits == 0, "reinserción");
}

void choices() {
    Tree area(4);
    for (const auto& box : {Box{6,6,9,7}, Box{1,0,2,1}, Box{0,6,5,11}, Box{5,4,6,6}, Box{3,0,7,3}})
        area.insert(box, 0);
    check(area.getRoot()->entry(0).bounds().area() == 45 &&
          area.getRoot()->entry(1).bounds().area() == 36, "caso de regiones que comparten un borde");
    area.insert({1,6,1,6}, 99);
    check(area.getRoot()->entry(1).child()->entry(3).record()->data.value() == 99,
          "ChooseLeaf: igual ampliación, elige menor área");
    Tree ties(4);
    for (TX i{}; i < 5; ++i) ties.insert({0,0,0,0}, i);
    ties.insert({0,0,0,0}, 99);
    check(ties.getRoot()->entry(0).child()->entry(3).record()->data.value() == 99,
          "ChooseLeaf: empate total resuelto por índice");
}

struct ThrowingSplit {
    static inline Size calls{};
    static inline bool armed{};
    static auto split(const auto& boxes, Size minimum) {
        if (armed && ++calls == 2) throw std::runtime_error("división interna instrumentada");
        return QuadraticSplitPolicy::split(boxes, minimum);
    }
};

struct ThrowingValue {
    static inline bool armed{};
    ThrowingValue() = default;
    ThrowingValue(const ThrowingValue&) {
        if (armed) throw std::runtime_error("copia instrumentada");
    }
    ThrowingValue& operator=(const ThrowingValue&) = default;
};

void exceptions() {
    RTree<RTreeTraits<TX, ThrowingValue>> values;
    const ThrowingValue value;
    values.insert({0,0,0,0}, value);
    ThrowingValue::armed = true;
    bool threw{};
    try { values.insert({1,1,1,1}, value); } catch (const std::runtime_error&) { threw = true; }
    check(threw && values.size() == 1 && bool(validateRTree(values)), "copia de valor falla sin publicar");
    threw = false;
    try { (void) values.searchIntersecting({0,0,0,0}); } catch (const std::runtime_error&) { threw = true; }
    ThrowingValue::armed = false;
    check(threw && values.size() == 1 && bool(validateRTree(values)), "excepción al copiar resultado");

    RTree<RTreeTraits<TX, TX, ThrowingSplit>> tree(2);
    ThrowingSplit::armed = true;
    bool cascade{};
    for (TX i{}; i < 100; ++i) {
        ThrowingSplit::calls = 0;
        const auto before = tree.size();
        const auto splits = tree.statistics();
        try { tree.insert({i,0,i,0}, i); }
        catch (const std::runtime_error&) {
            const auto after = tree.statistics();
            const auto hits = tree.searchIntersecting({-1,-1,100,1});
            check(tree.size() == before && hits.size() == before &&
                  after.leafSplits == splits.leafSplits && after.internalSplits == splits.internalSplits &&
                  bool(validateRTree(tree)), "fallo en cascada antes de publicar la división hoja");
            cascade = true;
            break;
        }
    }
    ThrowingSplit::armed = false;
    check(cascade, "se alcanzó la segunda preparación en una sola inserción");
}

void oracle(Size count, Size capacity, bool clustered, std::optional<Size> minimum = {}) {
    const auto start = std::chrono::steady_clock::now();
    Tree tree(capacity, minimum);
    BaseVector<VectorAscTraits<Box>> boxes;
    boxes.reserve(count);
    std::mt19937 gen(375);
    bool everyInsert = true;
    for (Index i{}; i < count; ++i) {
        const TX period = clustered ? 23 : 400;
        const TX x = gen() % period, y = gen() % period;
        const TX offset = clustered && i % 2 ? 32 : 0;
        const TX width = i % 7 == 0 ? 0 : gen() % 20;
        const TX height = i % 13 == 0 ? 0 : gen() % 20;
        const Box box{x - 200 + offset, y - 200 + offset, x - 200 + offset + width, y - 200 + offset + height};
        boxes.push_back(box);
        const TX value = i % 19;
        const Ref ref = i % 7;
        tree.insert(box, value, ref);
        // Tras cada inserción: MBR que contienen a los hijos, hojas al mismo nivel y ocupación en [m, M].
        const auto step = validateRTree(tree);
        everyInsert = everyInsert && bool(step) && step.records == i + 1 && step.height == tree.height();
    }
    check(everyInsert, "invariantes válidos tras cada inserción");
    const auto valid = validateRTree(tree);
    check(bool(valid) && valid.records == count && valid.height == tree.height(), "estructura a escala");
    check(tree.statistics().internalSplits > 0 && tree.statistics().rootSplits > 1, "división interna y cascada");

    Size results{};
    BaseVector<VectorAscTraits<bool>> matched;
    matched.reserve(count);
    for (Index i{}; i < count; ++i) matched.push_back(false);
    for (TX trial{}; trial < 50; ++trial) {
        const TX x = gen() % 420, y = gen() % 420;
        const TX extent = trial % 10 == 0 ? 900 : gen() % 80;
        const Box query{x - 215, y - 215, x - 215 + extent, y - 215 + extent};
        const auto hits = tree.searchIntersecting(query);
        results += hits.size();
        bool validRecords = true;
        for (Index i{}; i < count; ++i) matched[i].value() = false;
        for (Index i{}; i < hits.size(); ++i) {
            const auto& record = hits[i].value();
            const auto ordinal = record.ordinal;
            if (ordinal >= count) { validRecords = false; continue; }
            const TX value = ordinal % 19;
            const Ref ref = ordinal % 7;
            validRecords &= !matched[ordinal].value() && record.bounds == boxes[ordinal].value() &&
                            record.data.value() == value && record.data.getRef() == ref;
            matched[ordinal].value() = true;
        }
        check(validRecords, "registros, referencias y multiplicidad");
        bool equal = true;
        for (Index i{}; i < count; ++i) {
            const auto& original = boxes[i].value();
            // Intervalos cerrados evaluados independientemente del método Rectangle::intersects.
            const bool expected = !(original.maxX < query.minX || query.maxX < original.minX ||
                                    original.maxY < query.minY || query.maxY < original.minY);
            equal &= matched[i].value() == expected;
        }
        check(equal, "oráculo lineal de cada consulta");
    }
    const auto stats = tree.statistics();
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start);
    std::cout << "Escala " << count << " | M=" << capacity << " m=" << tree.minimumOccupancy()
              << " | altura " << valid.height << " | páginas " << valid.pages
              << " | divisiones hoja/interna/raíz " << stats.leafSplits << '/' << stats.internalSplits
              << '/' << stats.rootSplits << " | resultados " << results << " | us " << elapsed.count() << '\n';
}
}

TX main() {
    structure();
    choices();
    exceptions();
    oracle(100, 3, false);
    oracle(1000, 5, true, 3);
    oracle(10000, 12, false);
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
