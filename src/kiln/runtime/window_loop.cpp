#include "kiln/runtime/window_loop.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>

#include "kiln/audio/mixer.h"
#include "kiln/core/json.h"
#include "kiln/core/text.h"
#include "kiln/platform/window.h"
#include "kiln/render/presenter.h"
#include "kiln/render/renderer.h"

namespace kiln {

void run_in_window(Simulation& simulation, const ProjectSettings& settings,
                   const std::filesystem::path& root, const WindowOptions& options,
                   const std::function<void(const std::string&)>& log, Errors& errors) {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const auto window = Window::create(settings.name, static_cast<uint32_t>(settings.width),
                                       static_cast<uint32_t>(settings.height));
    if (!window.ok()) return errors.push_back(window.error());
    GpuDeviceOptions device_options;
    device_options.device_name = options.gpu;
    device_options.window_extensions = Window::vulkan_extensions();
    const auto device = GpuDevice::create(device_options);
    if (!device.ok()) return errors.push_back(device.error());
    const auto presenter = Presenter::create(*device.value(), *window.value());
    if (!presenter.ok()) return errors.push_back(presenter.error());

    Mixer mixer;
    const auto speakers = Speakers::open(mixer);
    if (!speakers.ok()) log(to_string(speakers.error()));

    const std::filesystem::path save_file =
        options.save_file.empty() ? root / "save.json" : options.save_file;
    if (std::filesystem::exists(save_file)) {
        const Result<JsonDocument> saved = load_json(save_file);
        if (saved.ok() && saved.value().root.is_object()) {
            simulation.scripts().set_saved(saved.value().root);
        } else {
            log("save.json is damaged, so the game starts without it");
        }
    }

    AssetCache assets(root);
    std::unique_ptr<Renderer> renderer;
    Window::Size rendered_size;
    const Seconds tick_length(1.0 / settings.tick_rate);
    // After a long pause, such as the window being dragged, the game slows down instead of jumping.
    const Seconds max_catch_up = tick_length * 5;
    Seconds pending = tick_length;
    Clock::time_point last = Clock::now();
    bool finished = false;
    while (!finished && errors.empty() && !window.value()->should_close()) {
        window.value()->poll(simulation.input());
        const Clock::time_point now = Clock::now();
        pending = std::min(pending + Seconds(now - last), max_catch_up);
        last = now;
        for (; pending >= tick_length && !finished && errors.empty(); pending -= tick_length) {
            simulation.step(errors);
            mixer.sync(simulation.audio());
            finished = simulation.scripts().quit() ||
                       (options.max_ticks > 0 && simulation.tick() >= options.max_ticks);
        }
        for (const std::string& line : simulation.take_log()) log(line);
        if (const std::optional<Json> saved = simulation.scripts().take_saved()) {
            if (const auto error = write_file(save_file, saved->dump(2) + "\n")) {
                log(to_string(*error));
            }
        }
        if (!errors.empty()) break;

        const Window::Size size = window.value()->size();
        if (size.width == 0 || size.height == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        if (!renderer || size != rendered_size) {
            renderer.reset();
            auto created = Renderer::create(*device.value(), size.width, size.height,
                                            renderer_options(settings));
            if (!created.ok()) return errors.push_back(created.error());
            renderer = std::move(created.value());
            rendered_size = size;
        }
        // Shows the moment that is as far between the last two ticks as the clock is.
        simulation.world().set_blend(static_cast<float>(std::min(pending / tick_length, 1.0)));
        const RenderScene scene = extract_render_scene(
            simulation.world(), assets, simulation.ui(),
            {static_cast<float>(size.width), static_cast<float>(size.height)}, errors);
        simulation.world().set_blend(1.0f);
        for (const std::string& line : assets.take_messages()) log(line);
        if (!errors.empty()) break;
        renderer->render(scene);
        if (auto error = presenter.value()->present(renderer->final_image())) {
            errors.push_back(*error);
        }
    }
}

}  // namespace kiln
