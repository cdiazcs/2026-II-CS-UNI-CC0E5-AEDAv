/** @brief Contornos VTK de cajas TX (punto, segmento o rectángulo) y actores por capa del R-Tree. @file rtree_vtk_adapter.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "rtree_vtk_adapter.h"
#include "vtk_scene.h"

#include <limits>
#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>

namespace aedav::visual {
namespace {

constexpr Tone rootColor{780, 600, 1000};
constexpr Tone innerColors[]{{950, 510, 720}, {700, 630, 980}};
constexpr Tone leafColor{370, 730, 970};
constexpr Tone objectColor{850, 910, 980};
constexpr Tone matchColor{1000, 710, 250};
constexpr Tone queryColor{380, 990, 650};

void outline(vtkPoints& points, vtkCellArray& lines, vtkCellArray& vertices, const SpatialBox& box) {
    if (!box.isValid()) throw std::invalid_argument("Caja inválida para vtkPolyData");
    if (points.GetNumberOfPoints() > std::numeric_limits<VTKId>::max() - 4)
        throw std::length_error("Demasiados puntos para vtkIdType");
    const auto insert = [&](TX x, TX y) { const auto p = point(x, y); return points.InsertNextPoint(p.x, p.y, p.z); };
    const VTKId low = insert(box.minX, box.minY);
    const bool vertical = box.minX == box.maxX, horizontal = box.minY == box.maxY;
    if (vertical && horizontal) {
        vertices.InsertNextCell(1, &low);
    } else if (vertical || horizontal) {
        const VTKId indices[]{low, insert(box.maxX, box.maxY)};
        lines.InsertNextCell(2, indices);
    } else {
        const VTKId indices[]{low, insert(box.maxX, box.minY), insert(box.maxX, box.maxY),
                              insert(box.minX, box.maxY), low};
        lines.InsertNextCell(5, indices);
    }
}

/** @brief Ancho en décimas de píxel y opacidad en milésimas. */
void addLayer(VTKScene& scene, const RTreeSceneData& data, SpatialLayer layer, Tone tone, TX tenths,
              TX opacity = 1000, Size depth = 0) {
    const auto geometry = spatialGeometry(data, layer, depth);
    if (geometry->GetNumberOfCells() == 0) return;
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(geometry);
    vtkNew<vtkActor> actor;
    actor->SetMapper(mapper);
    auto* property = actor->GetProperty();
    property->LightingOff();
    paint(*property, tone);
    property->SetLineWidth(ratio(tenths, 10));
    property->SetOpacity(ratio(opacity, 1000));
    property->SetPointSize(ratio(40 + tenths * 2, 10));
    property->SetRenderPointsAsSpheres(true);
    scene.add(actor);
}

Point3 corner(const SpatialBox& box) { return point(box.minX, box.maxY); }

}

vtkSmartPointer<vtkPolyData> spatialGeometry(const RTreeSceneData& data, SpatialLayer layer, Size depth) {
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkCellArray> lines, vertices;
    if (layer == SpatialLayer::Query) {
        outline(*points, *lines, *vertices, data.query);
    } else if (layer == SpatialLayer::Region) {
        for (Index i{}; i < data.regions.size(); ++i) {
            const auto& region = data.regions[i].value();
            if (region.depth == depth) outline(*points, *lines, *vertices, region.bounds);
        }
    } else {
        for (Index i{}; i < data.objects.size(); ++i) {
            const auto& item = data.objects[i].value();
            if (item.selected == (layer == SpatialLayer::Match))
                outline(*points, *lines, *vertices, item.bounds);
        }
    }
    auto result = vtkSmartPointer<vtkPolyData>::New();
    result->SetPoints(points);
    result->SetLines(lines);
    result->SetVerts(vertices);
    return result;
}

Tone regionTone(const RTreeSceneData& data, Size depth) {
    if (depth == 0) return rootColor;
    if (depth + 1 == data.height) return leafColor;
    return innerColors[(data.height - depth) % 2];
}

void addRTreeActors(VTKScene& scene, const RTreeSceneData& data) {
    for (Size depth{}; depth < data.height; ++depth)
        addLayer(scene, data, SpatialLayer::Region, regionTone(data, depth),
                 depth == 0 ? 50 : 28, depth == 0 ? 700 : 520, depth);
    addLayer(scene, data, SpatialLayer::Object, objectColor, 20);
    addLayer(scene, data, SpatialLayer::Match, matchColor, 40);
    addLayer(scene, data, SpatialLayer::Query, queryColor, 30);
    scene.tag(corner(data.query), "CONSULTA", queryColor, 14, 4, 7);

    if (data.objects.size() <= 24) {
        for (Index i{}; i < data.objects.size(); ++i) {
            const auto& item = data.objects[i].value();
            scene.tag(corner(item.bounds), item.value + " / " + std::to_string(item.ref),
                      item.selected ? matchColor : objectColor, 14, 4, -18);
        }
    }
    const auto summary = "R-Tree  |  Objetos " + std::to_string(data.objects.size()) +
        "  |  Altura " + std::to_string(data.height) + "  |  Coincidencias " + std::to_string(data.hits);
    scene.caption(summary, objectColor, 16, 46, 23);
    if (data.height > 0) scene.caption("Raíz", rootColor, 16, 16, 16);
    if (data.height > 2) scene.caption("Nivel interno", regionTone(data, 1), 82, 16, 16);
    if (data.height > 1) scene.caption("Hojas", leafColor, 214, 16, 16);
    scene.caption("Objetos", objectColor, 296, 16, 16);
    scene.caption("Coincidencias", matchColor, 385, 16, 16);
    scene.caption("Consulta", queryColor, 536, 16, 16);
}

}

#endif
