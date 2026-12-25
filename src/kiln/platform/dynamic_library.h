#pragma once

#include <string>

#include "kiln/core/result.h"

namespace kiln {

// A shared library loaded at runtime. Unloaded on destruction.
class DynamicLibrary {
public:
    static Result<DynamicLibrary> open(const std::string& name);

    DynamicLibrary(DynamicLibrary&& other) noexcept;
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept;
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;
    ~DynamicLibrary();

    // Returns nullptr if the symbol does not exist.
    void* symbol(const char* name) const;

private:
    explicit DynamicLibrary(void* handle) : handle_(handle) {}

    void* handle_ = nullptr;
};

// The file name of the Vulkan loader on this platform.
const char* vulkan_library_name();

}  // namespace kiln
