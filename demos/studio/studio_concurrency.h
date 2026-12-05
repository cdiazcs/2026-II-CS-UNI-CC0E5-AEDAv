#ifndef AEDAV_STUDIO_CONCURRENCY_H
#define AEDAV_STUDIO_CONCURRENCY_H

#include "../../types.h"
#include <chrono>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace aedav::studio {

enum Outcome : Size { Inserted, Removed, Queried, Archived, Rejected, Error, Count };

struct WorkPlan {
    Size operations{};
    std::string_view role;
};

struct WorkerReport {
    WorkPlan plan;
    Size attempted{}, completed{};
    Size outcomes[Outcome::Count]{};

    Size count(Outcome outcome) const { return outcomes[outcome]; }
};

struct WorkReport {
    std::vector<WorkerReport> workers;
    std::chrono::nanoseconds elapsed{};
    bool cancelled{};

    Size attempted() const;
    Size completed() const;
    Size count(Outcome outcome) const;
};

using WorkItem = std::function<Outcome(Index, Index)>;
using WorkObserver = std::function<bool(const WorkReport&)>;

WorkReport runWorkers(std::span<const WorkPlan> plan, const WorkItem& work, const WorkObserver& observer = {});

}

#endif
