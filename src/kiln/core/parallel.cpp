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
    // Several of these can run at the same time, and share the cores.
    static std::atomic<int> spare =
        static_cast<int>(std::max(std::thread::hardware_concurrency(), 1u)) - 1;
    const int wanted = is_helping ? 0 : static_cast<int>(std::min<size_t>(count, 1024)) - 1;
    int helpers = 0;
    for (int free = spare; free > 0 && wanted > 0;) {
        helpers = std::min(free, wanted);
        if (spare.compare_exchange_weak(free, free - helpers)) break;
        helpers = 0;
    }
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
    threads.reserve(static_cast<size_t>(helpers));
    for (int i = 0; i < helpers; ++i) threads.emplace_back(help);
    help();
    for (std::thread& thread : threads) thread.join();
    spare += helpers;
}

}  // namespace kiln
