#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

namespace kiln {

// Does work next to the rest of the program, such as loading files. The destructor waits for what
// has begun, and drops the rest.
class Background {
public:
    Background() = default;
    ~Background();
    Background(const Background&) = delete;
    Background& operator=(const Background&) = delete;

    template <typename Work>
    std::future<std::invoke_result_t<Work>> run(Work work) {
        // Functions must be copied, which tasks cannot be.
        const auto task =
            std::make_shared<std::packaged_task<std::invoke_result_t<Work>()>>(std::move(work));
        std::future<std::invoke_result_t<Work>> result = task->get_future();
        add([task] { (*task)(); });
        return result;
    }

private:
    void add(std::function<void()> job);
    void help();

    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::function<void()>> jobs_;
    size_t idle_ = 0;
    bool stops_ = false;
    std::vector<std::thread> threads_;  // only as many as were needed at once
};

template <typename T>
bool is_ready(const std::future<T>& result) {
    return result.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

}  // namespace kiln
