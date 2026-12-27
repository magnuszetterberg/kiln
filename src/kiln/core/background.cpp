#include "kiln/core/background.h"

#include <algorithm>
#include <utility>

#include "kiln/platform/thread.h"

namespace kiln {

Background::~Background() {
    {
        const std::lock_guard lock(mutex_);
        stops_ = true;
        jobs_.clear();
    }
    changed_.notify_all();
    for (std::thread& thread : threads_) thread.join();
}

void Background::add(std::function<void()> job) {
    // The game itself needs some cores too.
    const size_t most = std::max(std::thread::hardware_concurrency() / 2, 1u);
    {
        const std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
        if (jobs_.size() > idle_ && threads_.size() < most) {
            threads_.emplace_back([this] { help(); });
        }
    }
    changed_.notify_one();
}

void Background::help() {
    lower_thread_priority();
    std::unique_lock lock(mutex_);
    while (true) {
        ++idle_;
        changed_.wait(lock, [&] { return stops_ || !jobs_.empty(); });
        --idle_;
        if (stops_) return;
        const std::function<void()> job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        job();
        lock.lock();
    }
}

}  // namespace kiln
