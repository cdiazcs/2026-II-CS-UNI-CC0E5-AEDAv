/** @brief Ventana VTK reutilizable: renderer, interactor, cámara paralela, rótulos y captura PNG. @file vtk_scene.h @ingroup visualization */

#ifndef AEDAV_VTK_SCENE_H
#define AEDAV_VTK_SCENE_H

#ifdef AEDAV_WITH_VTK

#include "vtk_bridge.h"
#include <filesystem>
#include <functional>
#include <string_view>
#include <stdexcept>
#include <string>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>

class vtkProp;

namespace aedav::visual {

// Permite distinguir un backend sin ventana de un error durante la visualización.
class VTKInteractiveUnavailable : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/** @brief Posee la ventana, el renderer y el interactor; usar desde el hilo de la interfaz. */
class VTKScene {
public:
    explicit VTKScene(const std::string& title);
    VTKScene(const VTKScene&) = delete;
    VTKScene& operator=(const VTKScene&) = delete;

    /** @brief Agrega un actor o rótulo a la escena. */
    void add(vtkProp* prop);
    void clearActors();
    /** @brief Encuadra la cámara paralela sobre todos los actores con un margen. */
    void fit();
    /** @brief Abre la ventana interactiva; con timed se cierra sola tras 700 ms. */
    void show(bool timed = false);
    enum class Key { Pass, Handled, Close };
    void showControlled(const std::function<Key(std::string_view)>& key, const std::function<bool()>& tick);
    /** @brief Renderiza fuera de pantalla, guarda el PNG y verifica que no esté vacío. */
    void writePNG(const std::filesystem::path& path, bool replace = true);
    /** @brief Rótulo fijo en píxeles de pantalla (leyendas y títulos). */
    void caption(const std::string& text, Tone tone, TX x, TX y, TX size);
    /** @brief Rótulo anclado a un punto de mundo, desplazado en píxeles. */
    void tag(Point3 anchor, const std::string& text, Tone tone, TX size, TX dx, TX dy);

private:
    void showImpl(bool timed, const std::function<Key(std::string_view)>& key, const std::function<bool()>& tick);
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkRenderWindow> window;
    vtkSmartPointer<vtkRenderWindowInteractor> interactor;
};

}

#endif

#endif
