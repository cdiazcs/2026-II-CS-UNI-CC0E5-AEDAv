/** @brief Implementación de VTKScene: ventana, cámara, rótulos y PNG verificado. @file vtk_scene.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "vtk_scene.h"

#include <stdexcept>

#include <vtkBillboardTextActor3D.h>
#include <vtkCamera.h>
#include <vtkCommand.h>
#include <vtkErrorCode.h>
#include <vtkImageData.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkNew.h>
#include <vtkOpenGLRenderWindow.h>
#include <vtkPNGReader.h>
#include <vtkPNGWriter.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkWindowToImageFilter.h>

namespace aedav::visual {

VTKScene::VTKScene(const std::string& title)
    : renderer(vtkSmartPointer<vtkRenderer>::New()),
      window(vtkSmartPointer<vtkRenderWindow>::New()),
      interactor(vtkSmartPointer<vtkRenderWindowInteractor>::New()) {
    window->AddRenderer(renderer);
    window->SetWindowName(title.c_str());
    window->SetSize(1120, 760);
    renderer->SetBackground(ratio(65, 1000), ratio(100, 1000), ratio(160, 1000));
    renderer->GetActiveCamera()->ParallelProjectionOn();
}

void VTKScene::add(vtkProp* prop) { renderer->AddViewProp(prop); }

void VTKScene::fit() {
    renderer->ResetCamera();
    renderer->GetActiveCamera()->Zoom(ratio(85, 100));
    renderer->ResetCameraClippingRange();
}

void VTKScene::show(bool timed) {
#ifdef __linux__
    if (!window->IsA("vtkXOpenGLRenderWindow") && !window->IsA("vtkSDL2OpenGLRenderWindow"))
        throw std::runtime_error("El backend VTK activo es offscreen. Use --png o una sesión gráfica X11");
#endif
    vtkNew<vtkInteractorStyleTrackballCamera> style;
    interactor->SetRenderWindow(window);
    interactor->SetInteractorStyle(style);
    fit();
    interactor->Initialize();
    window->Render();
    if (timed) {
        interactor->AddObserver(vtkCommand::TimerEvent, interactor.GetPointer(),
                                &vtkRenderWindowInteractor::TerminateApp);
        if (interactor->CreateOneShotTimer(700) == 0)
            throw std::runtime_error("No se pudo crear el temporizador de la ventana VTK");
    }
    interactor->Start();
}

void VTKScene::writePNG(const std::filesystem::path& path) {
    window->ShowWindowOff();
    window->UseOffScreenBuffersOn();
    fit();
    window->Render();
    auto* glWindow = vtkOpenGLRenderWindow::SafeDownCast(window);
    if (!glWindow || !glWindow->SupportsOpenGL())
        throw std::runtime_error("VTK no obtuvo un contexto OpenGL funcional");

    vtkNew<vtkWindowToImageFilter> capture;
    capture->SetInput(window);
    capture->ReadFrontBufferOff();
    capture->Update();

    vtkNew<vtkPNGWriter> writer;
    writer->SetInputConnection(capture->GetOutputPort());
    writer->SetFileName(path.string().c_str());
    writer->Write();
    if (writer->GetErrorCode() != vtkErrorCode::NoError)
        throw std::runtime_error("VTK no pudo guardar el PNG");

    vtkNew<vtkPNGReader> reader;
    if (!reader->CanReadFile(path.string().c_str()))
        throw std::runtime_error("El resultado no es un PNG legible");
    reader->SetFileName(path.string().c_str());
    reader->Update();
    auto* image = reader->GetOutput();
    const auto* expected = window->GetSize();
    const auto* dimensions = image->GetDimensions();
    VTKReal range[2]{};
    image->GetScalarRange(range);
    if (dimensions[0] != expected[0] || dimensions[1] != expected[1] || range[0] == range[1])
        throw std::runtime_error("La captura VTK está vacía o tiene dimensiones incorrectas");
}

void VTKScene::caption(const std::string& text, Tone tone, TX x, TX y, TX size) {
    vtkNew<vtkTextActor> actor;
    actor->SetInput(text.c_str());
    actor->SetPosition(x, y);
    auto* style = actor->GetTextProperty();
    style->SetFontSize(size);
    paint(*style, tone);
    style->ShadowOn();
    add(actor);
}

void VTKScene::tag(Point3 anchor, const std::string& text, Tone tone, TX size, TX dx, TX dy) {
    vtkNew<vtkBillboardTextActor3D> actor;
    actor->SetInput(text.c_str());
    actor->SetPosition(anchor.x, anchor.y, anchor.z);
    actor->SetDisplayOffset(dx, dy);
    auto* style = actor->GetTextProperty();
    style->SetFontSize(size);
    style->SetFontFamilyToArial();
    paint(*style, tone);
    style->ShadowOn();
    add(actor);
}

}

#endif
