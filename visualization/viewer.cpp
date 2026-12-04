/** @brief Implementación del visor: compone actores sobre VTKScene y elige PNG o ventana. @file viewer.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "viewer.h"
#include "graph_vtk_adapter.h"
#include "graph_vtk_renderer.h"
#include "rtree_vtk_adapter.h"
#include "vtk_scene.h"

namespace aedav::visual {
namespace {

void present(VTKScene& scene, const ViewOptions& options) {
    if (options.png) scene.writePNG(*options.png);
    else scene.show(options.timed);
}

}

void viewGraphScene(const GraphSceneData& data, const std::string& title, const ViewOptions& options) {
    VTKScene scene(title);
    const auto graph = toVTK(data);
    addGraphActors(scene, *graph, data.legend);
    present(scene, options);
}

void viewRTreeScene(const RTreeSceneData& data, const ViewOptions& options) {
    VTKScene scene("AEDAv | R-Tree");
    addRTreeActors(scene, data);
    present(scene, options);
}

}

#endif
