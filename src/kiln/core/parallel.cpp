#include "kiln/core/parallel.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace kiln {
namespace {

// Whether this thread already does a part of something.
thread_local bool is_helping = false;

}  // namespace

void parallel_for(size_t count, const std::function<void(size_t)>& work) {
    const size_t cores = std::max(std::thread::hardware_concurrency(), 1u);
    const size_t helpers = is_helping ? 0 : std::min(cores, count) - std::min<size_t>(count, 1);
    if (helpers == 0) {
        for (size_t i = 0; i < count; ++i) work(i);
        return;
    }
    std::atomic<size_t> next = 0;
    const auto help = [&] {
        is_helping = true;
        for (size_t i = next++; i < count; i = next++) work(i);
        is_helping = false;
    };
    std::vector<std::thread> threads;
    threads.reserve(helpers);
    for (size_t i = 0; i < helpers; ++i) threads.emplace_back(help);
    help();
    for (std::thread& thread : threads) thread.join();
}

}  // namespace kiln
