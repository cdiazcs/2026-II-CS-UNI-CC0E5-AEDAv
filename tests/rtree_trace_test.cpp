#include "../visualization/rtree_playback.h"
#include <iostream>
#include <random>

using namespace aedav::visual;
using spatial::RTreeStep;

namespace {
struct ThrowingObserver : spatial::RTreeObserver<SpatialBox> {
    Size calls{}, throws{};
    void event(const SpatialEvent& event) override {
        ++calls;
        if (event.step == RTreeStep::Page) {
            ++throws;
            throw std::bad_alloc{};
        }
    }
};

struct InvalidPlan {
    template <typename Boxes>
    static auto split(const Boxes&, Size) { return spatial::SplitPlan<SpatialBox>{}; }
};

template <typename Values>
bool equal(const Values& a, const Values& b) {
    if (a.size() != b.size()) return false;
    for (Index i{}; i < a.size(); ++i) if (a[i].value() != b[i].value()) return false;
    return true;
}
}

TX main() {
    Size checks{}, failures{};
    const auto check = [&](bool ok, const Char* text) {
        ++checks;
        if (!ok) { ++failures; std::cerr << "FALLO: " << text << '\n'; }
    };
    SpatialTree tree(3, 2), plain(3, 2);
    bool leaf{}, internal{}, root{}, parent{}, minimum{}, seedTie{}, candidateTie{}, chosen{};
    std::mt19937 random(17);
    for (Index i{}; i < 125; ++i) {
        const auto x = i < 7 ? 0 : as<TX>(random() % 200) - 100;
        const auto y = i < 7 ? 0 : as<TX>(random() % 200) - 100;
        const SpatialBox box{x, y, x + (i < 7 ? 2 : as<TX>(i % 4)), y + (i < 7 ? 2 : as<TX>(i % 3))};
        const auto name = std::to_string(i % 9);
        const auto ref = as<Ref>(i % 5);
        auto before = captureRTree(tree);
        SpatialTrace trace(5000);
        tree.insert(box, name, ref, trace);
        plain.insert(box, name, ref);
        const auto active = captureRTree(tree), baseline = captureRTree(plain);
        const bool valid = bool(spatial::validateRTree(tree));
        check(valid, "invariantes después de cada inserción");
        check(equal(active.regions, baseline.regions) && equal(active.objects, baseline.objects),
              "estructura y registros con/sin observador");
        check(!trace.truncated && trace.events[0].value().step == RTreeStep::Start &&
              trace.events[trace.events.size() - 1].value().step == RTreeStep::Done, "orden de traza");
        for (const auto& item : trace.events) {
            const auto& e = item.value();
            if (e.step == RTreeStep::Candidate) {
                check(e.second == e.first.unite(e.box) && e.left == e.first.area() && e.right == e.second.area() &&
                      e.score == e.right - e.left, "datos reales de ampliación");
                candidateTie |= !e.selected && e.reason == spatial::RTreeReason::First;
            }
            if (e.step == RTreeStep::SeedPair) {
                check(e.box == e.first.unite(e.second) && e.score == e.box.area() - e.left - e.right, "desperdicio real");
                seedTie |= !e.selected && e.other == 0;
            }
            if (e.step == RTreeStep::Split) {
                leaf |= e.leaf;
                internal |= !e.leaf;
                check(e.page != e.other && e.count >= 2 && e.countB >= 2 && e.count <= 3 && e.countB <= 3,
                      "división conserva ocupación");
            }
            if (e.step == RTreeStep::Root && e.other) {
                root = true;
                check(e.count == e.countB + 1 && e.other != e.entry, "raíz aumenta altura");
            }
            parent |= e.step == RTreeStep::Adjust;
            chosen |= e.step == RTreeStep::Choose;
            minimum |= e.step == RTreeStep::Minimum;
        }
        RTreePlayback playback(std::move(trace), before, active, {i, 0, box, name, ref}, valid);
        playback.seek(playback.size() / 2);
        const auto middle = playback.frame();
        playback.seek(playback.size() - 1);
        const auto end = playback.frame();
        check(equal(end.scene.regions, active.regions) && equal(end.scene.objects, active.objects), "fotograma final");
        playback.seek(0);
        check(equal(playback.frame().scene.objects, before.objects), "estado inicial al retroceder");
        playback.seek(playback.size() / 2);
        check(equal(playback.frame().scene.regions, middle.scene.regions) &&
              equal(playback.frame().scene.objects, middle.scene.objects), "retroceso determinista");
    }
    check(leaf && internal && root && parent && chosen && minimum && seedTie && candidateTie,
          "cobertura de decisiones, empates, divisiones y ajuste");

    const auto actual = captureRTree(tree);
    for (Index i{}; i < 200; ++i) {
        const auto x = as<TX>(random() % 240) - 120;
        const auto y = as<TX>(random() % 240) - 120;
        const SpatialBox box{x, y, x + as<TX>(i % 35), y + as<TX>(i % 40)};
        check(verifySpatialQuery(actual, box, tree.searchIntersecting(box)), "consulta aleatoria diferencial");
    }
    SpatialTree edge;
    for (const auto box : {SpatialBox{-3,-3,0,0}, SpatialBox{0,0,0,0}, SpatialBox{0,0,2,2}}) edge.insert(box, "duplicado", 17);
    const SpatialBox touch{0,0,0,0};
    const auto hits = edge.searchIntersecting(touch);
    check(hits.size() == 3 && verifySpatialQuery(captureRTree(edge), touch, hits), "consulta cerrada con tangencia y duplicados");
    check(SpatialTree{}.searchIntersecting(touch).empty(), "consulta vacía");

    ThrowingObserver throwing;
    SpatialTrace bounded(1);
    edge.insert({10,10,11,11}, "límite", 18, bounded);
    check(bounded.truncated && bounded.events.size() == 1 && edge.size() == 4, "trunca captura y publica");
    edge.insert({9,9,11,11}, "excepción", 19, throwing);
    check(throwing.throws == 1 && spatial::validateRTree(edge) && edge.size() == 5, "excepción de observador durante publicación");
    SpatialTrace bad(20);
    try { edge.insert({1,0,-1,0}, "inválido", 0, bad); check(false, "rechazo de caja inválida"); }
    catch (const std::invalid_argument&) {
        check(bad.events.size() == 2 && bad.events[1].value().step == RTreeStep::Failed && edge.size() == 5,
              "fallo visible sin mutación");
    }
    spatial::RTree<spatial::RTreeTraits<TX,std::string,InvalidPlan>> custom(2);
    custom.insert({0,0,1,1}, "uno");
    custom.insert({1,1,2,2}, "dos");
    SpatialTrace failed(100);
    try { custom.insert({8,8,9,9}, "tres", 0, failed); check(false, "rechazo de política inválida"); }
    catch (const std::logic_error&) {
        check(custom.size() == 2 && spatial::validateRTree(custom) &&
              failed.events[failed.events.size() - 1].value().step == RTreeStep::Failed, "rollback de preparación con observador");
    }
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
