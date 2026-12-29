#include <windows.h>

#include <utility>

#include "kiln/platform/dynamic_library.h"

namespace kiln {

Result<DynamicLibrary> DynamicLibrary::open(const std::string& name) {
    HMODULE handle = LoadLibraryA(name.c_str());
    if (handle == nullptr) {
        return Error{"cannot load " + name + ": Windows error " + std::to_string(GetLastError()),
                     "install the software that provides " + name};
    }
    return DynamicLibrary(static_cast<void*>(handle));
}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    std::swap(handle_, other.handle_);
    return *this;
}

DynamicLibrary::~DynamicLibrary() {
    if (handle_ != nullptr) FreeLibrary(static_cast<HMODULE>(handle_));
}

void* DynamicLibrary::symbol(const char* name) const {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_), name));
}

Result<void*> load_function(const std::filesystem::path& file, const char* function) {
    // Other libraries that it needs may be next to it.
    const std::wstring path = std::filesystem::absolute(file).make_preferred().wstring();
    HMODULE handle = LoadLibraryExW(
        path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (handle == nullptr) {
        return Error{"cannot load this library: Windows error " + std::to_string(GetLastError()),
                     "build it for 64-bit Windows, and put the libraries that it needs next to it",
                     file.generic_string()};
    }
    if (FARPROC found = GetProcAddress(handle, function)) return reinterpret_cast<void*>(found);
    FreeLibrary(handle);
    return Error{std::string("this library has no function ") + function,
                 "it must be an extension for Kiln, see docs/extensions.md", file.generic_string()};
}

const char* extension_platform() {
    return "windows_x64";
}

Result<DynamicLibrary> open_vulkan() {
    return DynamicLibrary::open("vulkan-1.dll");
}

}  // namespace kiln
