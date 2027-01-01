cmake_minimum_required(VERSION 3.28)

# Before project(), because with Visual C++ that chooses Debug if nothing is set. Generators with
# several build types ignore this.
if(NOT CMAKE_BUILD_TYPE AND NOT DEFINED ENV{CMAKE_BUILD_TYPE})
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# The oldest macOS that packages and exported games run on.
if(NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "Oldest macOS that can run the programs")
endif()

project(kiln VERSION 0.9.3 LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Kiln needs a 64-bit compiler. On Windows, use the x64 Native Tools Command Prompt for VS, and delete this build folder first")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Exported games must run without installing the Visual C++ runtime first.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(USE_MSVC_RUNTIME_LIBRARY_DLL OFF CACHE BOOL "" FORCE)

# With debug information, the usual linker on Linux needs 7 seconds for one program, and lld 0.2.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(CheckLinkerFlag)
    check_linker_flag(CXX -fuse-ld=lld KILN_HAS_LLD)
    if(KILN_HAS_LLD)
        add_link_options(-fuse-ld=lld)
    endif()
endif()

# Nobody has the libraries of MinGW, so programs and extensions bring what they need along.
if(MINGW)
    add_link_options(-static)
endif()

option(KILN_ENABLE_ROS2 "Build the ROS 2 module. Needs a sourced ROS 2 installation" OFF)

add_subdirectory(third_party)

add_library(kiln_warnings INTERFACE)
if(MSVC)
    target_compile_options(kiln_warnings INTERFACE /W4 /WX /permissive- /utf-8 /bigobj)
    # Visual C++ warns about standard functions such as std::getenv, for which only it has another.
    target_compile_definitions(kiln_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(kiln_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
endif()

find_program(KILN_GLSLANG NAMES glslangValidator glslang REQUIRED
    DOC "Shader compiler, from the glslang-tools package or the Vulkan SDK")
set(KILN_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/kiln/render/shaders)
set(KILN_SHADER_HEADERS)
foreach(shader gbuffer.vert gbuffer.frag gbuffer_cutout.frag fullscreen.vert lighting.frag lighting_area.frag occlusion.frag
        occlusion_blur.frag present.frag temporal.comp small_depth.comp reflection_trace.comp reflection_filter.comp
        fluid_pour.comp fluid_count.comp fluid_mark.comp fluid_list.comp fluid_solids.comp fluid_gather.comp fluid_pull.comp fluid_balance.comp fluid_press.comp fluid_push.comp fluid_move.comp fluid_drop.vert fluid_drop.frag fluid_slope.comp fluid_behind.comp fluid_light.frag fluid_light_area.frag fluid_smooth.comp fluid_surface.frag
        bloom_shrink.comp lens_blur.comp lens_combine.comp lens_motion.comp lens_shrink.comp lens_tiles.comp mirror.vert mirror.frag mirror_finish.comp
        shadow_tiles.comp shadow_tiles_agree.comp shadow_edges.comp shadow_tiles_water.comp shadow_edges_water.comp shafts.comp swarm_glow.frag swarm_solid_rich.frag swarm_solid.frag swarm_glow.vert swarm_solid.vert exposure.comp sky_paint.comp cloud_shade.comp clouds.comp cloud_blend.comp cloud_noise.comp air_view.comp air_bounce.comp air_through.comp water_inside.frag water.frag water.vert foam_lace.comp waves_foam.comp waves_rows.comp waves_columns.comp waves_shrink.comp probe_move.comp gbuffer_rich.frag gbuffer_rich_cutout.frag glass_back.frag skin.frag lighting_rich.frag cull.comp cull_copies.comp grow_copies.comp pyramid.comp deform.comp particle.vert particle.frag bloom_grow.comp probe_blend.comp probe_capture.frag probe_capture.vert
        probe_clear.frag probe_clear.vert probe_relight.comp shadow.vert shadow_cutout.vert shadow_cutout.frag sky_blend.comp sky_filter.comp sky_project.comp tonemap.frag transparent.frag transparent_resolve.frag ui.vert ui.frag)
    set(header ${CMAKE_CURRENT_BINARY_DIR}/generated/shaders/${shader}.h)
    string(REPLACE "." "_" variable k_${shader})
    add_custom_command(
        OUTPUT ${header}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated/shaders
        COMMAND ${KILN_GLSLANG} -V --target-env vulkan1.3 -I${KILN_SHADER_DIR}
                --vn ${variable} --depfile ${header}.d -o ${header} ${KILN_SHADER_DIR}/${shader}
        DEPENDS ${KILN_SHADER_DIR}/${shader}
        DEPFILE ${header}.d
        VERBATIM)
    list(APPEND KILN_SHADER_HEADERS ${header})
endforeach()

# The shaders of games are put into some of Kiln's own, so the program needs their text as well.
file(GLOB KILN_SHADER_PARTS CONFIGURE_DEPENDS ${KILN_SHADER_DIR}/*.glsl)
set(KILN_SOURCE_INCLUDES)
set(KILN_SOURCE_TABLE)
foreach(shader gbuffer.vert gbuffer.frag gbuffer_cutout.frag gbuffer_rich.frag gbuffer_rich_cutout.frag shadow.vert shadow_cutout.vert shadow_cutout.frag tonemap.frag
        transparent.frag)
    list(APPEND KILN_SHADER_PARTS ${KILN_SHADER_DIR}/${shader})
endforeach()
foreach(source ${KILN_SHADER_PARTS})
    cmake_path(GET source FILENAME name)
    string(REPLACE "." "_" variable k_text_${name})
    set(header ${CMAKE_CURRENT_BINARY_DIR}/generated/shader_text/${name}.h)
    add_custom_command(
        OUTPUT ${header}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${source} -DOUTPUT=${header} -DNAME=${variable}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS ${source} cmake/embed.cmake
        VERBATIM)
    list(APPEND KILN_SHADER_HEADERS ${header})
    string(APPEND KILN_SOURCE_INCLUDES "#include \"shader_text/${name}.h\"\n")
    string(APPEND KILN_SOURCE_TABLE "    {\"${name}\", ${variable}, sizeof(${variable})},\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/shader_sources.h CONTENT "#pragma once

#include <cstddef>

${KILN_SOURCE_INCLUDES}
struct ShaderSource {
    const char* name;
    const unsigned char* text;
    std::size_t size;
};
const ShaderSource kShaderSources[] = {
${KILN_SOURCE_TABLE}};
" @ONLY)

set(KILN_FONT_HEADERS)
foreach(weight Regular Bold)
    string(TOLOWER ${weight} name)
    set(header ${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/${name}.h)
    set(font ${CMAKE_CURRENT_SOURCE_DIR}/third_party/noto/NotoSans-${weight}.ttf)
    add_custom_command(
        OUTPUT ${header}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${font} -DOUTPUT=${header} -DNAME=k_font_${name}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS ${font} cmake/embed.cmake
        VERBATIM)
    list(APPEND KILN_FONT_HEADERS ${header})
endforeach()

# The script that runs inside Blender for `kiln import`.
set(KILN_BLENDER_SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/generated/blender/import.h)
add_custom_command(
    OUTPUT ${KILN_BLENDER_SCRIPT}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/src/kiln/blender/import.py
            -DOUTPUT=${KILN_BLENDER_SCRIPT} -DNAME=k_blender_script
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS src/kiln/blender/import.py cmake/embed.cmake
    VERBATIM)

add_library(kiln STATIC
    ${KILN_BLENDER_SCRIPT}
    ${KILN_SHADER_HEADERS}
    ${KILN_FONT_HEADERS}
    src/kiln/assets/air.cpp
    src/kiln/assets/animation.cpp
    src/kiln/assets/asset_cache.cpp
    src/kiln/assets/clip.cpp
    src/kiln/assets/waves.cpp
    src/kiln/assets/copies.cpp
    src/kiln/assets/crowds.cpp
    src/kiln/assets/custom_shader.cpp
    src/kiln/assets/disk_cache.cpp
    src/kiln/assets/grass.cpp
    src/kiln/assets/geometry.cpp
    src/kiln/assets/geometry_cache.cpp
    src/kiln/assets/levels.cpp
    src/kiln/assets/model.cpp
    src/kiln/assets/simplify.cpp
    src/kiln/assets/sky.cpp
    src/kiln/assets/tangents.cpp
    src/kiln/assets/terrain.cpp
    src/kiln/assets/texture.cpp
    src/kiln/assets/texture_cache.cpp
    src/kiln/assets/texture_compression.cpp
    src/kiln/audio/acoustics.cpp
    src/kiln/audio/audio.cpp
    src/kiln/audio/effects.cpp
    src/kiln/audio/mixer.cpp
    src/kiln/audio/sound_stream.cpp
    src/kiln/cli/cli.cpp
    src/kiln/cli/command.cpp
    src/kiln/cli/export_command.cpp
    src/kiln/blender/blend.cpp
    src/kiln/cli/import_command.cpp
    src/kiln/cli/render_commands.cpp
    src/kiln/core/input_names.cpp
    src/kiln/core/json.cpp
    src/kiln/core/background.cpp
    src/kiln/core/parallel.cpp
    src/kiln/core/text.cpp
    src/kiln/core/xml.cpp
    src/kiln/render/compute_pass.cpp
    src/kiln/render/culling.cpp
    src/kiln/render/exposure_meter.cpp
    src/kiln/render/fluid_surface.cpp
    src/kiln/render/fluids.cpp
    src/kiln/render/gpu_device.cpp
    src/kiln/render/copy_store.cpp
    src/kiln/render/texture_store.cpp
    src/kiln/render/hidden_culling.cpp
    src/kiln/render/image_io.cpp
    src/kiln/render/view_options.cpp
    src/kiln/platform/file_time.cpp
    src/kiln/platform/local_socket.cpp
    src/kiln/platform/window.cpp
    src/kiln/render/mesh_store.cpp
    src/kiln/render/mirror.cpp
    src/kiln/render/presenter.cpp
    src/kiln/render/post_effects.cpp
    src/kiln/render/lens.cpp
    src/kiln/render/light_grid.cpp
    src/kiln/render/shadow_tiles.cpp
    src/kiln/render/probes.cpp
    src/kiln/render/render_scene.cpp
    src/kiln/render/regions.cpp
    src/kiln/render/renderer.cpp
    src/kiln/render/scene_queries.cpp
    src/kiln/render/shaders.cpp
    src/kiln/render/shadow_atlas.cpp
    src/kiln/render/water.cpp
    src/kiln/render/shadows.cpp
    src/kiln/render/sky_maps.cpp
    src/kiln/render/sky_painter.cpp
    src/kiln/render/instance_list.cpp
    src/kiln/render/swarms.cpp
    src/kiln/render/surroundings.cpp
    src/kiln/render/vulkan_dispatcher.cpp
    $<IF:$<BOOL:${KILN_ENABLE_ROS2}>,src/kiln/ros/node.cpp,src/kiln/ros/node_missing.cpp>
    $<$<BOOL:${KILN_ENABLE_ROS2}>:src/kiln/ros/messages.cpp>
    src/kiln/ros/run.cpp
    src/kiln/ros/urdf.cpp
    src/kiln/runtime/benchmark.cpp
    src/kiln/runtime/capturer.cpp
    src/kiln/runtime/work_meter.cpp
    src/kiln/runtime/film_recorder.cpp
    src/kiln/runtime/player.cpp
    src/kiln/runtime/session.cpp
    src/kiln/runtime/statistics.cpp
    src/kiln/runtime/debug_overlay.cpp
    src/kiln/runtime/mouse_path.cpp
    src/kiln/runtime/window_loop.cpp
    src/kiln/scene/components.cpp
    src/kiln/scene/extension_values.cpp
    src/kiln/scene/extensions.cpp
    src/kiln/scene/project.cpp
    src/kiln/scene/view_keys.cpp
    src/kiln/scene/running_extensions.cpp
    src/kiln/scene/struct_type.cpp
    src/kiln/scene/world.cpp
    src/kiln/sim/animations.cpp
    src/kiln/sim/input.cpp
    src/kiln/sim/live_reload.cpp
    src/kiln/sim/lua_vec3.cpp
    src/kiln/sim/particles.cpp
    src/kiln/sim/physics.cpp
    src/kiln/sim/physics_extensions.cpp
    src/kiln/sim/scripts.cpp
    src/kiln/sim/simulation.cpp
    src/kiln/sim/waters.cpp
    src/kiln/ui/editing.cpp
    src/kiln/ui/glyph_atlas.cpp
    src/kiln/ui/ui.cpp
    $<IF:$<BOOL:${WIN32}>,src/kiln/platform/dynamic_library_windows.cpp,src/kiln/platform/dynamic_library_posix.cpp>
    $<IF:$<BOOL:${WIN32}>,src/kiln/platform/folders_windows.cpp,src/kiln/platform/folders_posix.cpp>
    $<IF:$<BOOL:${WIN32}>,src/kiln/platform/process_windows.cpp,src/kiln/platform/process_posix.cpp>
    $<IF:$<BOOL:${WIN32}>,src/kiln/platform/memory_windows.cpp,src/kiln/platform/memory_posix.cpp>
    $<IF:$<BOOL:${WIN32}>,src/kiln/platform/thread_windows.cpp,src/kiln/platform/thread_posix.cpp>)
target_include_directories(kiln PUBLIC src include PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_compile_definitions(kiln PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE)
target_link_libraries(kiln PUBLIC nvrhi glm::glm json Vulkan::Headers PRIVATE nvrhi_vk bc7enc stb cgltf mikktspace miniaudio_impl ufbx glslang meshoptimizer Jolt lua glfw kiln_warnings ${CMAKE_DL_LIBS})
if(WIN32)
    target_compile_definitions(kiln PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(kiln PRIVATE ws2_32)
endif()

if(KILN_ENABLE_ROS2)
    set(KILN_ROS_PACKAGES geometry_msgs nav_msgs rosgraph_msgs sensor_msgs simulation_interfaces tf2_msgs)
    find_package(ament_cmake REQUIRED)
    find_package(rclcpp REQUIRED)
    target_link_libraries(kiln PRIVATE rclcpp::rclcpp)
    foreach(package ${KILN_ROS_PACKAGES})
        find_package(${package} REQUIRED)
        target_link_libraries(kiln PRIVATE ${${package}_TARGETS})
    endforeach()
endif()

add_executable(kiln_cli src/tools/kiln_main.cpp)
set_target_properties(kiln_cli PROPERTIES OUTPUT_NAME kiln)
target_link_libraries(kiln_cli PRIVATE kiln kiln_warnings)

# Plays exported games. `kiln export` copies it, so it must not need anything else from this machine.
add_executable(kiln_player src/tools/player_main.cpp)
target_link_libraries(kiln_player PRIVATE kiln kiln_warnings)
if(NOT MSVC AND NOT APPLE)
    target_link_options(kiln_player PRIVATE -static-libstdc++ -static-libgcc -s)
endif()
if(MINGW)
    # For scripts/package, which has no tool on Linux that could take the debug information out later.
    target_link_options(kiln_cli PRIVATE -s)
endif()
add_dependencies(kiln_cli kiln_player)
if(MSVC)
    # A program says where its debug information is, which would name the folders of whoever built it.
    foreach(program kiln_cli kiln_player)
        target_link_options(${program} PRIVATE /PDBALTPATH:$<TARGET_PDB_FILE_NAME:${program}>)
    endforeach()
endif()
include(cmake/licenses.cmake)
kiln_write_licenses(${CMAKE_CURRENT_BINARY_DIR}/licenses.txt)

enable_testing()
add_executable(kiln_tests
    tests/main.cpp
    tests/animation_test.cpp
    tests/assets_test.cpp
    tests/audio_test.cpp
    tests/benchmark_test.cpp
    tests/blender_test.cpp
    tests/cli_test.cpp
    tests/custom_shader_test.cpp
    tests/debug_overlay_test.cpp
    tests/extension_net_test.cpp
    tests/extension_physics_test.cpp
    tests/fluids_test.cpp
    tests/extension_test.cpp
    tests/gpu_device_test.cpp
    tests/grass_test.cpp
    tests/light_grid_test.cpp
    tests/mouse_path_test.cpp
    tests/mesh_store_test.cpp
    tests/renderer_test.cpp
    tests/ros_test.cpp
    tests/scene_test.cpp
    tests/session_test.cpp
    tests/showcase_test.cpp
    tests/simulation_test.cpp
    tests/texture_store_test.cpp
    tests/ui_test.cpp
    tests/window_test.cpp)
target_link_libraries(kiln_tests PRIVATE kiln doctest Vulkan::Headers kiln_warnings)
if(UNIX AND NOT APPLE)
    find_package(X11)
    if(TARGET X11::Xtst)
        target_sources(kiln_tests PRIVATE tests/virtual_player.cpp)
        target_link_libraries(kiln_tests PRIVATE X11::Xtst X11::X11)
        target_compile_definitions(kiln_tests PRIVATE KILN_TEST_PLAYER)
    endif()
endif()

# Extensions for the tests, which are examples too. They only know extension.h, as real ones do.
set(KILN_EXTENSION_LANGUAGE_meter c)
set(KILN_EXTENSION_LANGUAGE_echo cpp)
set(KILN_EXTENSION_LANGUAGE_sway c)
set(KILN_EXTENSION_LANGUAGE_parrot c)
set(KILN_EXTENSION_LANGUAGE_dangle c)
foreach(name meter echo sway parrot dangle)
    add_library(extension_${name} MODULE tests/extensions/${name}.${KILN_EXTENSION_LANGUAGE_${name}})
    set_target_properties(extension_${name} PROPERTIES PREFIX "" OUTPUT_NAME ${name}
        C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/extensions)
    target_include_directories(extension_${name} PRIVATE include)
    if(NOT MSVC)
        target_compile_options(extension_${name} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
        target_link_libraries(extension_${name} PRIVATE m)
    endif()
    add_dependencies(kiln_tests extension_${name})
endforeach()

# An extension for games. It is built as its README says, and with the same warnings as Kiln.
add_library(extension_net MODULE extensions/net/net.cpp
    $<IF:$<BOOL:${WIN32}>,extensions/net/fetch_windows.cpp,extensions/net/fetch_curl.cpp>)
set_target_properties(extension_net PROPERTIES PREFIX "" OUTPUT_NAME net
    CXX_VISIBILITY_PRESET hidden LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/extensions)
target_include_directories(extension_net PRIVATE include)
target_link_libraries(extension_net PRIVATE kiln_warnings ${CMAKE_DL_LIBS})
if(WIN32)
    target_compile_definitions(extension_net PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(extension_net PRIVATE winhttp)
    # For the server of its test.
    target_compile_definitions(kiln_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(kiln_tests PRIVATE ws2_32)
endif()
add_dependencies(kiln_tests extension_net)

target_compile_definitions(kiln_tests PRIVATE
    KILN_TEST_EXTENSIONS="${CMAKE_CURRENT_BINARY_DIR}/extensions"
    KILN_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
    KILN_TEST_GAMES="${CMAKE_CURRENT_SOURCE_DIR}/games")
# One ctest entry per file, so they run in parallel.
foreach(name animation assets audio benchmark blender cli debug_overlay extension extension_net extension_physics fluids gpu_device light_grid mesh_store mouse_path ros scene session showcase simulation texture_store ui)
    add_test(NAME ${name} COMMAND kiln_tests --source-file=*${name}_test.cpp)
    set_tests_properties(${name} PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "test cases: +0 ")
endforeach()

# The renderer tests take the longest, so they are split. The last part takes all that are left.
# Parts are small, because CI runs those of two compilers at once on a slow software driver.
foreach(part RANGE 1 88)
    math(EXPR first "(${part} - 1) * 2 + 1")
    math(EXPR last "${part} * 2")
    if(part EQUAL 88)
        set(last 9999)
    endif()
    add_test(NAME renderer_${part}
        COMMAND kiln_tests --source-file=*renderer_test.cpp --first=${first} --last=${last})
    # Only for a test that hangs. The slowest part takes half a minute alone, but two minutes in CI
    # when the computer is busy.
    set_tests_properties(renderer_${part} PROPERTIES
        TIMEOUT 300 FAIL_REGULAR_EXPRESSION "test cases: +0 ")
endforeach()

# Window tests need a display. On Linux they use a virtual one.
find_program(KILN_XVFB xvfb-run)
if(CMAKE_CROSSCOMPILING_EMULATOR)
    # All programs in Wine share the display of the first one, so scripts/ci starts ctest in one.
    add_test(NAME window COMMAND kiln_tests --source-file=*window_test.cpp)
    add_test(NAME window_game COMMAND kiln_cli run --frames 30
        --project ${CMAKE_CURRENT_SOURCE_DIR}/games/blocks)
    set_tests_properties(window window_game PROPERTIES TIMEOUT 120 RESOURCE_LOCK display
        ENVIRONMENT "KILN_TEST_WINDOW=1;WAYLAND_DISPLAY=")
elseif(KILN_XVFB)
    # Two servers that look for a free number at the same time can choose the same one, so other
    # build folders start looking elsewhere, and the tests of this one take turns. Each test has a
    # number of its own, because the server of the test before it may still be closing.
    string(RANDOM LENGTH 4 ALPHABET 123456789 display)
    math(EXPR display_game "${display} + 100")
    math(EXPR display_ros "${display} + 200")
    # Without -noreset, the server starts again when its last window closes, and refuses the next one
    # if that opens too early.
    set(screen -s "-screen 0 1280x1024x24 -noreset")
    add_test(NAME window COMMAND ${KILN_XVFB} -a ${screen} -n ${display}
        $<TARGET_FILE:kiln_tests> --source-file=*window_test.cpp)
    add_test(NAME window_game COMMAND ${KILN_XVFB} -a ${screen} -n ${display_game} $<TARGET_FILE:kiln_cli> run --frames 30
        --project ${CMAKE_CURRENT_SOURCE_DIR}/games/blocks)
    set_tests_properties(window window_game PROPERTIES TIMEOUT 120 RESOURCE_LOCK display
        ENVIRONMENT "KILN_TEST_WINDOW=1;WAYLAND_DISPLAY=;XDG_SESSION_TYPE=x11")
    if(KILN_ENABLE_ROS2)
        add_test(NAME ros_window COMMAND ${KILN_XVFB} -a ${screen} -n ${display_ros} $<TARGET_FILE:kiln_cli> run --ros --frames 30
            --project ${CMAKE_CURRENT_SOURCE_DIR}/tests/ros/game)
        set_tests_properties(ros_window PROPERTIES TIMEOUT 120 RESOURCE_LOCK display
            ENVIRONMENT "WAYLAND_DISPLAY=;XDG_SESSION_TYPE=x11;ROS_DOMAIN_ID=72;ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST")
    endif()
endif()

# The sample games are tested through the same command that agents use.
set(KILN_SAMPLE_GAMES showcase blocks cascade drone rally brawler momentum divide depot)
# The images of the house are too large for git. games/house/tools/make_images.py makes them.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/house/images/land_height.png")
    list(APPEND KILN_SAMPLE_GAMES house)
endif()
foreach(game ${KILN_SAMPLE_GAMES})
    add_test(NAME game_${game}
        COMMAND kiln_cli test --project ${CMAKE_CURRENT_SOURCE_DIR}/games/${game})
    set_tests_properties(game_${game} PROPERTIES TIMEOUT 120)
endforeach()

# Lets `ros2 run kiln kiln` find the program in a colcon workspace.
if(KILN_ENABLE_ROS2)
    # Each ROS test has a domain of its own, so that games that run at the same time do not mix.
    find_program(KILN_LAUNCH_TEST launch_test)
    if(KILN_LAUNCH_TEST)
        add_test(NAME ros_launch COMMAND ${KILN_LAUNCH_TEST} ${CMAKE_CURRENT_SOURCE_DIR}/tests/ros/kiln_launch_test.py)
        set_tests_properties(ros_launch PROPERTIES TIMEOUT 300
            ENVIRONMENT "KILN_PROGRAM=$<TARGET_FILE:kiln_cli>;ROS_DOMAIN_ID=71;ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST")
        add_test(NAME ros_depot COMMAND ${KILN_LAUNCH_TEST} ${CMAKE_CURRENT_SOURCE_DIR}/tests/ros/depot_launch_test.py)
        set_tests_properties(ros_depot PROPERTIES TIMEOUT 300
            ENVIRONMENT "KILN_PROGRAM=$<TARGET_FILE:kiln_cli>;ROS_DOMAIN_ID=73;ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST")
    endif()
    install(TARGETS kiln_cli kiln_player DESTINATION lib/${PROJECT_NAME})
    ament_package()
endif()
