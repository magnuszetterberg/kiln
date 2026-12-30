#include "kiln/platform/file_time.h"

#ifdef __MINGW32__
#include <windows.h>

#include <chrono>
#include <cstdint>
#include <ratio>
#endif

namespace kiln {

namespace fs = std::filesystem;

#ifdef __MINGW32__
namespace {

// Windows counts the time of files in steps of 100 ns since the year 1601.
using Steps = std::chrono::duration<int64_t, std::ratio<1, 10'000'000>>;
constexpr std::chrono::seconds kFrom1601To1970{11'644'473'600};

std::error_code last_error() {
    return {static_cast<int>(GetLastError()), std::system_category()};
}

// Opens a file or a folder for its times only, which also works while others write to it.
HANDLE open_for_times(const fs::path& file, DWORD access) {
    return CreateFileW(file.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
}

}  // namespace

fs::file_time_type file_time(const fs::path& file, std::error_code& error) {
    error.clear();
    const HANDLE handle = open_for_times(file, FILE_READ_ATTRIBUTES);
    FILETIME found{};
    if (handle == INVALID_HANDLE_VALUE) {
        error = last_error();
        return fs::file_time_type::min();
    }
    if (GetFileTime(handle, nullptr, nullptr, &found) == 0) error = last_error();
    CloseHandle(handle);
    if (error) return fs::file_time_type::min();
    const Steps steps((static_cast<int64_t>(found.dwHighDateTime) << 32) | found.dwLowDateTime);
    const std::chrono::sys_time<Steps> time(steps - kFrom1601To1970);
    return fs::file_time_type::clock::from_sys(time);
}

void set_file_time(const fs::path& file, fs::file_time_type time, std::error_code& error) {
    error.clear();
    const auto since_1970 = fs::file_time_type::clock::to_sys(time).time_since_epoch();
    const auto steps =
        static_cast<uint64_t>((std::chrono::floor<Steps>(since_1970) + kFrom1601To1970).count());
    const FILETIME wanted{static_cast<DWORD>(steps), static_cast<DWORD>(steps >> 32)};
    const HANDLE handle = open_for_times(file, FILE_WRITE_ATTRIBUTES);
    if (handle == INVALID_HANDLE_VALUE) {
        error = last_error();
        return;
    }
    if (SetFileTime(handle, nullptr, nullptr, &wanted) == 0) error = last_error();
    CloseHandle(handle);
}
#else
fs::file_time_type file_time(const fs::path& file, std::error_code& error) {
    return fs::last_write_time(file, error);
}

void set_file_time(const fs::path& file, fs::file_time_type time, std::error_code& error) {
    fs::last_write_time(file, time, error);
}
#endif

}  // namespace kiln
