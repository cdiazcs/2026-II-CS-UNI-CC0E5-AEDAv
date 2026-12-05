#ifdef AEDAV_WITH_VTK

#include "rtree_playback.h"
#include "rtree_vtk_adapter.h"
#include "graph_vtk_adapter.h"
#include "graph_vtk_renderer.h"
#include "vtk_scene.h"
#include <chrono>

namespace aedav::visual {
namespace {

void draw(VTKScene& scene, const SpatialFrame& frame, bool hierarchy, std::string_view position = {}) {
    scene.clearActors();
    if (hierarchy) {
        const auto graph = spatialHierarchy(frame, 160);
        if (!graph.vertices.empty()) {
            const auto display = toVTK(graph);
            addGraphActors(scene, *display, "Jerarquía R-Tree");
        }
    } else addSpatialFrameActors(scene, frame);
    // Conserva rótulos cortos para el visor y las exportaciones.
    constexpr Tone text{930, 960, 1000};
    const auto summary = "R-Tree · altura " + std::to_string(frame.scene.height) + " · registros " +
        std::to_string(frame.scene.objects.size()) + " · páginas " + std::to_string(frame.scene.regions.size()) +
        (frame.scene.hasQuery ? " · coincidencias " + std::to_string(frame.scene.hits) : "") + " · " + std::string(position);
    scene.caption(summary, text, 12, 112, 15);
    scene.caption(frame.heading, text, 12, 83, frame.heading.size() > 100 ? 11 : 15);
    if (frame.incoming) scene.caption("Rectángulo nuevo " + boxText(*frame.incoming), {1000, 820, 350}, 12, 58, 14);
    scene.caption("Espacio/flechas · P pausa · Home/End/R · +/- · L vista · S PNG · Q/Esc", text, 12, 12, 13);
}

}

void exportRTreeFrame(const SpatialFrame& frame, bool hierarchy, const std::filesystem::path& path) {
    VTKScene scene("AEDAv | R-Tree");
    draw(scene, frame, hierarchy);
    scene.writePNG(path, false);
}

void showRTreePlayback(RTreePlayback* playback, const SpatialFrame& current, bool hierarchy,
                       const std::filesystem::path& captureBase) {
    using Clock = std::chrono::steady_clock;
    using Key = VTKScene::Key;
    VTKScene scene("AEDAv | Laboratorio R-Tree");
    bool playing{};
    Size captures{};
    auto interval = std::chrono::milliseconds(350);
    auto deadline = Clock::now() + interval;
    const auto frame = [&] { return playback ? playback->frame() : current; };
    const auto redraw = [&] {
        const auto position = playback ? std::to_string(playback->index()) + "/" +
            std::to_string(playback->size() - 1) + (playback->truncated() ? " · parcial" : "") : "";
        draw(scene, frame(), hierarchy, position);
    };
    redraw();
    scene.showControlled([&](std::string_view key) {
        if (key == "q" || key == "Q" || key == "Escape") return Key::Close;
        if (key == "l" || key == "L") { hierarchy = !hierarchy; redraw(); scene.fit(); return Key::Handled; }
        if (key == "s" || key == "S") {
            const auto path = captureBase.parent_path() /
                (captureBase.stem().string() + "-" + std::to_string(++captures) + ".png");
            exportRTreeFrame(frame(), hierarchy, path);
            return Key::Handled;
        }
        if (!playback) return Key::Pass;
        const auto i = playback->index();
        if (key == "p" || key == "P") {
            playing = !playing;
            if (playing && i + 1 == playback->size()) playback->seek(0);
            deadline = Clock::now() + interval;
        } else if (key == "Left") { if (i) playback->seek(i - 1); }
        else if (key == "Right" || key == "space") playback->seek(i + 1);
        else if (key == "Home" || key == "r" || key == "R") { playing = false; playback->seek(0); }
        else if (key == "End") { playing = false; playback->seek(playback->size() - 1); }
        else if (key == "plus" || key == "equal" || key == "KP_Add")
            interval = std::max(std::chrono::milliseconds(40), interval - std::chrono::milliseconds(50));
        else if (key == "minus" || key == "KP_Subtract")
            interval = std::min(std::chrono::milliseconds(3000), interval + std::chrono::milliseconds(50));
        else return Key::Pass;
        redraw();
        return Key::Handled;
    }, [&] {
        if (!playing || Clock::now() < deadline) return false;
        deadline = Clock::now() + interval;
        playing = playback->index() + 1 < playback->size();
        if (!playing) return false;
        playback->seek(playback->index() + 1);
        redraw();
        return true;
    });
}

}

#endif
