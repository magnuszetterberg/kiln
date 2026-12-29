#include <windows.h>

#include <string>

#include "kiln/platform/folders.h"

namespace kiln {

namespace fs = std::filesystem;

namespace {

// The folder that a variable of the environment names. Empty if there is none.
fs::path folder_from(const wchar_t* variable) {
    const DWORD size = GetEnvironmentVariableW(variable, nullptr, 0);
    if (size == 0) return {};
    std::wstring folder(size, L'\0');
    folder.resize(GetEnvironmentVariableW(variable, folder.data(), size));
    return folder;
}

}  // namespace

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

fs::path resources_folder() {
    return program_folder();
}

fs::path user_data_folder() {
    return folder_from(L"APPDATA");
}

fs::path user_cache_folder() {
    return folder_from(L"LOCALAPPDATA");
}

fs::path installed_programs_folder() {
    return folder_from(L"ProgramFiles");
}

fs::path runtime_folder() {
    return fs::temp_directory_path();
}

const char* program_suffix() {
    return ".exe";
}

}  // namespace kiln
