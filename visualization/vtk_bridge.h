/** @brief Frontera con los tipos de VTK: real VTK, ids, tonos en milésimas y conversiones hacia y desde TX. @file vtk_bridge.h @ingroup visualization */

#ifndef AEDAV_VTK_BRIDGE_H
#define AEDAV_VTK_BRIDGE_H

#ifdef AEDAV_WITH_VTK

#include "rtree_scene_data.h"
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vtkDataSet.h>
#include <vtkType.h>

namespace aedav::visual {

using VTKReal = vtkTypeFloat64; // Real de la API de VTK; no sale de los adaptadores.
using VTKId = vtkIdType;        // Índice de VTK; se traduce a Index en la frontera.

/** @brief Color RGB en milésimas (0..1000), entero en el lado del proyecto. */
struct Tone {
    TX red{}, green{}, blue{};
};

/** @brief Punto 3D en reales de VTK, solo para cálculos de dibujo dentro de los adaptadores. */
struct Point3 {
    VTKReal x{}, y{}, z{};
};

/** @brief Convierte un entero del proyecto al real de la API de VTK. */
inline VTKReal real(TXX value) { return as<VTKReal>(value); }

/** @brief Cociente num/den como real de VTK (milésimas, décimas de píxel, opacidades). */
inline VTKReal ratio(TXX num, TXX den) { return real(num) / real(den); }

/** @brief Redondea un real de VTK al entero del proyecto más cercano. */
inline TXX rounded(VTKReal value) { return std::llround(value); }

/** @brief Posición de mundo entera como punto de VTK en el plano z = 0. */
inline Point3 point(TX x, TX y) { return {real(x), real(y), 0}; }

/** @brief Índice del proyecto como id de VTK, con verificación de rango. */
inline VTKId vtkId(Index index) {
    if (!std::in_range<VTKId>(index)) throw std::length_error("Índice fuera del rango vtkIdType");
    return as<VTKId>(index);
}

/** @brief Aplica un tono a cualquier propiedad de VTK con SetColor(r, g, b). */
inline void paint(auto& property, Tone tone) {
    property.SetColor(ratio(tone.red, 1000), ratio(tone.green, 1000), ratio(tone.blue, 1000));
}

/** @brief Caja XY de un conjunto de datos VTK redondeada a coordenadas TX de escena. */
inline SpatialBox planarBounds(vtkDataSet& data) {
    const auto* bounds = data.GetBounds();
    return {as<TX>(rounded(bounds[0])), as<TX>(rounded(bounds[2])),
            as<TX>(rounded(bounds[1])), as<TX>(rounded(bounds[3]))};
}

}

#endif

#endif
