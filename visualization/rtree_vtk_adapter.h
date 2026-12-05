/** @brief Capas vtkPolyData del R-Tree (regiones por profundidad, objetos, coincidencias, consulta) y su composición. @file rtree_vtk_adapter.h @ingroup visualization */

#ifndef AEDAV_RTREE_VTK_ADAPTER_H
#define AEDAV_RTREE_VTK_ADAPTER_H

#ifdef AEDAV_WITH_VTK

#include "rtree_scene_data.h"
#include "vtk_bridge.h"
#include <vtkPolyData.h>
#include <vtkSmartPointer.h>

namespace aedav::visual {
class VTKScene;
struct SpatialFrame;

enum class SpatialLayer { Region, Object, Match, Query };

/** @brief Genera una capa de regiones de una profundidad, objetos, coincidencias o la consulta. */
vtkSmartPointer<vtkPolyData> spatialGeometry(const RTreeSceneData& data, SpatialLayer layer, Size depth = 0);

/** @brief Tono de una región según su altura sobre las hojas: raíz, niveles internos y hojas. */
Tone regionTone(const RTreeSceneData& data, Size depth);

/** @brief Compone regiones coloreadas por altura, objetos, consulta, rótulos y leyenda. */
void addRTreeActors(VTKScene& scene, const RTreeSceneData& data);
void addSpatialFrameActors(VTKScene& scene, const SpatialFrame& frame);

}

#endif

#endif
