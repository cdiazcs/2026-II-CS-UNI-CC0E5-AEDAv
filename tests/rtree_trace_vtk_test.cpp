#include "../types.h"
#ifdef AEDAV_WITH_VTK
#include "../visualization/rtree_playback.h"
#include "../visualization/rtree_vtk_adapter.h"
#include "../visualization/graph_vtk_adapter.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>

TX main() {
    using namespace aedav::visual;
    using spatial::RTreeStep;
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::temp_directory_path() / ("aedav-rtree-frames-" + std::to_string(stamp));
    if (!fs::create_directory(dir)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code error; fs::remove_all(path, error); }
    } cleanup{dir};
    SpatialTree tree(3, 2);
    std::set<std::string> images;
    const auto save = [&](const SpatialFrame& frame, bool hierarchy = false) {
        const auto path = dir / (std::to_string(images.size()) + ".png");
        exportRTreeFrame(frame, hierarchy, path);
        std::ifstream input(path, std::ios::binary);
        const std::string bytes(std::istreambuf_iterator<Char>(input), {});
        return bytes.starts_with("\211PNG\r\n\032\n") && images.insert(bytes).second;
    };
    std::set steps{RTreeStep::Candidate, RTreeStep::SeedPair, RTreeStep::Seeds, RTreeStep::Assign, RTreeStep::Split, RTreeStep::Adjust, RTreeStep::Root};
    for (Index i{}; i < 10 && (!steps.empty() || i <= 3); ++i) {
        const auto x = as<TX>(i) * 11;
        const SpatialBox box{x, -x, x + 6, -x + 3};
        auto before = captureRTree(tree);
        SpatialTrace trace(2000);
        tree.insert(box, "objeto", as<Ref>(i), trace);
        RTreePlayback playback(std::move(trace), std::move(before), captureRTree(tree),
                               {i, 0, box, "objeto", as<Ref>(i)}, bool(spatial::validateRTree(tree)));
        if (i == 3 && !save(playback.frame())) return 1;
        for (Index j{1}; j < playback.size(); ++j) {
            playback.seek(j);
            const auto& e = playback.trace().events[j - 1].value();
            if (e.step == RTreeStep::Root && !e.other) continue;
            if (steps.erase(e.step)) {
                const auto frame = playback.frame();
                if (!save(frame)) return 1;
                playback.seek(0);
                playback.seek(j);
                if (playback.frame().heading != frame.heading) return 1;
            }
        }
        if (i == 3 && !save(playback.frame())) return 1;
    }
    auto scene = projectRTree(tree, {0,-1,0,0});
    if (!steps.empty() || scene.hits != 1 || spatialGeometry(scene, SpatialLayer::Match)->GetNumberOfCells() != 1 ||
        spatialGeometry(scene, SpatialLayer::Query)->GetNumberOfCells() != 1) return 1;
    SpatialFrame query{std::move(scene), {}, {}, "Consulta"};
    const auto graph = spatialHierarchy(query, 100);
    const auto vtk = toVTK(graph);
    if (graph.vertices.size() != query.scene.regions.size() + query.scene.objects.size() ||
        as<Size>(vtk->GetNumberOfEdges()) + 1 != graph.vertices.size() || !save(query) || !save(query, true)) return 1;
    bool protectedPath{};
    try { exportRTreeFrame(query, false, dir / "0.png"); }
    catch (const std::runtime_error&) { protectedPath = true; }
    if (!protectedPath) return 1;
    std::cout << images.size() << " PNG distintos; consulta, jerarquía, retroceso y destino verificados.\n";
    return 0;
}
#else
#include <iostream>
TX main() { std::cout << "Omitido: se requiere VTK con renderizado OpenGL.\n"; return 77; }
#endif
