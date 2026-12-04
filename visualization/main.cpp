/** @brief Ejecutable aedav_vtk: abre o guarda en PNG la escena `--graph`, `--astar` o `--%rtree`. @file visualization/main.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "demo_scenes.h"
#include "viewer.h"

#include <iostream>
#include <string_view>
#include <vtkVersion.h>

namespace {

void usage() {
    std::cerr << "Uso: aedav_vtk --graph|--astar|--rtree [--png archivo.png | --interactive-smoke]\n";
}

}

TX main(TX argc, Char** argv) {
    using namespace aedav::visual;
    if (argc < 2) { usage(); return 2; }
    const std::string_view mode = argv[1];
    if (mode != "--graph" && mode != "--astar" && mode != "--rtree") { usage(); return 2; }
    ViewOptions options;
    if (argc == 4 && std::string_view(argv[2]) == "--png") options.png = argv[3];
    else if (argc == 3 && std::string_view(argv[2]) == "--interactive-smoke") options.timed = true;
    else if (argc != 2) { usage(); return 2; }

    try {
        std::cout << "VTK " << vtkVersion::GetVTKVersion() << '\n';
        if (mode == "--rtree") {
            const auto data = rtreeScene();
            std::cout << describe(data);
            viewRTreeScene(data, options);
        } else {
            const bool astar = mode == "--astar";
            const auto data = astar ? astarScene() : graphScene();
            std::cout << describe(data);
            viewGraphScene(data, astar ? "AEDAv | A*" : "AEDAv | Grafo", options);
        }
        if (options.png) std::cout << "PNG: " << options.png->string() << '\n';
        else std::cout << "Interacción VTK finalizada\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VTK: " << error.what() << '\n';
        return 1;
    }
}

#endif
