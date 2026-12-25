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

const char* vulkan_library_name() {
    return "vulkan-1.dll";
}

}  // namespace kiln
