#include <cstdlib>
#ifdef __APPLE__
#include <mach-o/dyld.h>

#include <vector>
#endif

#include "kiln/platform/folders.h"

namespace kiln {

namespace fs = std::filesystem;

fs::path program_folder() {
    std::error_code error;
#ifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> name(size);
    if (_NSGetExecutablePath(name.data(), &size) != 0) return fs::current_path();
    const fs::path program = fs::canonical(name.data(), error);
#else
    const fs::path program = fs::read_symlink("/proc/self/exe", error);
#endif
    return error ? fs::current_path() : program.parent_path();
}

fs::path resources_folder() {
    const fs::path folder = program_folder();
#ifdef __APPLE__
    std::error_code error;
    const fs::path resources = folder.parent_path() / "Resources";
    if (folder.filename() == "MacOS" && fs::is_directory(resources, error)) return resources;
#endif
    return folder;
}

fs::path user_data_folder() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data != nullptr && *data != '\0') {
        return data;
    }
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') return {};
#ifdef __APPLE__
    return fs::path(home) / "Library/Application Support";
#else
    return fs::path(home) / ".local/share";
#endif
}

fs::path user_cache_folder() {
    if (const char* cache = std::getenv("XDG_CACHE_HOME"); cache != nullptr && *cache != '\0') {
        return cache;
    }
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') return {};
#ifdef __APPLE__
    return fs::path(home) / "Library/Caches";
#else
    return fs::path(home) / ".cache";
#endif
}

fs::path installed_programs_folder() {
    return {};
}

fs::path runtime_folder() {
    if (const char* folder = std::getenv("XDG_RUNTIME_DIR"); folder != nullptr && *folder != '\0') {
        std::error_code error;
        if (fs::is_directory(folder, error)) return folder;
    }
    return fs::temp_directory_path();
}

const char* program_suffix() {
    return "";
}

}  // namespace kiln
