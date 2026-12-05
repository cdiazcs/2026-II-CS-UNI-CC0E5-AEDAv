/** @brief Construcción del vtkGraph dirigido o no dirigido a partir de la proyección entera. @file graph_vtk_adapter.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "graph_vtk_adapter.h"

#include <vtkDataSetAttributes.h>
#include <vtkMutableDirectedGraph.h>
#include <vtkMutableUndirectedGraph.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkStringArray.h>
#include <vtkTypeInt64Array.h>

namespace aedav::visual {
namespace {

template <typename VTKGraph>
vtkSmartPointer<vtkGraph> buildGraph(const GraphSceneData& data) {
    if (!std::in_range<VTKId>(data.vertices.size()) || !std::in_range<VTKId>(data.edges.size()))
        throw std::length_error("Grafo fuera del rango vtkIdType");

    auto graph = vtkSmartPointer<VTKGraph>::New();
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkStringArray> ids;
    vtkNew<vtkStringArray> values;
    vtkNew<vtkTypeInt64Array> references;
    vtkNew<vtkStringArray> roles;
    vtkNew<vtkStringArray> weights;
    vtkNew<vtkStringArray> edgeRoles;
    ids->SetName("Identifier");
    values->SetName("Value");
    references->SetName("Ref");
    roles->SetName("Role");
    weights->SetName("Weight");
    edgeRoles->SetName("Role");

    for (Index i{}; i < data.vertices.size(); ++i) {
        const auto& vertex = data.vertices[i].value();
        if (!std::in_range<vtkTypeInt64>(vertex.ref)) throw std::range_error("Ref fuera del rango VTK");
        graph->AddVertex();
        const auto p = point(vertex.position.x, vertex.position.y);
        points->InsertNextPoint(p.x, p.y, p.z);
        ids->InsertNextValue(vertex.id);
        values->InsertNextValue(vertex.value);
        references->InsertNextValue(vertex.ref);
        roles->InsertNextValue(std::string(roleName(vertex.role)));
    }
    graph->SetPoints(points);
    graph->GetVertexData()->AddArray(ids);
    graph->GetVertexData()->AddArray(values);
    graph->GetVertexData()->AddArray(references);
    graph->GetVertexData()->AddArray(roles);
    for (Index i{}; i < data.edges.size(); ++i) {
        const auto& edge = data.edges[i].value();
        if (edge.source >= data.vertices.size() || edge.target >= data.vertices.size())
            throw std::invalid_argument("Índice de arista inválido para VTK");
        graph->AddEdge(vtkId(edge.source), vtkId(edge.target));
        weights->InsertNextValue(edge.weight);
        edgeRoles->InsertNextValue(edge.route ? "path" : edge.examined ? "examined" : "normal");
    }
    graph->GetEdgeData()->AddArray(weights);
    graph->GetEdgeData()->AddArray(edgeRoles);
    return graph;
}

}

vtkSmartPointer<vtkGraph> toVTK(const GraphSceneData& data) {
    if (data.directed) return buildGraph<vtkMutableDirectedGraph>(data);
    return buildGraph<vtkMutableUndirectedGraph>(data);
}

}

#endif
