#ifndef AEDAV_STUDIO_VIEWS_H
#define AEDAV_STUDIO_VIEWS_H

#include "studio_session.h"
#include <vector>

namespace aedav::studio {

using Lines = std::vector<std::string>;

struct ProgressLine {
    std::string title;
    Size completed{}, total{};
};

struct Preview {
    Lines diagram, detail;
    std::vector<Lines> metrics;
    std::optional<std::pair<Size, Size>> matches;
    Lines file{};
    std::vector<Lines> results{};
    Lines comparison{};
    Lines comparisonFallback{};
    bool compare{};
    Lines inspector{};
    std::vector<Lines> matrix{}, comparisonTable{};
    std::vector<ProgressLine> progress{};
};

Preview preview(Index workspace);
Message execute(Index workspace, const Operation& operation);

}

#endif
