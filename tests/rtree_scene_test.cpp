#include "../visualization/rtree_scene_data.h"
#include <iostream>

TX main() {
    using namespace aedav::visual;
    using Traits = spatial::RTreeTraits<TX, std::string>;
    using Box = Traits::Box;
    Size checks{}, failures{};
    const auto check = [&](bool pass, const Char* message) {
        ++checks;
        if (!pass) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
    };
    spatial::RTree<Traits> tree(3);
    const Box query{1, 1, 2, 2};
    const auto empty = projectRTree(tree, query);
    check(empty.regions.empty() && empty.objects.empty() && empty.hits == 0 && empty.height == 0,
          "árbol vacío");
    tree.insert({1, 1, 1, 1}, "punto", -42);
    const auto one = projectRTree(tree, query);
    check(one.height == 1 && one.regions.size() == 1 && one.regions[0].value().leaf &&
          one.regions[0].value().depth == 0 && one.hits == 1, "raíz hoja con punto");
    const auto& point = one.objects[0].value();
    check(point.bounds == SpatialBox{1, 1, 1, 1} && point.value == "punto" &&
          point.ref == -42 && point.selected, "geometría degenerada, valor, Ref y resaltado");

    for (TX i{}; i < 12; ++i) tree.insert({0, 0, 5, 5}, "igual", -42);
    const auto view = projectRTree(tree, query);
    const auto state = spatial::validateRTree(tree);
    const auto none = projectRTree(tree, Box{99, 99, 100, 100});
    tree.clear();
    check(view.height >= 3 && view.height == state.height && view.regions.size() == state.pages &&
          view.objects.size() == 13 && view.hits == 13, "multinivel, duplicados e independencia");
    check(view.query == SpatialBox{1, 1, 2, 2} && none.hits == 0 && none.objects.size() == 13,
          "consulta real conservada, resultado vacío");
    bool hierarchy = true, overlaps = false;
    for (Index i{}; i < view.regions.size(); ++i) {
        const auto& region = view.regions[i].value();
        hierarchy &= region.id == i && region.leaf == (region.depth + 1 == view.height);
        if (region.parent) {
            const auto& parent = view.regions[*region.parent].value();
            hierarchy &= parent.depth + 1 == region.depth && parent.bounds.contains(region.bounds);
        }
        for (Index j = i + 1; j < view.regions.size(); ++j) {
            const auto& other = view.regions[j].value();
            overlaps |= region.parent && region.parent == other.parent && region.bounds == other.bounds;
        }
    }
    check(hierarchy && overlaps && view.regions[0].value().bounds == SpatialBox{0, 0, 5, 5},
          "regiones solapadas con MBR exactos y profundidad");
    bool flags = true;
    for (Index i{}; i < view.objects.size(); ++i) {
        const auto& item = view.objects[i].value();
        const auto& leaf = view.regions[item.page].value();
        flags &= leaf.leaf && leaf.bounds.contains(item.bounds) && item.selected &&
                 !none.objects[i].value().selected;
    }
    check(flags, "cada objeto pertenece a una hoja y solo se resalta en su consulta");
    bool rejected = false;
    constexpr TX limit = SpatialBox::coordinateLimit();
    try { (void) projectBounds(spatial::Rectangle<TX>{0, 0, limit + 1, limit + 1}); }
    catch (const std::range_error&) { rejected = true; }
    check(rejected, "rango de proyección acotado");
    bool disordered = false;
    try { (void) projectBounds(spatial::Rectangle<TX>{5, 0, 1, 1}); }
    catch (const std::invalid_argument&) { disordered = true; }
    check(disordered && projectBounds(spatial::Rectangle<TX>{-limit, -limit, limit, limit}) ==
          SpatialBox{-limit, -limit, limit, limit}, "caja desordenada rechazada y extremos exactos admitidos");
    const auto text = describe(view);
    check(text.find("R-Tree | altura " + std::to_string(view.height)) == 0 &&
          text.find("región 0 nivel 0 raíz interna [0,0 → 5,5]") != std::string::npos &&
          text.find("* objeto 0 en región") != std::string::npos &&
          text.find("valor=punto ref=-42") != std::string::npos, "descripción textual sin VTK");
    check(describe(empty).find("regiones 0 | objetos 0") != std::string::npos, "descripción de árbol vacío");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
