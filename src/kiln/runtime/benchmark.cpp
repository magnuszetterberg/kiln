#include "kiln/runtime/benchmark.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

#include "kiln/platform/memory.h"
#include "kiln/render/renderer.h"

namespace kiln {
namespace {

// Files are loaded, and light probes and histories fill up, before anything is measured.
constexpr uint32_t kWarmUp = 60;
constexpr double kNoise = 0.1;

std::string milliseconds(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f ms", value);
    return text;
}

// The time since the last call.
class StopWatch {
public:
    double lap() {
        const auto now = std::chrono::steady_clock::now();
        const double passed = std::chrono::duration<double, std::milli>(now - last_).count();
        last_ = now;
        return passed;
    }

private:
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

class Samples {
public:
    void add(double value) { values_.push_back(value); }

    double at(double share) const {
        if (values_.empty()) return 0.0;
        std::vector<double> sorted = values_;
        const auto place = sorted.begin() + static_cast<std::ptrdiff_t>(
                                                share * static_cast<double>(sorted.size() - 1));
        std::nth_element(sorted.begin(), place, sorted.end());
        return *place;
    }

    // The slowest of every `count`, in order.
    Json slowest_of(size_t count) const {
        Json list = Json::array();
        for (size_t i = 0; i < values_.size(); i += count) {
            const auto begin = values_.begin() + static_cast<std::ptrdiff_t>(i);
            const auto end =
                values_.begin() + static_cast<std::ptrdiff_t>(std::min(i + count, values_.size()));
            list.push_back(std::round(*std::max_element(begin, end) * 10.0) / 10.0);
        }
        return list;
    }

    Json describe() const {
        const auto rounded = [](double value) { return std::round(value * 1000.0) / 1000.0; };
        return {{"median", rounded(at(0.5))},
                {"p95", rounded(at(0.95))},
                {"slowest", rounded(at(1.0))}};
    }

private:
    std::vector<double> values_;
};

// Times are in milliseconds, and memory is in megabytes.
class Timeline {
public:
    explicit Timeline(std::ostream* out) : out_(out) {}

    void add(uint32_t frame, const std::vector<std::pair<const char*, double>>& numbers,
             const std::vector<PassTiming>& passes) {
        if (out_ == nullptr) return;
        if (frame == 0) {
            *out_ << "frame";
            for (const auto& [name, number] : numbers) *out_ << ',' << name;
            for (const PassTiming& pass : passes) *out_ << ",gpu " << pass.pass;
            for (const PassTiming& pass : passes) *out_ << ",cpu " << pass.pass;
            *out_ << '\n';
        }
        *out_ << frame;
        for (const auto& [name, number] : numbers) write(number);
        for (const PassTiming& pass : passes) write(static_cast<double>(pass.gpu_ms));
        for (const PassTiming& pass : passes) write(static_cast<double>(pass.cpu_ms));
        *out_ << '\n';
    }

private:
    void write(double number) {
        char text[32];
        std::snprintf(text, sizeof(text), ",%.3f", number);
        *out_ << text;
    }

    std::ostream* out_;
};

double megabytes(uint64_t bytes) {
    return static_cast<double>(bytes) / (1024.0 * 1024.0);
}

}  // namespace

Json run_benchmark(Simulation& simulation, const ProjectSettings& settings,
                   const std::filesystem::path& root, const InputScript& keys,
                   const BenchmarkOptions& options, Errors& errors) {
    const auto fail = [&](const Error& error) {
        errors.push_back(error);
        return Json();
    };
    const auto device = GpuDevice::create({options.gpu, false});
    if (!device.ok()) return fail(device.error());
    const auto renderer = Renderer::create(*device.value(), options.width, options.height,
                                           renderer_options(settings));
    if (!renderer.ok()) return fail(renderer.error());

    AssetCache assets(root, AssetCache::kRealTime);
    std::string loaded_scene;
    Timeline timeline(options.timeline);
    Samples simulate;
    Samples collect;
    Samples render;
    Samples cpu;
    Samples gpu;
    Samples triangles;
    std::vector<std::string> order;
    std::map<std::string, std::pair<Samples, Samples>> passes;  // CPU and GPU
    const glm::vec2 screen(
        picture_area(options.width, options.height, settings.picture_aspect).size);
    for (uint32_t frame = 0; frame < kWarmUp + options.frames; ++frame) {
        keys.apply(frame, simulation.input());
        StopWatch watch;
        simulation.step(errors);
        const double simulated = watch.lap();
        if (!errors.empty()) return {};
        // As in a window.
        assets.set_waits(simulation.scene() != loaded_scene);
        loaded_scene = simulation.scene();
        const RenderScene scene =
            extract_render_scene(simulation.world(), assets, simulation.ui(), screen, errors);
        const double collected = watch.lap();
        if (!errors.empty()) return {};
        renderer.value()->render(scene);
        const double rendered = watch.lap();
        simulation.take_log();
        // Waits for the GPU, so the next frame finds it idle.
        const std::vector<PassTiming> timings = renderer.value()->timings();
        const double shown = static_cast<double>(renderer.value()->shown_triangles());
        double total = 0.0;
        for (const PassTiming& timing : timings) total += static_cast<double>(timing.gpu_ms);
        if (options.timeline != nullptr) {
            timeline.add(frame,
                         {{"simulate", simulated},
                          {"collect", collected},
                          {"render", rendered},
                          {"cpu", simulated + collected + rendered},
                          {"gpu", total},
                          {"triangles", shown},
                          {"loading", static_cast<double>(assets.missing())},
                          {"entities", static_cast<double>(simulation.world().entities().size())},
                          {"memory", megabytes(used_memory())},
                          {"gpu_memory", megabytes(device.value()->used_memory())}},
                         timings);
        }
        if (frame < kWarmUp) continue;
        simulate.add(simulated);
        collect.add(collected);
        render.add(rendered);
        cpu.add(simulated + collected + rendered);
        triangles.add(shown);
        for (const PassTiming& timing : timings) {
            const auto [entry, added] = passes.try_emplace(timing.pass);
            if (added) order.push_back(timing.pass);
            entry->second.first.add(static_cast<double>(timing.cpu_ms));
            entry->second.second.add(static_cast<double>(timing.gpu_ms));
        }
        gpu.add(total);
    }

    const size_t second = static_cast<size_t>(settings.tick_rate);
    Json list = Json::object();
    for (const std::string& name : order) {
        const auto& [pass_cpu, pass_gpu] = passes.at(name);
        list[name] = {{"cpu", pass_cpu.describe()}, {"gpu", pass_gpu.describe()}};
    }
    return {
        {"scene", simulation.scene()},
        {"device", device.value()->info().name},
        {"size", {options.width, options.height}},
        {"frames", options.frames},
        {"gpu", gpu.describe()},
        {"cpu", cpu.describe()},
        {"cpu_parts",
         {{"simulate", simulate.describe()},
          {"collect", collect.describe()},
          {"render", render.describe()}}},
        {"triangles", triangles.at(0.5)},
        {"slowest_by_second", {{"gpu", gpu.slowest_of(second)}, {"cpu", cpu.slowest_of(second)}}},
        {"passes", std::move(list)}};
}

void check_budget(const Json& result, double budget, Errors& errors) {
    for (const char* name : {"cpu", "gpu"}) {
        const double time = result[name]["p95"];
        if (time <= budget) continue;
        errors.push_back({"the slowest frames need " + milliseconds(time) + " of the " +
                              std::string(name) + ", but the budget is " + milliseconds(budget),
                          std::string(name) == "gpu"
                              ? "look for the most expensive pass, or lower render_scale"
                              : "look at cpu_parts"});
    }
}

void check_baseline(const Json& result, const Json& baseline, double share, Errors& errors) {
    for (const char* name : {"scene", "device", "size"}) {
        if (baseline.value(name, Json()) == result[name]) continue;
        errors.push_back({std::string("the baseline has a different ") + name,
                          "delete the file to make a new one"});
        return;
    }
    const auto compare = [&](const std::string& what, const Json& now, const Json& before) {
        const double time = now["median"];
        const double old = before.value("median", time);
        if (time <= old * (1.0 + share) || time - old <= kNoise) return;
        errors.push_back({what + " takes " + milliseconds(time) + ", up from " + milliseconds(old),
                          "make it faster, or delete the baseline if this is intended"});
    };
    compare("the CPU", result["cpu"], baseline.value("cpu", Json::object()));
    compare("the GPU", result["gpu"], baseline.value("gpu", Json::object()));
    const Json old_passes = baseline.value("passes", Json::object());
    for (const auto& pass : result["passes"].items()) {
        if (!old_passes.contains(pass.key())) continue;
        compare("the GPU pass " + pass.key(), pass.value()["gpu"],
                old_passes[pass.key()].value("gpu", Json::object()));
    }
}

}  // namespace kiln
