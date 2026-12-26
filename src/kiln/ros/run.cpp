#include <algorithm>

#include "kiln/ros/node.h"

namespace kiln {

void run_with_ros(RosNode& node, Simulation& simulation, int tick_rate, uint32_t max_ticks,
                  const std::function<void(const std::string&)>& log, Errors& errors) {
    using Clock = std::chrono::steady_clock;
    const auto tick =
        std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / tick_rate));
    const auto done = [&] {
        return !errors.empty() || node.quit() || simulation.scripts().quit() ||
               (max_ticks > 0 && simulation.tick() >= max_ticks);
    };
    Clock::time_point next = Clock::now();
    while (!done()) {
        const Clock::time_point now = Clock::now();
        if (node.paused()) {
            node.serve(std::chrono::milliseconds(100), errors);
            next = Clock::now();
        } else if (now < next) {
            node.serve(std::chrono::duration_cast<std::chrono::microseconds>(next - now), errors);
        } else {
            node.serve(std::chrono::microseconds(0), errors);
            if (done() || node.paused()) continue;
            node.step(errors);
            // Gets back on time after a slow tick, but slows down if all of them are slow.
            next = std::max(next + tick, now - tick * 5);
        }
        for (const std::string& line : simulation.take_log()) log(line);
        for (const std::string& line : node.take_messages()) log(line);
    }
    for (const std::string& line : simulation.take_log()) log(line);
}

}  // namespace kiln
