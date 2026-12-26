#include <windows.h>

#include <string>

#include "kiln/platform/folders.h"

namespace kiln {

namespace fs = std::filesystem;

fs::path program_folder() {
    std::wstring name(MAX_PATH, L'\0');
    DWORD length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    // A result as long as the buffer means that the path did not fit.
    while (length == name.size()) {
        name.resize(name.size() * 2);
        length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    }
    if (length == 0) return fs::current_path();
    name.resize(length);
    return fs::path(name).parent_path();
}

fs::path user_data_folder() {
    const DWORD size = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
    if (size == 0) return {};
    std::wstring folder(size, L'\0');
    folder.resize(GetEnvironmentVariableW(L"APPDATA", folder.data(), size));
    return folder;
}

fs::path runtime_folder() {
    return fs::temp_directory_path();
}

const char* program_suffix() {
    return ".exe";
}

}  // namespace kiln
