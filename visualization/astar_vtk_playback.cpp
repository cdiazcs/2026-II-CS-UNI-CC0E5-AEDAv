#ifdef AEDAV_WITH_VTK

#include "astar_playback.h"
#include "graph_vtk_adapter.h"
#include "graph_vtk_renderer.h"
#include "viewer.h"
#include "vtk_scene.h"
#include <chrono>
#include <vtkActor.h>
#include <vtkNew.h>
#include <vtkCellArray.h>
#include <vtkCoordinate.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

namespace aedav::visual {
namespace {

struct Layer {
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> cells;
    vtkNew<vtkPolyData> geometry;
    vtkNew<vtkPolyDataMapper> mapper;
    vtkNew<vtkActor> actor;

    void attach(VTKScene& scene, Tone color, bool lines) {
        geometry->SetPoints(points);
        if (lines) geometry->SetLines(cells);
        else geometry->SetVerts(cells);
        mapper->SetInputData(geometry);
        actor->SetMapper(mapper);
        paint(*actor->GetProperty(), color);
        actor->GetProperty()->SetPointSize(17);
        actor->GetProperty()->SetLineWidth(6);
        scene.add(actor);
    }

    void reset() { points->Reset(); cells->Reset(); }
    VTKId point(Position p) { return points->InsertNextPoint(real(p.x), real(p.y), ratio(4, 10)); }
    void vertex(Position p) { const auto id = point(p); cells->InsertNextCell(1, &id); }
    void line(Position a, Position b) { const VTKId ids[]{point(a), point(b)}; cells->InsertNextCell(2, ids); }
    void update() { points->Modified(); cells->Modified(); geometry->Modified(); }
};

class TraceActors {
    Layer pending, expanded, current, origin, destination, route, examined, path;
    vtkNew<vtkTextActor> caption;
public:
    TraceActors(VTKScene& scene, const GraphSceneData& base) {
        const auto graph = toVTK(base);
        addGraphActors(scene, *graph, "");
        pending.attach(scene, {220, 470, 1000}, false);
        expanded.attach(scene, {480, 500, 560}, false);
        current.attach(scene, {1000, 820, 100}, false);
        origin.attach(scene, {260, 950, 520}, false);
        destination.attach(scene, {1000, 380, 300}, false);
        route.attach(scene, {260, 950, 520}, false);
        examined.attach(scene, {930, 300, 990}, true);
        path.attach(scene, {260, 950, 520}, true);
        caption->GetPositionCoordinate()->SetCoordinateSystemToNormalizedViewport();
        caption->SetPosition(ratio(2, 100), ratio(98, 100));
        caption->GetTextProperty()->SetVerticalJustificationToTop();
        caption->GetTextProperty()->SetFontSize(16);
        paint(*caption->GetTextProperty(), {940, 950, 980});
        scene.add(caption);
    }

    void update(const TraceFrame& frame) {
        const std::array layers{&pending, &expanded, &current, &origin, &destination, &route, &examined, &path};
        for (auto* layer : layers) layer->reset();
        for (const auto& entry : frame.scene.vertices) {
            const auto& v = entry.value();
            switch (v.role) {
                case VertexRole::Pending: pending.vertex(v.position); break;
                case VertexRole::Expanded: expanded.vertex(v.position); break;
                case VertexRole::Current: current.vertex(v.position); break;
                case VertexRole::Origin:
                case VertexRole::Both: origin.vertex(v.position); break;
                case VertexRole::Destination: destination.vertex(v.position); break;
                case VertexRole::Route: route.vertex(v.position); break;
                case VertexRole::Normal: break;
            }
        }
        for (const auto& item : frame.scene.edges) {
            const auto& e = item.value();
            if (e.route || e.examined) (e.route ? path : examined).line(
                frame.scene.vertices[e.source].value().position, frame.scene.vertices[e.target].value().position);
        }
        for (auto* layer : layers) layer->update();
        const auto text = frame.heading + "\nEspacio/←/→ · P pausa · R/Home/End · +/- velocidad · S PNG · Q/Esc";
        caption->SetInput(text.c_str());
    }
};

void saveFrame(const AStarPlayback& playback, const std::filesystem::path& path) {
    VTKScene scene("AEDAv | A*");
    TraceActors actors(scene, playback.graphScene());
    actors.update(playback.frame());
    scene.writePNG(path, false);
}

}

void viewAStarPlayback(AStarPlayback& playback, const std::filesystem::path& path, bool pngOnly) {
    if (pngOnly) { saveFrame(playback, path); return; }
    using Clock = std::chrono::steady_clock;
    VTKScene scene("AEDAv | Traza A*");
    TraceActors actors(scene, playback.graphScene());
    actors.update(playback.frame());
    bool playing{};
    auto interval = std::chrono::milliseconds(250);
    auto deadline = Clock::now() + interval;
    Size captures{};
    scene.showControlled([&](std::string_view key) {
        using Key = VTKScene::Key;
        if (key == "q" || key == "Q" || key == "Escape") return Key::Close;
        if (key == "p" || key == "P") { playing = !playing; deadline = Clock::now() + interval; }
        else if (key == "Left") { if (playback.index()) playback.seek(playback.index() - 1); }
        else if (key == "Right" || key == "space") playback.seek(playback.index() + 1);
        else if (key == "Home" || key == "r" || key == "R") { playing = false; playback.seek(0); }
        else if (key == "End") { playing = false; playback.seek(playback.trace().size()); }
        else if (key == "plus" || key == "equal" || key == "KP_Add") interval = std::max(std::chrono::milliseconds(40), interval - std::chrono::milliseconds(50));
        else if (key == "minus" || key == "KP_Subtract") interval = std::min(std::chrono::milliseconds(3000), interval + std::chrono::milliseconds(50));
        else if (key == "s" || key == "S") {
            auto target = path.parent_path() / (path.stem().string() + "-" + std::to_string(++captures) + ".png");
            saveFrame(playback, target);
        } else return Key::Pass;
        actors.update(playback.frame());
        return Key::Handled;
    }, [&] {
        if (!playing || Clock::now() < deadline) return false;
        deadline = Clock::now() + interval;
        if (playback.index() + 1 >= playback.trace().size()) { playing = false; return false; }
        playback.seek(playback.index() + 1);
        actors.update(playback.frame());
        return true;
    });
}

}

#endif
