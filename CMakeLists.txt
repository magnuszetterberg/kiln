cmake_minimum_required(VERSION 3.28)
project(kiln VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

add_subdirectory(third_party)

add_library(kiln_warnings INTERFACE)
if(MSVC)
    target_compile_options(kiln_warnings INTERFACE /W4 /WX /permissive- /utf-8)
else()
    target_compile_options(kiln_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
endif()

add_library(kiln STATIC
    src/kiln/cli/cli.cpp
    src/kiln/core/json.cpp
    src/kiln/core/text.cpp
    src/kiln/render/gpu_device.cpp
    src/kiln/render/vulkan_dispatcher.cpp
    src/kiln/scene/components.cpp
    src/kiln/scene/project.cpp
    src/kiln/scene/struct_type.cpp
    src/kiln/scene/world.cpp
    $<IF:$<BOOL:${WIN32}>,src/kiln/platform/dynamic_library_windows.cpp,src/kiln/platform/dynamic_library_posix.cpp>)
target_include_directories(kiln PUBLIC src)
target_compile_definitions(kiln PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE)
target_link_libraries(kiln PUBLIC nvrhi glm::glm json PRIVATE nvrhi_vk Vulkan::Headers kiln_warnings ${CMAKE_DL_LIBS})
if(WIN32)
    target_compile_definitions(kiln PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_executable(kiln_cli src/tools/kiln_main.cpp)
set_target_properties(kiln_cli PROPERTIES OUTPUT_NAME kiln)
target_link_libraries(kiln_cli PRIVATE kiln kiln_warnings)

enable_testing()
add_executable(kiln_tests
    tests/main.cpp
    tests/cli_test.cpp
    tests/gpu_device_test.cpp
    tests/scene_test.cpp)
target_link_libraries(kiln_tests PRIVATE kiln doctest Vulkan::Headers kiln_warnings)
add_test(NAME kiln_tests COMMAND kiln_tests)
set_tests_properties(kiln_tests PROPERTIES TIMEOUT 120)
