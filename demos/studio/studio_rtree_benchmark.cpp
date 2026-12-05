#include "studio_rtree.h"
#include <chrono>
#include <random>

namespace aedav::studio {
using namespace visual;

Message spatialBenchmark(std::string_view argument, Lines& output) {
    using Clock = std::chrono::steady_clock;
    const auto micros = [](auto start) {
        return as<TXX>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
    };
    std::istringstream input{argument.empty() ? "100 4 U 17" : std::string(argument)};
    Size n{}, capacity{};
    Char distribution{};
    TX seed{};
    if (!(input >> n >> capacity >> distribution >> seed) || !(input >> std::ws).eof() ||
        (n != 100 && n != 1000 && n != 10000) || capacity < 2 || capacity > 32 || seed < 0 ||
        std::string_view("UASD").find(distribution) == std::string_view::npos)
        return {Status::Fail, "Carga espacial inválida."};

    auto start = Clock::now();
    BaseVector<VectorAscTraits<SpatialObject>> source;
    source.reserve(n);
    std::mt19937 random(as<std::mt19937::result_type>(seed));
    for (Index i{}; i < n; ++i) {
        const auto draw = [&](TX bound) { return as<TX>(random() % as<Size>(bound)); };
        TX x = draw(1000) - 500, y = draw(1000) - 500, side = 1 + draw(12);
        if (distribution == 'A') {
            const auto center = draw(5) - 2;
            x = center * 180 + draw(50); y = center * 180 + draw(50);
        }
        if (distribution == 'S') { x = draw(30) - 15; y = draw(30) - 15; side = 40; }
        if (distribution == 'D') { x = as<TX>(i % 100) * 20 - 1000; y = as<TX>(i / 100) * 20 - 1000; }
        source.push_back({i, 0, {x, y, x + side, y + side}, std::to_string(i), as<Ref>(i)});
    }
    const auto preparation = micros(start);
    SpatialTree plain(capacity), traced(capacity);
    const auto measure = [&](SpatialTree& tree, bool instrumented) {
        Size captured{}, truncated{};
        const auto time = Clock::now();
        for (const auto& item : source) {
            const auto& o = item.value();
            if (instrumented) {
                SpatialTrace trace(2048);
                tree.insert(o.bounds, o.value, o.ref, trace);
                captured += trace.events.size();
                truncated += trace.truncated;
            } else tree.insert(o.bounds, o.value, o.ref);
        }
        return std::tuple{micros(time), captured, truncated};
    };
    const auto [plainTime, unused, ignored] = measure(plain, false);
    const auto [tracedTime, events, cut] = measure(traced, true);
    start = Clock::now();
    const auto a = captureRTree(plain), b = captureRTree(traced);
    const auto stats = plain.statistics(), check = traced.statistics();
    const auto same = [](const auto& left, const auto& right) {
        if (left.size() != right.size()) return false;
        for (Index i{}; i < left.size(); ++i)
            if (left[i].value() != right[i].value()) return false;
        return true;
    };
    const bool structure = spatial::validateRTree(plain) && spatial::validateRTree(traced) &&
        same(a.regions, b.regions) && same(a.objects, b.objects) && stats.leafSplits == check.leafSplits &&
        stats.internalSplits == check.internalSplits && stats.rootSplits == check.rootSplits;
    const auto verification = micros(start);
    constexpr SpatialBox queries[]{{-50, -50, 50, 50}, {-1000, -1000, 1000, 1000}, {4000, 0, 4000, 0}};
    RTreeSceneData reference;
    reference.objects = std::move(source);
    TXX queryTime{}, exhaustiveTime{};
    Size totalHits{}, considered{};
    bool matches = true;
    for (const auto& region : queries) {
        start = Clock::now();
        const auto result = plain.searchIntersecting(region);
        queryTime += micros(start);
        start = Clock::now();
        matches &= verifySpatialQuery(reference, region, result);
        exhaustiveTime += micros(start);
        totalHits += result.size();
        const auto other = traced.searchIntersecting(region);
        matches &= verifySpatialQuery(reference, region, other);
        struct Count : spatial::RTreeObserver<SpatialBox> {
            Size pages{};
            void event(const SpatialEvent& event) override { pages += event.step == spatial::RTreeStep::QueryPage; }
        } count;
        plain.searchIntersecting(region, &count);
        considered += count.pages;
    }
    Size occupancy{};
    for (const auto& item : a.regions) occupancy += item.value().occupancy;
    output = {"R-Tree · Benchmark (sin reproducción ni renderizado)",
        "N " + std::to_string(n) + " · capacidad " + std::to_string(capacity) + " · distribución " + distribution +
            " · semilla " + std::to_string(seed),
        "Preparación " + std::to_string(preparation) + " µs · validación y proyección " + std::to_string(verification) + " µs",
        "Inserción sin traza " + std::to_string(plainTime) + " µs · " +
            std::to_string(as<TXX>(n) * 1000000 / std::max<TXX>(1, plainTime)) + " inserciones/s",
        "Inserción con traza " + std::to_string(tracedTime) + " µs · Δ " + std::to_string(tracedTime - plainTime) +
            " µs · " + std::to_string(events) + " eventos · " + std::to_string(cut) + " capturas parciales",
        "Altura " + std::to_string(a.height) + " · páginas " + std::to_string(a.regions.size()) + " · ocupación media " +
            std::to_string(occupancy * 100 / a.regions.size() / capacity) + "% de capacidad",
        "Divisiones hoja/interna/raíz " + std::to_string(stats.leafSplits) + "/" +
            std::to_string(stats.internalSplits) + "/" + std::to_string(stats.rootSplits),
        "Tres consultas " + std::to_string(queryTime) + " µs · " + std::to_string(totalHits) + " resultados · " +
            std::to_string(considered) + " páginas visitadas",
        "Comprobación exhaustiva (incluye cotejo) " + std::to_string(exhaustiveTime) + " µs",
        structure ? "Estructura, registros y divisiones equivalentes" : "Diferencia estructural"};
    return {matches && structure ? Status::Pass : Status::Fail,
            matches && structure ? "Benchmark contrastado con referencia exhaustiva." : "Discrepancia en el benchmark."};
}

}
