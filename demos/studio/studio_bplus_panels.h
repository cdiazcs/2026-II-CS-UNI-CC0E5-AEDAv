#ifndef AEDAV_STUDIO_BPLUS_PANELS_H
#define AEDAV_STUDIO_BPLUS_PANELS_H

#include "studio_bplus_concurrency.h"
#include "studio_views.h"

namespace aedav::studio {

struct BenchmarkSample {
    std::chrono::nanoseconds elapsed{};
    bool passed{}, cancelled{};
};

void appendWorkerMetrics(Preview& view, const WorkReport& report, bool finalReport);
Message benchmarkTable(Size operations, Size repetitions, Preview& panel,
                       const std::function<BenchmarkSample(Size)>& run);

bool readConfig(std::string_view input, ConcurrentConfig& config);
Preview concurrencyPanel(const ConcurrentConfig& config, const WorkReport* work = nullptr,
                         const ConcurrentTree* tree = nullptr, const ConcurrentResult* result = nullptr);
Message concurrencyBenchmark(ConcurrentConfig config, Preview& panel, const TreeObserver& observer = {});
Preview bplusDocumentation(Index topic);

}

#endif
