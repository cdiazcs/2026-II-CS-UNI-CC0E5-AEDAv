#include "../visualization/demo_scenes.h"
#include <iostream>

TX main() {
    using namespace aedav::visual;
    Size checks{}, failures{};
    const auto check = [&](bool pass, const Char* message) {
        ++checks;
        if (!pass) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
    };
    const auto graph = graphScene();
    check(graph.directed && graph.vertices.size() == 6 && graph.edges.size() == 5 &&
          describe(graph).find("arista D -> F peso=5") != std::string::npos, "escena de grafo dirigido");

    const auto route = astarScene();
    Size routeEdges{}, routeVertices{};
    for (Index i{}; i < route.edges.size(); ++i) routeEdges += route.edges[i].value().route;
    for (Index i{}; i < route.vertices.size(); ++i) routeVertices += route.vertices[i].value().role != VertexRole::Normal;
    check(!route.directed && route.vertices.size() == 20 && routeEdges == 8 && routeVertices == 9 &&
          route.legend.find("Coste 8") != std::string::npos, "escena A*: 8 aristas y 9 vértices de ruta");
    bool grid = true;
    for (Index i{}; i < route.vertices.size(); ++i) {
        const auto& p = route.vertices[i].value().position;
        grid &= p.x % 100 == 0 && p.y % 100 == 0 && p.x >= 0 && p.x <= 400 && p.y <= 0 && p.y >= -300;
    }
    check(grid, "cuadrícula entera de paso 100");

    const auto spatial = rtreeScene();
    const auto text = describe(spatial);
    check(spatial.objects.size() == 15 && spatial.height >= 3 && spatial.hits == 2 &&
          text.find("consulta [-2,-2 → 4,4] | coincidencias 2") != std::string::npos, "escena R-Tree");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
