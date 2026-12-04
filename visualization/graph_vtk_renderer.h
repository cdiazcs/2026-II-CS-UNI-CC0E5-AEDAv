/** @brief Dibuja un vtkGraph proyectado: aristas, flechas, ruta A* resaltada, rótulos y leyenda. @file graph_vtk_renderer.h @ingroup visualization */

#ifndef AEDAV_GRAPH_VTK_RENDERER_H
#define AEDAV_GRAPH_VTK_RENDERER_H

#ifdef AEDAV_WITH_VTK

#include <string>

class vtkGraph;

namespace aedav::visual {
class VTKScene;

/** @brief Materializa la geometría, rótulos, estilos por rol y la leyenda de una proyección VTK. */
void addGraphActors(VTKScene& scene, vtkGraph& graph, const std::string& legend);

}

#endif

#endif
