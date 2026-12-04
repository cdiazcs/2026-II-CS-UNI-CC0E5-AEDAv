/** @brief Traduce GraphSceneData a un vtkGraph con atributos Identifier, Value, Ref, Role y Weight. @file graph_vtk_adapter.h @ingroup visualization */

#ifndef AEDAV_GRAPH_VTK_ADAPTER_H
#define AEDAV_GRAPH_VTK_ADAPTER_H

#ifdef AEDAV_WITH_VTK

#include "graph_scene_data.h"
#include "vtk_bridge.h"
#include <vtkGraph.h>
#include <vtkSmartPointer.h>

namespace aedav::visual {

/** @brief Traduce los índices y atributos de la proyección a un grafo VTK propietario. */
[[nodiscard]] vtkSmartPointer<vtkGraph> toVTK(const GraphSceneData& data);

}

#endif

#endif
