#ifndef AEDAV_RTREE_PLAYBACK_H
#define AEDAV_RTREE_PLAYBACK_H

#include "rtree_scene_data.h"
#include "graph_scene_data.h"
#include "../utilities/side_by_side.h"
#include <filesystem>

namespace aedav::visual {

using SpatialTree = spatial::RTree<spatial::RTreeTraits<TX, std::string>>;
using SpatialEvent = spatial::RTreeEvent<SpatialBox>;
using SpatialTrace = spatial::RTreeRecorder<SpatialBox>;

struct SpatialFrame {
    RTreeSceneData scene;
    std::optional<SpatialEvent> event;
    std::optional<SpatialBox> incoming;
    std::string heading;
};

class RTreePlayback {
    SpatialTrace events;
    RTreeSceneData initial, result;
    SpatialObject incoming;
    Index cursor{};
    bool valid{};
public:
    RTreePlayback(SpatialTrace trace, RTreeSceneData before, RTreeSceneData after, SpatialObject object, bool checked);
    Index index() const { return cursor; }
    Size size() const { return events.events.size() + 1; }
    bool truncated() const { return events.truncated; }
    const SpatialTrace& trace() const { return events; }
    void seek(Index frame) { cursor = std::min(frame, size() - 1); }
    void jump(bool split);
    SpatialFrame frame() const;
};

bool spatialPageActive(const SpatialEvent& event, Index id);
std::string describeEvent(const SpatialEvent& event);
std::string boxText(const SpatialBox& box);
bool verifySpatialQuery(const RTreeSceneData& source, const SpatialBox& box, const SpatialTree::Result& matches);
struct SpatialMark { SpatialBox box; Char glyph; };
BaseVector<VectorAscTraits<SpatialMark>> spatialMarks(const SpatialFrame& frame, std::optional<Index> inspected = {});
std::vector<std::string> spatialRaster(const SpatialFrame& frame, Size width, Size height, std::optional<Index> inspected = {});
GraphSceneData spatialHierarchy(const SpatialFrame& frame, Size limit, std::optional<Index> inspected = {});

#ifdef AEDAV_WITH_VTK
void showRTreePlayback(RTreePlayback* playback, const SpatialFrame& current, bool hierarchy,
                       const std::filesystem::path& captureBase);
void exportRTreeFrame(const SpatialFrame& frame, bool hierarchy, const std::filesystem::path& path);
#endif

}

#endif
