#include "../containers/trees/rtree_split.h"
#include <iostream>

TX main() {
    using spatial::Rectangle;
    using spatial::SplitGroup;
    using spatial::QuadraticSplitPolicy;
    using Box = Rectangle<TX>;
    using Boxes = BaseVector<VectorAscTraits<Box>>;
    Size checks{}, failures{};
    const auto check = [&](bool pass, const Char* message) {
        ++checks;
        if (!pass) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
    };
    Boxes spread;
    spread.push_back({0, 0, 1, 1});
    spread.push_back({100, 100, 101, 101});
    spread.push_back({2, 2, 3, 3});
    spread.push_back({98, 98, 99, 99});
    spread.push_back({50, 50, 51, 51});
    const auto split = QuadraticSplitPolicy::split(spread, 2);
    check(split.groups[0].value() == SplitGroup::Left && split.groups[1].value() == SplitGroup::Right,
          "semillas de mayor desperdicio");
    check(split.groups[2].value() == SplitGroup::Left && split.groups[3].value() == SplitGroup::Right &&
          split.groups[4].value() == SplitGroup::Left, "PickNext y desempate determinista");
    check(split.left == Box{0, 0, 51, 51} && split.right == Box{98, 98, 101, 101}, "MBR exactos");

    Boxes identical;
    for (Index i{}; i < 5; ++i) identical.push_back({1, 2, 4, 5});
    const auto same = QuadraticSplitPolicy::split(identical, 2);
    for (Index i{}; i < 5; ++i)
        check(same.groups[i].value() == (i % 2 == 0 ? SplitGroup::Left : SplitGroup::Right),
              "desperdicio negativo, empate por ocupación y primer grupo");
    check(same.left == identical[0].value() && same.right == same.left, "regiones idénticas");

    Boxes points;
    for (Index i{}; i < 4; ++i) points.push_back({0, 0, 0, 0});
    points.push_back({100, 100, 100, 100});
    points.push_back({101, 101, 101, 101});
    const auto forced = QuadraticSplitPolicy::split(points, 3);
    Size left{}, right{};
    for (Index i{}; i < points.size(); ++i) {
        const auto group = forced.groups[i].value();
        check(group == SplitGroup::Left || group == SplitGroup::Right, "cada entrada asignada");
        left += group == SplitGroup::Left;
        right += group == SplitGroup::Right;
        check((group == SplitGroup::Left ? forced.left : forced.right).contains(points[i].value()),
              "región contiene cada entrada asignada");
    }
    check(left == 3 && right == 3, "ocupación mínima forzada");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
