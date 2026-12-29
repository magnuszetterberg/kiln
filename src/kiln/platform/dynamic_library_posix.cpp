#include <dlfcn.h>

#include <utility>

#include "kiln/platform/dynamic_library.h"
#include "kiln/platform/folders.h"

namespace kiln {

Result<DynamicLibrary> DynamicLibrary::open(const std::string& name) {
    void* handle = dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* reason = dlerror();
        return Error{"cannot load " + name + ": " + (reason != nullptr ? reason : "unknown error"),
                     "install the package that provides " + name};
    }
    return DynamicLibrary(handle);
}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    std::swap(handle_, other.handle_);
    return *this;
}

DynamicLibrary::~DynamicLibrary() {
    if (handle_ != nullptr) dlclose(handle_);
}

void* DynamicLibrary::symbol(const char* name) const {
    return dlsym(handle_, name);
}

Result<void*> load_function(const std::filesystem::path& file, const char* function) {
    const std::string path = std::filesystem::absolute(file).string();
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* reason = dlerror();
        return Error{std::string("cannot load this library: ") +
                         (reason != nullptr ? reason : "unknown error"),
                     "build it for this system", file.generic_string()};
    }
    if (void* found = dlsym(handle, function)) return found;
    dlclose(handle);
    return Error{std::string("this library has no function ") + function,
                 "it must be an extension for Kiln, see docs/extensions.md", file.generic_string()};
}

const char* extension_platform() {
#if defined(__APPLE__)
    return "macos";
#else
    return "linux_x64";
#endif
}

Result<DynamicLibrary> open_vulkan() {
#if defined(__APPLE__)
    // macOS has no Vulkan of its own. Packages and exported games bring MoltenVK along. Developers
    // have the loader, which also knows the validation layers, but Homebrew's folder is not one
    // that the system looks in.
    const std::filesystem::path folder = program_folder();
    for (const std::string& name :
         {(folder / kMoltenVk).string(), (folder.parent_path() / "Frameworks" / kMoltenVk).string(),
          std::string("libvulkan.1.dylib"), std::string("/opt/homebrew/lib/libvulkan.1.dylib"),
          std::string("/usr/local/lib/libvulkan.1.dylib")}) {
        Result<DynamicLibrary> library = DynamicLibrary::open(name);
        if (library.ok()) return library;
    }
    return Error{"cannot find Vulkan",
                 "run `brew install vulkan-loader molten-vk`, or install the Vulkan SDK"};
#else
    return DynamicLibrary::open("libvulkan.so.1");
#endif
}

}  // namespace kiln
