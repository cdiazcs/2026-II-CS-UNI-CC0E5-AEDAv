#ifndef AEDAV_STUDIO_ASTAR_H
#define AEDAV_STUDIO_ASTAR_H

#include "studio_graph.h"
#include "../../visualization/astar_playback.h"

namespace aedav::studio {

class AStarLab : public WorkspaceLab {
    SessionFiles& files;
    const GraphWorkspace& workspace;
    std::unique_ptr<aedav::visual::AStarPlayback> playback;
    aedav::visual::SearchInput input;
    aedav::visual::TraceHeuristic mode = aedav::visual::TraceHeuristic::Zero;
    std::optional<Size> version;
    std::optional<Preview> benchmark;
    Index exports{};
    TXX rebuildMicros{};
    Size limit = 5000, delay = 250;
    bool playing = false;
    Message lastSearch{Status::Info, {}};

    Message search();
    void current();

public:
    explicit AStarLab(SessionFiles& files, const GraphWorkspace& graph, bool classic);
    Preview view() const override;
    Message execute(Action action, std::string_view argument) override;
    const Message& searchStatus() const { return lastSearch; }
    bool isPlaying() const { return playing; }
    Size interval() const { return delay; }
    void pause() { playing = false; }
};

Message astarBenchmark(const aedav::visual::SearchInput& input, Size repetitions, Size limit, Preview& panel);

}

#endif
