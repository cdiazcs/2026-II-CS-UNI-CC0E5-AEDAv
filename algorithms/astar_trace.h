#ifndef AEDAV_ASTAR_TRACE_H
#define AEDAV_ASTAR_TRACE_H

#include "astar_result.h"
#include <string>

enum class AStarEventKind {
    Started, Discovered, Popped, Expanded, Examined, Relaxed, Rejected, Stale, Reopened, Goal, Path, Failed, Completed
};

struct NoAStarObserver {};

template <typename Id, typename Cost>
struct AStarEvent {
    AStarEventKind kind{};
    std::optional<Id> vertex{}, neighbor{}, predecessor{};
    std::optional<Cost> weight{}, oldG{}, g{}, h{}, f{};
    std::optional<Size> heap{};
    std::string reason{};
    std::optional<AStarStatus> status{};
};

template <typename Id, typename Cost>
class AStarTrace {
    Size limit;
    Size observed{};
    BaseVector<VectorAscTraits<AStarEvent<Id, Cost>>> events;

public:
    explicit AStarTrace(Size limit = 5000) : limit(limit) {}

    void operator()(AStarEvent<Id, Cost> event) {
        ++observed;
        if (events.size() < limit) events.push_back(std::move(event));
    }

    Size size() const { return events.size(); }
    Size total() const { return observed; }
    bool partial() const { return size() < observed; }
    const AStarEvent<Id, Cost>& operator[](Index index) const { return events[index].value(); }
};

#endif
