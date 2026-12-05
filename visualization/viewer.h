/** @brief Visor VTK: una función por escena (grafo con A* y R-Tree) con leyenda, cámara encuadrada y salida PNG opcional. @file viewer.h @ingroup visualization */

#ifndef AEDAV_VIEWER_H
#define AEDAV_VIEWER_H

#ifdef AEDAV_WITH_VTK

#include "graph_scene_data.h"
#include "rtree_scene_data.h"
#include <filesystem>
#include <optional>
#include <string>

namespace aedav::visual {

class AStarPlayback;
void viewAStarPlayback(AStarPlayback& replay, const std::filesystem::path& output, bool pngOnly);

/** @brief Destino de la vista: PNG fuera de pantalla, o ventana interactiva (timed la cierra sola). */
struct ViewOptions {
    std::optional<std::filesystem::path> png;
    bool timed{};
};

/** @brief Muestra un grafo proyectado (con su ruta A* si la tiene) en una ventana titulada. */
void viewGraphScene(const GraphSceneData& data, const std::string& title, const ViewOptions& options = {});

/** @brief Muestra un R-Tree proyectado con regiones coloreadas por altura y la consulta resaltada. */
void viewRTreeScene(const RTreeSceneData& data, const ViewOptions& options = {});

}

#endif

#endif
