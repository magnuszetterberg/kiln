# Vendored libraries. Everything here is built without Kiln's own warning flags.
set(BUILD_SHARED_LIBS OFF)

add_subdirectory(vulkan-headers EXCLUDE_FROM_ALL SYSTEM)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(glfw EXCLUDE_FROM_ALL SYSTEM)

add_subdirectory(glm EXCLUDE_FROM_ALL SYSTEM)

# Identical simulation results across compilers and platforms.
set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
# Kiln does not use physics on the GPU, for which Jolt would write compiled shaders into its sources.
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
add_subdirectory(jolt/Build EXCLUDE_FROM_ALL SYSTEM)

set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_DX11 OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(NVRHI_FETCH_VULKAN_HEADERS OFF CACHE BOOL "" FORCE)
add_subdirectory(nvrhi EXCLUDE_FROM_ALL SYSTEM)
# NVRHI does not declare that its Vulkan backend needs the common library.
target_link_libraries(nvrhi_vk PUBLIC nvrhi)

file(GLOB KILN_LUA_SOURCES CONFIGURE_DEPENDS lua/*.c)
# As C++, Lua raises errors with exceptions, so destructors in Kiln's functions run.
set_source_files_properties(${KILN_LUA_SOURCES} PROPERTIES LANGUAGE CXX)
add_library(lua STATIC EXCLUDE_FROM_ALL ${KILN_LUA_SOURCES})
target_include_directories(lua SYSTEM PUBLIC lua)
if(UNIX)
    target_compile_definitions(lua PRIVATE LUA_USE_POSIX)
endif()

add_library(miniaudio_impl STATIC EXCLUDE_FROM_ALL miniaudio/miniaudio_impl.c)
# Kiln has its own mixer, and only needs files, conversion, and the sound output.
target_compile_definitions(miniaudio_impl PUBLIC
    MA_NO_ENGINE MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER MA_NO_ENCODING MA_NO_GENERATION)
target_include_directories(miniaudio_impl SYSTEM PUBLIC miniaudio)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(miniaudio_impl PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

add_library(ufbx STATIC EXCLUDE_FROM_ALL ufbx/ufbx.c)
target_include_directories(ufbx SYSTEM PUBLIC ufbx)

add_library(cgltf STATIC EXCLUDE_FROM_ALL cgltf/cgltf_impl.c)
target_include_directories(cgltf SYSTEM PUBLIC cgltf)

add_library(meshoptimizer STATIC EXCLUDE_FROM_ALL meshoptimizer/allocator.cpp meshoptimizer/simplifier.cpp
    meshoptimizer/vcacheoptimizer.cpp)
target_include_directories(meshoptimizer SYSTEM PUBLIC meshoptimizer)

add_library(mikktspace STATIC EXCLUDE_FROM_ALL mikktspace/mikktspace.c)
target_include_directories(mikktspace SYSTEM PUBLIC mikktspace)

add_library(doctest INTERFACE)
target_include_directories(doctest SYSTEM INTERFACE doctest)

add_library(json INTERFACE)
target_include_directories(json SYSTEM INTERFACE json/single_include)
# Lets errors point at the line a value came from.
target_compile_definitions(json INTERFACE JSON_DIAGNOSTIC_POSITIONS=1)

add_library(bc7enc STATIC EXCLUDE_FROM_ALL bc7enc/bc7enc.c)
target_include_directories(bc7enc SYSTEM PUBLIC bc7enc)

add_library(stb STATIC EXCLUDE_FROM_ALL stb/stb_impl.c)
target_include_directories(stb SYSTEM PUBLIC stb)
if(UNIX)
    target_link_libraries(stb PUBLIC m)
endif()

# Compiles the shaders of games. Kiln's own are compiled while it is built.
set(major 16)
set(minor 7)
set(patch 0)
set(flavor "")
configure_file(glslang/build_info.h.tmpl ${CMAKE_CURRENT_BINARY_DIR}/glslang/glslang/build_info.h @ONLY)
file(GLOB KILN_GLSLANG_SOURCES CONFIGURE_DEPENDS glslang/SPIRV/*.cpp glslang/glslang/GenericCodeGen/*.cpp
    glslang/glslang/MachineIndependent/*.cpp glslang/glslang/MachineIndependent/preprocessor/*.cpp
    glslang/glslang/ResourceLimits/ResourceLimits.cpp)
add_library(glslang STATIC EXCLUDE_FROM_ALL ${KILN_GLSLANG_SOURCES}
    glslang/glslang/OSDependent/$<IF:$<BOOL:${WIN32}>,Windows,Unix>/ossource.cpp)
target_include_directories(glslang SYSTEM PUBLIC glslang ${CMAKE_CURRENT_BINARY_DIR}/glslang)
target_compile_definitions(glslang PRIVATE $<IF:$<BOOL:${WIN32}>,GLSLANG_OSINCLUDE_WIN32,GLSLANG_OSINCLUDE_UNIX>)
