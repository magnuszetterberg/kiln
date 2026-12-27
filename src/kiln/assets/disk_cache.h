#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace kiln {

// What takes long to make, on disk, so that it is only made once on a computer. Nothing in it is
// needed: files that are missing or damaged are made again.
class DiskCache {
public:
    // Identifies what something is made from, and how.
    struct Key {
        uint64_t parts[2] = {};
        // Adds something that the result depends on.
        void add(const void* data, size_t size);
    };
    static constexpr uint64_t kDefaultLimit = uint64_t{4} << 30;

    // Without a folder, it keeps nothing. When all files together have more bytes than the limit,
    // it deletes those that have not been used for the longest time. What this program has used
    // stays, or a game with more than that would make some of it at every start.
    DiskCache(std::filesystem::path folder, std::string suffix, uint64_t limit = kDefaultLimit);

    // A folder with this name for all games of the current user. Empty if there is none.
    static std::filesystem::path of_user(const char* name);

    std::optional<std::string> load(const Key& key) const;
    void store(const Key& key, std::string_view contents) const;

private:
    std::filesystem::path path(const Key& key) const;
    void remove_oldest() const;

    std::filesystem::path folder_;
    std::string suffix_;
    uint64_t limit_;
    std::filesystem::file_time_type started_ = std::filesystem::file_time_type::clock::now();
};

}  // namespace kiln
