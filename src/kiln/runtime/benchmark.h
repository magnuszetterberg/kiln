#pragma once

#include <filesystem>
#include <ostream>
#include <string>

#include "kiln/core/json.h"
#include "kiln/sim/input.h"
#include "kiln/sim/simulation.h"

namespace kiln {

struct BenchmarkOptions {
    std::string gpu;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t frames = 300;
    // Gets one line of comma-separated numbers for each frame, also for those of the warm-up. Null
    // if nobody wants them.
    std::ostream* timeline = nullptr;
};

// Plays a game without a window, one tick for each frame, and measures what the frames cost.
// Returns the time of everything in milliseconds: "median" is the usual cost, and "p95" is
// exceeded by one frame in twenty.
Json run_benchmark(Simulation& simulation, const ProjectSettings& settings,
                   const std::filesystem::path& root, const InputScript& keys,
                   const BenchmarkOptions& options, Errors& errors);

// Adds an error for the CPU and for the GPU if their p95 is over this many milliseconds.
void check_budget(const Json& result, double budget, Errors& errors);

// Compares with an earlier result of the same GPU, size, and scene, and adds an error for each
// median that has grown by more than this share. Differences below 0.1 ms are noise.
void check_baseline(const Json& result, const Json& baseline, double share, Errors& errors);

}  // namespace kiln
