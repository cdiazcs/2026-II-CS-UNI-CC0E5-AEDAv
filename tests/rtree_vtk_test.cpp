#include "../visualization/rtree_scene_data.h"

#ifdef AEDAV_WITH_VTK
#include "../visualization/rtree_vtk_adapter.h"
#endif

#include <iostream>

TX main() {
#ifndef AEDAV_WITH_VTK
    std::cout << "omitido: rtree_vtk_test necesita VTK (vtkPolyData); ejecútelo con make vtk-test\n";
    return 77;
#else
    using namespace aedav::visual;
    Size checks{}, failures{};
    const auto check = [&](bool pass, const Char* message) {
        ++checks;
        if (!pass) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
    };
    spatial::RTree<spatial::RTreeTraits<TX, TX>> tree(2);
    tree.insert({0, 0, 2, 2}, 10);
    tree.insert({7, 8, 7, 8}, 20);
    tree.insert({1, 0, 1, 1}, 30);
    const auto data = projectRTree(tree, spatial::Rectangle<TX>{0, 0, 2, 2});
    const auto normal = spatialGeometry(data, SpatialLayer::Object);
    const auto matches = spatialGeometry(data, SpatialLayer::Match);
    const auto query = spatialGeometry(data, SpatialLayer::Query);
    const auto root = spatialGeometry(data, SpatialLayer::Region);
    const auto leaves = spatialGeometry(data, SpatialLayer::Region, 1);
    check(normal->GetNumberOfPoints() == 1 && normal->GetNumberOfVerts() == 1 &&
          normal->GetNumberOfLines() == 0, "punto degenerado visible");
    check(matches->GetNumberOfPoints() == 6 && matches->GetNumberOfLines() == 2,
          "rectángulo y segmento de coincidencias");
    check(root->GetNumberOfPoints() == 4 && root->GetNumberOfCells() == 1, "contorno raíz");
    check(leaves->GetNumberOfCells() == 2, "capa de hojas");
    check(query->GetNumberOfLines() == 1 && query->GetNumberOfPoints() == 4, "contorno consulta");
    check(planarBounds(*root) == SpatialBox{0, 0, 7, 8}, "coordenadas exactas del MBR");
    check(planarBounds(*matches) == SpatialBox{0, 0, 2, 2},
          "se excluye el punto fuera de consulta del actor resaltado");
    check(regionTone(data, 0).red != regionTone(data, 1).red, "la raíz y las hojas usan tonos distintos");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
#endif
}
