#pragma once

#include <filesystem>
#include <system_error>

namespace kiln {

// When a file was last changed. std::filesystem::last_write_time only knows whole seconds in
// programs that MinGW builds, which is too coarse to notice that a file was saved twice.
std::filesystem::file_time_type file_time(const std::filesystem::path& file,
                                          std::error_code& error);
void set_file_time(const std::filesystem::path& file, std::filesystem::file_time_type time,
                   std::error_code& error);

}  // namespace kiln
