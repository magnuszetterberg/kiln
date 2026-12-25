#pragma once

#include <filesystem>
#include <random>
#include <string>

// An empty folder that is deleted afterwards. The name is random, so test runs can overlap.
struct TempFolder {
    TempFolder() {
        std::random_device random;
        do {
            path = std::filesystem::temp_directory_path() /
                   ("kiln_test_" + std::to_string(random()) + std::to_string(random()));
        } while (!std::filesystem::create_directory(path));
    }
    ~TempFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;

    std::filesystem::path path;
};
