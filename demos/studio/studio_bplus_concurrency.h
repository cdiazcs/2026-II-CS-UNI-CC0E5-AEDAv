#ifndef AEDAV_STUDIO_BPLUS_CONCURRENCY_H
#define AEDAV_STUDIO_BPLUS_CONCURRENCY_H

#include "studio_concurrency.h"
#include "../../containers/trees/bplus_tree.h"
#include <filesystem>

namespace aedav::studio {

using ConcurrentTree = BPlusTree<BPlusAscTraits<TX>>;

enum class Scenario : Size { Disjoint, Shared, Readers, Mixed, Remove, Persistence };

struct ConcurrentConfig {
    Scenario scenario = Scenario::Disjoint;
    Size workers = 4, operations = 256, seed = 17, readerPercent = 50, order = 4, repetitions = 3;
};

struct ConcurrentResult {
    WorkReport work;
    std::unique_ptr<ConcurrentTree> tree;
    std::chrono::nanoseconds totalElapsed{};
    bool invariants{}, equivalent{};
    Size readers{}, writers{}, archives{}, intermediateArchives{};
    bool passed() const { return !work.cancelled && work.count(Outcome::Error) == 0 && invariants && equivalent; }
};

using TreeObserver = std::function<bool(const WorkReport&, const ConcurrentTree&)>;

std::string_view scenarioName(Scenario scenario);
bool validConfig(const ConcurrentConfig& config);
ConcurrentResult runConcurrent(const ConcurrentConfig& config, const std::filesystem::path& directory = {},
                               const TreeObserver& observer = {});

}

#endif
