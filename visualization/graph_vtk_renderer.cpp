/** @brief Geometría por estilo (normal, ruta, origen, destino), flechas dirigidas, pesos y leyenda de roles. @file graph_vtk_renderer.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "graph_vtk_renderer.h"
#include "graph_scene_data.h"
#include "vtk_scene.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkDataSetAttributes.h>
#include <vtkDirectedGraph.h>
#include <vtkGraph.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkStringArray.h>
#include <vtkTypeInt64Array.h>

namespace aedav::visual {
namespace {

constexpr Tone pale{880, 940, 1000};
constexpr Tone muted{480, 590, 730};
constexpr Tone amber{1000, 720, 280};
constexpr Tone green{300, 880, 680};
constexpr Tone coral{1000, 430, 510};

/** @brief Agrupa en un único actor las primitivas de un mismo estilo. */
struct Geometry {
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> cells;

    Geometry() { points->SetDataTypeToDouble(); }

    void segment(Point3 a, Point3 b) {
        const VTKId ids[]{points->InsertNextPoint(a.x, a.y, a.z), points->InsertNextPoint(b.x, b.y, b.z)};
        cells->InsertNextCell(2, ids);
    }

    void marker(Point3 p) {
        const VTKId id = points->InsertNextPoint(p.x, p.y, p.z);
        cells->InsertNextCell(1, &id);
    }

    void addTo(VTKScene& scene, Tone tone, TX width, bool vertices) {
        if (points->GetNumberOfPoints() == 0) return;
        vtkNew<vtkPolyData> geometry;
        geometry->SetPoints(points);
        if (vertices) geometry->SetVerts(cells);
        else geometry->SetLines(cells);
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(geometry);
        vtkNew<vtkActor> actor;
        actor->SetMapper(mapper);
        auto* property = actor->GetProperty();
        paint(*property, tone);
        property->LightingOff();
        if (vertices) {
            property->SetPointSize(width);
            property->SetRenderPointsAsSpheres(true);
        } else {
            property->SetLineWidth(width);
        }
        scene.add(actor);
    }
};

Point3 position(vtkGraph& graph, VTKId id) {
    VTKReal p[3]{};
    graph.GetPoint(id, p);
    return {p[0], p[1], p[2]};
}

void drawEdge(VTKScene& scene, Geometry& geometry, Point3 a, Point3 b, bool directed,
              bool route, VTKReal spacing, const std::string& weight) {
    const VTKReal dx = b.x - a.x, dy = b.y - a.y;
    const VTKReal length = std::hypot(dx, dy);
    if (length == 0) {
        scene.tag(a, weight + " (coincidente)", route ? amber : pale, 14, 13, -14);
        return;
    }
    const VTKReal ox = -dy / length, oy = dx / length;
    const VTKReal bend = directed ? std::min(spacing * ratio(26, 100), length * ratio(19, 100)) : 0;
    const Point3 middle{(a.x + b.x) / 2 + ox * bend, (a.y + b.y) / 2 + oy * bend, 0};
    geometry.segment(a, middle);
    geometry.segment(middle, b);
    if (directed) {
        const VTKReal tail = std::hypot(b.x - middle.x, b.y - middle.y);
        const VTKReal ux = (b.x - middle.x) / tail, uy = (b.y - middle.y) / tail;
        const VTKReal arrow = std::min(spacing * ratio(17, 100), length * ratio(19, 100));
        const VTKReal along = ratio(64, 100), wing = ratio(55, 100);
        const Point3 tip{middle.x + along * (b.x - middle.x), middle.y + along * (b.y - middle.y), 0};
        const Point3 back{tip.x - ux * arrow, tip.y - uy * arrow, 0};
        geometry.segment(tip, {back.x - uy * arrow * wing, back.y + ux * arrow * wing, 0});
        geometry.segment(tip, {back.x + uy * arrow * wing, back.y - ux * arrow * wing, 0});
    }
    scene.tag(middle, weight, route ? amber : pale, route ? 17 : 14, 2, 4);
}

}

void addGraphActors(VTKScene& scene, vtkGraph& graph, const std::string& legend) {
    auto* ids = vtkStringArray::SafeDownCast(graph.GetVertexData()->GetAbstractArray("Identifier"));
    auto* values = vtkStringArray::SafeDownCast(graph.GetVertexData()->GetAbstractArray("Value"));
    auto* refs = vtkTypeInt64Array::SafeDownCast(graph.GetVertexData()->GetAbstractArray("Ref"));
    auto* roles = vtkStringArray::SafeDownCast(graph.GetVertexData()->GetAbstractArray("Role"));
    auto* weights = vtkStringArray::SafeDownCast(graph.GetEdgeData()->GetAbstractArray("Weight"));
    auto* edgeRoles = vtkStringArray::SafeDownCast(graph.GetEdgeData()->GetAbstractArray("Role"));
    if (!ids || !values || !refs || !roles || !weights || !edgeRoles)
        throw std::invalid_argument("Faltan atributos de proyección VTK");

    VTKReal bounds[6]{};
    graph.GetBounds(bounds);
    const VTKReal span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], ratio(1, 1000)});
    const VTKReal count = real(graph.GetNumberOfVertices());
    const VTKReal spacing = span / std::max(real(3), std::sqrt(count));
    const bool directed = vtkDirectedGraph::SafeDownCast(&graph) != nullptr;
    Geometry lines, routeLines, vertices, routeVertices, origins, destinations, both;
    for (VTKId id{}; id < graph.GetNumberOfEdges(); ++id) {
        const bool route = edgeRoles->GetValue(id) == "path";
        drawEdge(scene, route ? routeLines : lines,
                 position(graph, graph.GetSourceVertex(id)), position(graph, graph.GetTargetVertex(id)),
                 directed, route, spacing, weights->GetValue(id));
    }

    for (VTKId id{}; id < graph.GetNumberOfVertices(); ++id) {
        const auto p = position(graph, id);
        const auto& role = roles->GetValue(id);
        std::string prefix;
        Tone tint = pale;
        if (role == roleName(VertexRole::Origin)) { origins.marker(p); prefix = "O: "; tint = green; }
        else if (role == roleName(VertexRole::Destination)) { destinations.marker(p); prefix = "D: "; tint = coral; }
        else if (role == roleName(VertexRole::Both)) { both.marker(p); prefix = "O/D: "; tint = green; }
        else if (role == roleName(VertexRole::Route)) { routeVertices.marker(p); tint = amber; }
        else vertices.marker(p);
        scene.tag(p, prefix + ids->GetValue(id) + "  " + values->GetValue(id) + "\nRef " +
                  std::to_string(refs->GetValue(id)), tint, 15, 10, 8);
    }

    lines.addTo(scene, muted, 2, false);
    routeLines.addTo(scene, amber, 5, false);
    vertices.addTo(scene, pale, 13, true);
    routeVertices.addTo(scene, amber, 19, true);
    origins.addTo(scene, green, 24, true);
    destinations.addTo(scene, coral, 24, true);
    both.addTo(scene, green, 27, true);

    scene.caption(legend, pale, 18, 46, 20);
    scene.caption("Vértice", pale, 18, 16, 16);
    scene.caption("Ruta A*", amber, 100, 16, 16);
    scene.caption("Origen", green, 190, 16, 16);
    scene.caption("Destino", coral, 270, 16, 16);
}

}

#endif
