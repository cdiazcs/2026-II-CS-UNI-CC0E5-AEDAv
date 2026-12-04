#ifndef AEDAV_GRAPH_TEST_DIRECTORY_H
#define AEDAV_GRAPH_TEST_DIRECTORY_H

#include <chrono>
#include <filesystem>
#include "../types.h"

struct GraphTestDirectory {
    std::filesystem::path path;

    explicit GraphTestDirectory(const Char* test) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = std::filesystem::temp_directory_path();
        for (Size attempt{}; ; ++attempt) {
            path = root / (std::string("aedav-graph-") + test + "-" + std::to_string(stamp) +
                           "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(path)) break;
        }
    }
    ~GraphTestDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    GraphTestDirectory(const GraphTestDirectory&) = delete;
    GraphTestDirectory& operator=(const GraphTestDirectory&) = delete;
};

#endif
