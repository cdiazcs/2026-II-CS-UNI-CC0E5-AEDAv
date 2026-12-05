#ifndef AEDAV_STUDIO_RTREE_H
#define AEDAV_STUDIO_RTREE_H

#include "studio_persistence.h"
#include "studio_views.h"
#include "../../visualization/rtree_playback.h"

namespace aedav::studio {

class RTreeLab {
    SessionFiles& files;
    visual::SpatialTree tree;
    std::optional<visual::RTreePlayback> playback;
    std::optional<visual::SpatialFrame> queryFrame;
    std::optional<Index> inspected;
    std::optional<Lines> benchmark;
    Lines queryDetails;
    Size intervalMs{350}, captureLimit{4096}, evaluations{}, updates{}, pngCount{};
    Size lastCandidates{}, lastUpdates{}, lastMicros{};
    bool valid{true}, playing{}, showLive{};
    Index layout{2};
    void insert(const visual::SpatialBox& box, std::string value, Ref ref);
    visual::SpatialFrame current() const;
public:
    explicit RTreeLab(SessionFiles& paths) : files(paths) {}
    Preview view(Size width, bool colors) const;
    Lines prompts(Action action) const;
    Message execute(Action action, std::string_view argument);
    void pause() { playing = false; }
    bool isPlaying() const { return playing; }
    Size interval() const { return intervalMs; }
};

Message spatialBenchmark(std::string_view argument, Lines& output);

}

#endif
