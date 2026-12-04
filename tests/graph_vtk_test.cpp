#include "../visualization/graph_scene_data.h"

#ifdef AEDAV_WITH_VTK
#include "../visualization/graph_vtk_adapter.h"
#include <vtkDataSetAttributes.h>
#include <vtkDirectedGraph.h>
#include <vtkStringArray.h>
#include <vtkTypeInt64Array.h>
#endif

#include <iostream>

namespace {
using namespace aedav::visual;
using Traits = GraphTraits<TX, std::string, TXX>;
using Net = Graph<Traits>;
Size checks{}, failures{};

void check(bool valid, std::string_view message) {
    ++checks;
    if (!valid) {
        ++failures;
        std::cerr << "FALLO: " << message << '\n';
    }
}

bool rejected(const auto& call) {
    try { call(); }
    catch (const std::invalid_argument&) { return true; }
    return false;
}

std::optional<Index> indexOf(const GraphSceneData& scene, std::string_view key) {
    for (Index i{}; i < scene.vertices.size(); ++i)
        if (scene.vertices[i].value().id == key) return i;
    return {};
}

void layout() {
    const CircleLayout circle;
    check(circle(0, 0, 4) == Position{400, 0} && circle(0, 1, 4) == Position{0, 400} &&
          circle(0, 2, 4) == Position{-400, 0} && circle(0, 3, 4) == Position{0, -400},
          "disposición circular entera exacta en los cuadrantes");
    bool bounded = true;
    for (Index i{}; i < 12; ++i) {
        const auto p = circle(0, i, 12);
        const TXX squared = as<TXX>(p.x) * p.x + as<TXX>(p.y) * p.y;
        bounded &= squared >= 396 * 396 && squared <= 404 * 404;
    }
    check(bounded, "radio entero estable (error de Bhaskara menor al 1%)");
}

void basic() {
    Net graph;
    const auto empty = projectGraph(graph);
    check(empty.vertices.empty() && empty.edges.empty(), "vacío");
    graph.addVertex(-9, "aislado", -77);
    const auto single = projectGraph(graph);
    check(single.vertices.size() == 1 && single.edges.empty(), "singleton aislado");
    check(single.vertices[0].value().id == "-9" && single.vertices[0].value().value == "aislado" &&
          single.vertices[0].value().ref == -77, "identificador, valor y referencia");

    Graph<GraphTraits<std::string, std::string, TXX>> words;
    words.addVertex("v-β", "texto", 42);
    words.addVertex("zona 17");
    words.addVertex("isla");
    words.addEdge("v-β", "zona 17", 125);
    const auto projected = projectGraph(words);
    words.clear();
    check(!projected.directed && projected.vertices.size() == 3 && projected.edges.size() == 1,
          "no dirigido, desconectado, arista lógica única");
    const auto& edge = projected.edges[0].value();
    const auto beta = indexOf(projected, "v-β");
    const auto zone = indexOf(projected, "zona 17");
    check(beta && zone && ((edge.source == *beta && edge.target == *zone) ||
                           (edge.source == *zone && edge.target == *beta)) && edge.weight == "125",
          "correspondencia de cadenas y peso");
    check(indexOf(projected, "isla").has_value(), "proyección independiente");
    check(rejected([&] {
        projectGraph(graph, [](const auto&, Index, Size) {
            return Position{std::numeric_limits<TX>::max(), 0};
        });
    }), "coordenada fuera de rango");
    check(rejected([&] {
        projectGraph(graph, [](const auto&, Index, Size) { return Position{0, -PositionLimit - 1}; });
    }) && !rejected([&] {
        projectGraph(graph, [](const auto&, Index, Size) { return Position{PositionLimit, -PositionLimit}; });
    }), "límite de coordenadas inclusivo");

#ifdef AEDAV_WITH_VTK
    const auto vtk = toVTK(projected);
    check(vtkDirectedGraph::SafeDownCast(vtk) == nullptr &&
          vtk->GetNumberOfVertices() == 3 && vtk->GetNumberOfEdges() == 1, "grafo VTK no dirigido");
    auto* ids = vtkStringArray::SafeDownCast(vtk->GetVertexData()->GetAbstractArray("Identifier"));
    auto* weights = vtkStringArray::SafeDownCast(vtk->GetEdgeData()->GetAbstractArray("Weight"));
    check(ids && beta && ids->GetValue(*beta) == "v-β" && weights &&
          weights->GetValue(0) == "125", "atributos conservados en VTK");
    const auto one = toVTK(single);
    auto* refs = vtkTypeInt64Array::SafeDownCast(one->GetVertexData()->GetAbstractArray("Ref"));
    check(one->GetNumberOfVertices() == 1 && refs && refs->GetValue(0) == -77, "Ref negativo VTK");
    check(toVTK(empty)->GetNumberOfVertices() == 0, "VTK vacío");
    GraphSceneData malformed;
    malformed.edges.push_back({3, 9, "1"});
    check(rejected([&] { (void) toVTK(malformed); }), "rechaza índices fuera de la proyección");
#endif
}

void path() {
    Net graph(GraphDirection::Directed);
    constexpr TX origin = -8, mid = 23, target = 901, island = 7, missing = -100;
    for (const auto id : {origin, mid, target, island}) graph.addVertex(id, "id");
    graph.addEdge(origin, mid, 2);
    graph.addEdge(mid, target, 3);
    graph.addEdge(origin, target, 99);
    graph.addEdge(mid, origin, 1);
    const auto found = AStarSearch::search(graph, origin, target);
    const RouteOverlay<Traits> overlay{origin, target, found};
    const auto data = projectGraph(graph, CircleLayout{}, &overlay);
    check(data.directed && found.cost == 5 && data.vertices.size() == 4 && data.edges.size() == 4,
          "proyección dirigida con ruta A*");
    Size highlighted{};
    for (Index i{}; i < data.edges.size(); ++i) {
        const auto& edge = data.edges[i].value();
        const auto& a = data.vertices[edge.source].value().id;
        const auto& b = data.vertices[edge.target].value().id;
        const bool expected = (a == "-8" && b == "23") || (a == "23" && b == "901");
        check(edge.route == expected, "solo transiciones consecutivas y sentido correcto");
        highlighted += edge.route;
    }
    check(highlighted == 2 && data.legend.find("Coste 5") != std::string::npos, "peso y estadísticas");
    const auto text = describe(data);
    check(text.find("arista -8 -> 23 peso=2 [ruta]") != std::string::npos &&
          text.find("arista 23 -> 901 peso=3 [ruta]") != std::string::npos &&
          text.find("arista -8 -> 901 peso=99\n") != std::string::npos &&
          text.find("id=-8 valor=id ref=0") != std::string::npos &&
          text.find("rol=origin") != std::string::npos && text.find("rol=destination") != std::string::npos,
          "descripción textual de la ruta sin VTK");

    const auto same = AStarSearch::search(graph, mid, mid);
    const RouteOverlay<Traits> coincident{mid, mid, same};
    const auto zero = projectGraph(graph, CircleLayout{}, &coincident);
    const auto middleIndex = indexOf(zero, "23");
    check(middleIndex && zero.vertices[*middleIndex].value().role == VertexRole::Both, "origen igual al destino");

    const auto unreachable = AStarSearch::search(graph, origin, island);
    const RouteOverlay<Traits> blocked{origin, island, unreachable};
    check(projectGraph(graph, CircleLayout{}, &blocked).legend.find("inalcanzable") != std::string::npos,
          "destino inalcanzable");
    const auto invalid = AStarSearch::search(graph, origin, missing);
    const RouteOverlay<Traits> wrong{origin, missing, invalid};
    check(projectGraph(graph, CircleLayout{}, &wrong).legend.find("destino inválido") != std::string::npos,
          "identificador inválido");

#ifdef AEDAV_WITH_VTK
    const auto vtk = toVTK(data);
    auto* roles = vtkStringArray::SafeDownCast(vtk->GetEdgeData()->GetAbstractArray("Role"));
    check(vtkDirectedGraph::SafeDownCast(vtk) && vtk->GetNumberOfEdges() == 4 && roles,
          "grafo VTK dirigido con atributos");
    if (roles) {
        for (Index index{}; index < data.edges.size(); ++index) {
            check(roles->GetValue(vtkId(index)) == (data.edges[index].value().route ? "path" : "normal"),
                  "roles de arista en VTK");
        }
    }
#endif
    auto badCost = AStarSearch::search(graph, origin, target);
    badCost.cost = 8;
    const RouteOverlay<Traits> badOverlay{origin, target, badCost};
    check(rejected([&] { projectGraph(graph, CircleLayout{}, &badOverlay); }), "coste de ruta incompatible");
    graph.removeEdge(mid, target);
    check(rejected([&] { projectGraph(graph, CircleLayout{}, &overlay); }), "ruta incompatible con otro estado");
}
}

TX main() {
#ifndef AEDAV_WITH_VTK
    std::cout << "omitido: atributos vtkGraph (compilar con VTK y AEDAV_WITH_VTK: make vtk-test)\n";
#endif
    layout();
    basic();
    path();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
