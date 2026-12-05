#ifndef AEDAV_RTREE_TRACE_H
#define AEDAV_RTREE_TRACE_H

#include "../../geometry/rectangle.h"
#include "../vector.h"

namespace spatial {

enum class RTreeStep {
    Start, Visit, Candidate, Choose, Leaf, Insert, Overflow, SeedPair, Seeds, Evaluate,
    Assign, Minimum, Split, Adjust, Page, Child, Record, Root, Done, Failed, QueryPage, QueryPruned
};
enum class RTreeReason { First, Growth, Area, Occupancy, Minimum };

template <typename Box>
struct RTreeEvent {
    RTreeStep step{};
    Index page{}, other{}, entry{};
    Box first{}, second{}, box{};
    Area left{}, right{}, score{};
    Size count{}, countB{}, level{};
    bool leaf{}, selected{};
    RTreeReason reason{};
};

// El observador recibe valores prestados durante la llamada y no debe reentrar en el árbol.
template <typename Box>
class RTreeObserver {
public:
    virtual ~RTreeObserver() = default;
    virtual void event(const RTreeEvent<Box>& value) = 0;
};

template <typename Box>
class RTreeRecorder : public RTreeObserver<Box> {
    Size limit;
public:
    BaseVector<VectorAscTraits<RTreeEvent<Box>>> events;
    bool truncated{};
    explicit RTreeRecorder(Size maxEvents) : limit(maxEvents) {}
    void event(const RTreeEvent<Box>& value) noexcept override {
        if (truncated) return;
        if (events.size() >= limit) { truncated = true; return; }
        try { events.push_back(value); }
        catch (...) { truncated = true; }
    }
};

}

#endif
