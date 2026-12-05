#include "studio_views.h"
#include "studio_persistence.h"
#include "studio_graph.h"
#include "../../demos.h"
#include "../../containers/trees/bplus_tree_validator.h"
#include "../../utilities/layouts/bplus_tree_layout.h"
#include "../../utilities/side_by_side.h"
#include "../../visualization/demo_scenes.h"
#include "../../visualization/viewer.h"
#ifdef AEDAV_WITH_VTK
#include "../../visualization/vtk_scene.h"
#endif

namespace aedav::studio {
namespace {

using namespace aedav::visual;

Lines linesOf(const std::string& text) {
    std::istringstream input(text);
    Lines lines;
    for (std::string line; std::getline(input, line);) lines.push_back(std::move(line));
    return lines;
}

Preview bplus() {
    BPlusTree<BPlusAscTraits<TX>> tree(4);
    for (TX key : {10, 20, 30, 40, 50, 60}) tree.insert(key, key / 10);
    if (const auto error = validateBPlusTree(tree); !error.empty()) throw std::logic_error(error);
    const auto layout = BPlusTreeLayout(30)(tree);
    Lines pages{"* camino de búsqueda de 30", "I: página interna | H: hoja"};
    for (const auto& item : layout.nodes) pages.push_back(item.value().label);
    return {console_lines(layout), std::move(pages),
            {{"Registros", std::to_string(tree.size())}, {"Páginas", std::to_string(layout.nodes.size())},
             {"Altura", std::to_string(tree.height())}}, {}};
}

Preview graph() {
    SessionFiles files;
    return makeGraphLab(files)->view();
}

using SpatialTraits = spatial::RTreeTraits<TX, std::string>;
using SpatialTree = spatial::RTree<SpatialTraits>;
constexpr SpatialTraits::Box Region{0, 0, 4, 4};

SpatialTree spatialExample() {
    SpatialTree tree(3);
    tree.insert({0, 0, 2, 2}, "A");
    tree.insert({4, 1, 7, 2}, "B");
    tree.insert({2, 2, 5, 5}, "C");
    tree.insert({8, 6, 9, 7}, "D");
    return tree;
}

Preview rtree() {
    const auto tree = spatialExample();
    const auto data = projectRTree(tree, Region);
    const auto splits = tree.statistics();
    return {{}, linesOf(describe(data)),
            {{"Altura", std::to_string(data.height)}, {"Páginas", std::to_string(data.regions.size())},
             {"Objetos", std::to_string(data.objects.size())}, {"Divisiones de raíz", std::to_string(splits.rootSplits)}},
            std::pair{data.hits, data.objects.size()}};
}

Message spatialOperation(Action action) {
    const auto tree = spatialExample();
    const auto validation = spatial::validateRTree(tree);
    if (!validation) return {Status::Fail, validation.error};
    if (action == Action::Insert) {
        return {validation.records == 4 ? Status::Pass : Status::Fail,
                "Registros validados: " + std::to_string(validation.records)};
    }
    if (action == Action::Split) {
        const auto stats = tree.statistics();
        return {stats.rootSplits && validation.height > 1 ? Status::Pass : Status::Fail,
                "Divisiones de raíz: " + std::to_string(stats.rootSplits) +
                " | páginas resultantes: " + std::to_string(validation.pages)};
    }
    const auto scene = projectRTree(tree, Region);
    Lines selected;
    for (const auto& object : scene.objects)
        if (object.value().selected) selected.push_back(object.value().value);
    std::ranges::sort(selected);
    std::string names;
    for (const auto& name : selected) {
        if (!names.empty()) names += ", ";
        names += name;
    }
    return {selected == Lines{"A", "B", "C"} ? Status::Pass : Status::Fail,
            "Coincidencias: " + std::to_string(scene.hits) + " — " + names};
}

Message runDemo(bool (*demo)()) {
    std::ostringstream capture;
    bool ok{};
    {
        // Redirige la salida de la demo solo mientras se ejecuta.
        struct Restore {
            std::streambuf* original;
            ~Restore() { std::cout.rdbuf(original); }
        } restore{std::cout.rdbuf(capture.rdbuf())};
        ok = demo();
    }

    std::string summary;
    for (const auto& line : rasterize_console(capture.str(), false)) {
        const auto first = line.find_first_not_of(' ');
        if (first == std::string::npos) continue;
        if (!summary.empty()) summary += '\n';
        summary += line.substr(first);
    }
    return {ok ? Status::Pass : Status::Fail, std::move(summary)};
}

}

Preview preview(Index workspace) {
    if (Workspaces.at(workspace).id == "containers") {
        SessionFiles files;
        return makeContainerLab(files)->view();
    }
    constexpr std::array builders{bplus, bplus, graph, rtree};
    return builders.at(workspace)();
}

Message execute(Index workspace, const Operation& operation) {
    if (operation.pending) return {Status::Pending, "La integración de esta operación está pendiente."};
    switch (operation.action) {
        case Action::Insert:
        case Action::Split:
        case Action::Query: return spatialOperation(operation.action);
        case Action::VTK:
#ifdef AEDAV_WITH_VTK
            try {
                if (Workspaces[workspace].id == "rtree") viewRTreeScene(rtreeScene());
                else viewGraphScene(graphScene(), "AEDAv | Grafo");
            } catch (const VTKInteractiveUnavailable& error) {
                return {Status::Skip, error.what()};
            }
            return {Status::Pass, "Visor VTK cerrado."};
#else
            (void)workspace;
            return {Status::Skip, "VTK no disponible. Compile con make vtk."};
#endif
        default: throw std::logic_error("Operación sin integración");
    }
}

}
