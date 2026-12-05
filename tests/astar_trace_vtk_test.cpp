#include "../types.h"
#ifdef AEDAV_WITH_VTK
#include "../visualization/astar_playback.h"
#include "../visualization/viewer.h"
#include "../visualization/graph_vtk_adapter.h"
#include <vtkStringArray.h>
#include <vtkDataSetAttributes.h>
#include <fstream>
#include <chrono>
#include <iostream>

TX main() {
    using namespace aedav::visual;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = root / ("aedav-trace-vtk-" + std::to_string(stamp));
    if (!fs::create_directory(dir)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code error; fs::remove_all(path, error); }
    } cleanup{dir};
    AStarPlayback replay(makeClassicSearchGrid(), TraceHeuristic::Manhattan);
    const auto first = dir / "first.png";
    const auto middle = dir / "middle.png";
    const auto last = dir / "last.png";
    const auto failure = dir / "failure.png";
    const auto relaxation = dir / "relaxation.png";
    const auto goal = dir / "goal.png";
    viewAStarPlayback(replay, first, true);
    replay.expansion(true);
    viewAStarPlayback(replay, middle, true);
    const auto event = [&](AStarEventKind kind) {
        for (Index i{}; i < replay.trace().size(); ++i)
            if (replay.trace()[i].kind == kind) { replay.seek(i); return true; }
        return false;
    };
    if (!event(AStarEventKind::Relaxed)) return 1;
    const auto active = replay.frame();
    const auto activeGraph = toVTK(active.scene);
    auto* edgeRoles = vtkStringArray::SafeDownCast(activeGraph->GetEdgeData()->GetAbstractArray("Role"));
    bool marked{};
    if (edgeRoles) for (VTKId i{}; i < activeGraph->GetNumberOfEdges(); ++i) marked |= edgeRoles->GetValue(i) == "examined";
    if (!marked) return 1;
    viewAStarPlayback(replay, relaxation, true);
    if (!event(AStarEventKind::Goal)) return 1;
    viewAStarPlayback(replay, goal, true);
    replay.seek(replay.trace().size());
    viewAStarPlayback(replay, last, true);
    const auto restored = replay.frame();
    const auto vtk = toVTK(restored.scene);
    auto* roles = vtkStringArray::SafeDownCast(vtk->GetEdgeData()->GetAbstractArray("Role"));
    if (!roles || vtk->GetNumberOfVertices() != as<decltype(vtk->GetNumberOfVertices())>(restored.scene.vertices.size())) return 1;
    Size routeEdges{};
    for (VTKId i{}; i < vtk->GetNumberOfEdges(); ++i) routeEdges += roles->GetValue(i) == "path";
    if (routeEdges != 8) return 1;
    replay.seek(0);
    replay.seek(replay.trace().size());
    if (restored.heading != replay.frame().heading || !restored.path) return 1;
    AStarPlayback blocked(makeSearchGrid(6, 5, 20, 17, 1, false), TraceHeuristic::Zero);
    blocked.seek(blocked.trace().size());
    viewAStarPlayback(blocked, failure, true);
    const auto contents = [](const fs::path& path) {
        std::ifstream input(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<Char>(input), {});
    };
    bool protectedPath{};
    try { viewAStarPlayback(replay, first, true); }
    catch (const std::runtime_error&) { protectedPath = true; }
    if (!protectedPath || contents(first) == contents(middle) || contents(middle) == contents(last) ||
        contents(last) == contents(failure) || contents(relaxation) == contents(goal) || contents(goal) == contents(last)) return 1;
    std::cout << "Seis PNG distintos, retorno al mismo fotograma y protección de destino.\n";
    return 0;
}
#else
#include <iostream>
TX main() { std::cout << "omitido: esta prueba requiere VTK y un contexto OpenGL\n"; return 77; }
#endif
