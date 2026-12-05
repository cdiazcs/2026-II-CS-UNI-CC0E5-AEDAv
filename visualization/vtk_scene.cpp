/** @brief Implementación de VTKScene: ventana, cámara, rótulos y PNG verificado. @file vtk_scene.cpp @ingroup visualization */

#ifdef AEDAV_WITH_VTK

#include "vtk_scene.h"
#include "../utilities/persistence/file_persistence.h"

#include <stdexcept>
#include <exception>
#include <vtkCallbackCommand.h>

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
#include <vtkUnsignedCharArray.h>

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

void VTKScene::clearActors() { renderer->RemoveAllViewProps(); }

void VTKScene::fit() {
    renderer->ResetCamera();
    renderer->GetActiveCamera()->Zoom(ratio(85, 100));
    renderer->ResetCameraClippingRange();
}

void VTKScene::show(bool timed) { showImpl(timed, {}, {}); }

void VTKScene::showControlled(const std::function<Key(std::string_view)>& key, const std::function<bool()>& tick) {
    showImpl(false, key, tick);
}

void VTKScene::showImpl(bool timed, const std::function<Key(std::string_view)>& key,
                        const std::function<bool()>& tick) {
#ifdef __linux__
    if (!window->IsA("vtkXOpenGLRenderWindow") && !window->IsA("vtkSDL2OpenGLRenderWindow"))
        throw VTKInteractiveUnavailable("El backend VTK activo es offscreen. Use --png o una sesión gráfica X11");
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
    std::exception_ptr error;
    vtkNew<vtkCallbackCommand> observer;
    struct Controls {
        const std::function<Key(std::string_view)>& key;
        const std::function<bool()>& tick;
        vtkCallbackCommand& observer;
        std::exception_ptr& error;
        bool handled{};
    } controls{key, tick, *observer, error};
    // Retira los callbacks antes de destruir el estado local que utilizan.
    struct PlaybackRegistration {
        vtkRenderWindowInteractor& input;
        vtkCallbackCommand& observer;
        TX timer{};
        ~PlaybackRegistration() {
            input.RemoveObserver(&observer);
            if (timer) input.DestroyTimer(timer);
        }
    } registration{*interactor, *observer};
    if (key || tick) {
        observer->SetClientData(&controls);
        observer->SetCallback([](vtkObject* sender, std::make_unsigned_t<decltype(std::declval<vtkObject&>().AddObserver(vtkCommand::NoEvent, std::declval<vtkCommand*>()))> event, void* opaque, void*) {
            auto* control = reinterpret_cast<Controls*>(opaque);
            auto* input = vtkRenderWindowInteractor::SafeDownCast(sender);
            control->observer.AbortFlagOff();
            try {
                if (event == vtkCommand::KeyPressEvent && control->key) {
                    const auto* symbol = input->GetKeySym();
                    const auto result = control->key(symbol ? symbol : "");
                    control->handled = result != Key::Pass;
                    if (control->handled) {
                        control->observer.AbortFlagOn();
                        if (result == Key::Close) input->TerminateApp();
                        else input->Render();
                    }
                } else if (event == vtkCommand::CharEvent && control->handled) {
                    control->observer.AbortFlagOn();
                    control->handled = false;
                } else if (event == vtkCommand::TimerEvent && control->tick && control->tick()) input->Render();
            } catch (...) {
                control->error = std::current_exception();
                input->TerminateApp();
            }
        });
        interactor->AddObserver(vtkCommand::KeyPressEvent, observer, 1);
        interactor->AddObserver(vtkCommand::CharEvent, observer, 1);
        interactor->AddObserver(vtkCommand::TimerEvent, observer, 1);
        if (tick) {
            registration.timer = interactor->CreateRepeatingTimer(25);
            if (!registration.timer) throw std::runtime_error("Temporizador de reproducción no disponible");
        }
    }
    interactor->Start();
    if (error) std::rethrow_exception(error);
}

void VTKScene::writePNG(const std::filesystem::path& path, bool replace) {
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
    writer->WriteToMemoryOn();
    writer->Write();
    if (writer->GetErrorCode() != vtkErrorCode::NoError || !writer->GetResult() || !writer->GetResult()->GetSize())
        throw std::runtime_error("VTK no pudo guardar el PNG");

    vtkNew<vtkPNGReader> reader;
    const auto* bytes = writer->GetResult()->GetPointer(0);
    const auto length = writer->GetResult()->GetNumberOfValues();
    reader->SetMemoryBuffer(bytes);
    reader->SetMemoryBufferLength(length);
    reader->Update();
    auto* image = reader->GetOutput();
    const auto* expected = window->GetSize();
    const auto* dimensions = image->GetDimensions();
    VTKReal range[2]{};
    image->GetScalarRange(range);
    if (dimensions[0] != expected[0] || dimensions[1] != expected[1] || range[0] == range[1])
        throw std::runtime_error("La captura VTK está vacía o tiene dimensiones incorrectas");

    // Publica la imagen validada con la misma política de archivos nuevos del Studio.
    const std::string_view png(reinterpret_cast<const Char*>(bytes), as<Size>(length));
    const auto saved = replace ? FilePersistence::save(png, path) : FilePersistence::saveNew(png, path);
    if (!saved) throw std::runtime_error("No se pudo publicar el PNG: " +
        (saved.error ? saved.error.message() : std::string("error de escritura")));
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
