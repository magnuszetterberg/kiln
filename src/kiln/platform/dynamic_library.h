#pragma once

#include <filesystem>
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

// Loads a library file, and finds one of its functions. It stays loaded until the program ends,
// because nobody can know whether threads and other leftovers of it still need its code.
Result<void*> load_function(const std::filesystem::path& file, const char* function);

// The name of this platform in .extension.json files.
const char* extension_platform();

// Loads the library that all Vulkan functions come from.
Result<DynamicLibrary> open_vulkan();

}  // namespace kiln
