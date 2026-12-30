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
#include "kiln/ros/node.h"
#include "kiln/runtime/debug_overlay.h"
#include "kiln/runtime/mouse_path.h"
#include "kiln/runtime/session.h"
#include "kiln/runtime/statistics.h"
#include "kiln/runtime/work_meter.h"
#include "kiln/scene/view_keys.h"

namespace kiln {
namespace {

glm::mat4 game_camera(const World& world) {
    const Entity camera = main_camera(world);
    return world.alive(camera) ? world.world_matrix(camera) : glm::mat4(1.0f);
}

}  // namespace

void run_in_window(Simulation& simulation, const ProjectSettings& settings,
                   const std::filesystem::path& root, const WindowOptions& options,
                   const std::function<void(const std::string&)>& log, Errors& errors) {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const auto window = Window::create(settings.name, static_cast<uint32_t>(settings.width),
                                       static_cast<uint32_t>(settings.height));
    if (!window.ok()) return errors.push_back(window.error());
    window.value()->set_capture_mouse(settings.capture_mouse);
    window.value()->set_mouse(settings.mouse_sensitivity, settings.raw_mouse);
    NamesByName keys = view_keys(settings);
    window.value()->set_fullscreen_keys(keys["fullscreen"]);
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

    AssetCache assets(root, AssetCache::kRealTime);
    std::string loaded_scene;  // that nothing is missing in
    DebugOverlay overlay(settings, device.value()->info().wireframe);
    MousePath mouse(settings.mouse_smoothing);
    DebugOverlay::Times times;
    const auto milliseconds_since = [](Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    };
    std::unique_ptr<Renderer> renderer;
    WorkMeter meter;
    Statistics statistics(settings);
    Window::Size rendered_size;
    const Seconds tick_length(1.0 / settings.tick_rate);
    // After a long pause, such as the window being dragged, the game slows down instead of jumping.
    const Seconds max_catch_up = tick_length * 5;
    Seconds pending = tick_length;
    Clock::time_point last = Clock::now();
    Clock::time_point checked = last;  // for changed files
    bool finished = false;
    // With a session, a mistake in a script stops the game until it is corrected.
    const auto stop_for_mistake = [&] {
        if (options.session == nullptr || errors.empty()) return;
        for (const Error& error : errors) log(to_string(error));
        options.session->stop_for(errors);
        pending = Seconds(0);
    };
    while (!finished && errors.empty() && !window.value()->should_close()) {
        window.value()->poll(overlay.input(simulation.input()));
        const Clock::time_point now = Clock::now();
        const float passed = std::chrono::duration<float>(now - last).count();
        const double seconds = Seconds(now.time_since_epoch()).count();
        if (settings.capture_mouse) {
            mouse.add(seconds, overlay.input(simulation.input()).mouse(), !overlay.flying());
        }
        if (options.debug) {
            overlay.update(simulation.input(), game_camera(simulation.world()), passed);
        }
        pending = std::min(pending + Seconds(now - last), max_catch_up);
        last = now;
        if (Session* session = options.session) {
            session->serve(std::chrono::milliseconds(0));
            if (session->quit()) break;
            if (now - checked > std::chrono::milliseconds(500)) {
                checked = now;
                session->reload();
            }
            if (session->paused()) pending = Seconds(0);
        }
        if (RosNode* ros = options.ros) {
            ros->serve(std::chrono::microseconds(0), errors);
            if (ros->quit()) break;
            if (ros->paused()) pending = Seconds(0);
            for (const std::string& line : ros->take_messages()) log(line);
        }
        for (; pending >= tick_length && !finished && errors.empty(); pending -= tick_length) {
            // Whoever clicks on something needs the newest place, but looking around must be even.
            if (settings.capture_mouse) {
                simulation.input().move_mouse(
                    mouse.at(seconds - (pending - tick_length).count(), tick_length.count()));
            }
            if (options.ros != nullptr) {
                options.ros->step(errors);
            } else {
                simulation.step(errors);
            }
            stop_for_mistake();
            mixer.sync(simulation.audio());
            finished = simulation.scripts().quit() ||
                       (options.max_ticks > 0 && simulation.tick() >= options.max_ticks);
        }
        times.simulate = milliseconds_since(now);
        std::vector<std::string> lines = simulation.take_log();
        for (const std::string& line : lines) log(line);
        if (options.session != nullptr) options.session->add_log(std::move(lines));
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
        const Clock::time_point collecting = Clock::now();
        const PictureArea picture = picture_area(size.width, size.height, settings.picture_aspect);
        simulation.input().set_screen_corner(picture.corner);
        // A new scene begins complete. After that, nothing waits for files.
        assets.set_waits(simulation.scene() != loaded_scene);
        loaded_scene = simulation.scene();
        RenderScene scene =
            extract_render_scene(simulation.world(), assets, simulation.ui(), picture.size, errors);
        scene.frame_seconds = std::clamp(passed, 1.0f / 500.0f, 1.0f / 20.0f);
        simulation.world().set_blend(1.0f);
        for (const std::string& line : assets.take_messages()) log(line);
        if (options.session != nullptr && !errors.empty()) {
            if (options.session->paused()) {
                errors.clear();  // already reported
            } else {
                stop_for_mistake();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        if (!errors.empty()) break;
        const Clock::time_point drawing = Clock::now();
        times.collect = std::chrono::duration<double, std::milli>(drawing - collecting).count();
        if (options.debug) {
            // Drawing has not happened yet, so its time is the one of the last frame.
            overlay.apply(
                scene, simulation.ui(), passed, times, [&] { return renderer->timings(); }, errors);
        }
        statistics.apply(scene, simulation.ui(), errors);
        renderer->render(scene);
        meter.add(simulation.ui(), *renderer, passed);
        statistics.add(*device.value(), *renderer, times.simulate + times.collect, passed);
        times.render = milliseconds_since(drawing);
        if (auto error = presenter.value()->present(renderer->final_image())) {
            errors.push_back(*error);
        }
    }
}

}  // namespace kiln
