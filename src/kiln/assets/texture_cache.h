#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

#include "kiln/assets/texture.h"

namespace kiln {

// Compressed images on disk, so that each is only compressed once on a computer. Nothing in it is
// needed: files that are missing or damaged are made again.
class TextureCache {
public:
    // Identifies the contents of an image file and what it is used for.
    struct Key {
        uint64_t parts[2] = {};
    };
    static constexpr uint64_t kDefaultLimit = uint64_t{4} << 30;

    // Without a folder, it keeps nothing. When all files together have more bytes than the limit,
    // it deletes those that have not been used for the longest time. What this program has used
    // stays, or a game with more images than that would compress some of them at every start.
    explicit TextureCache(std::filesystem::path folder, uint64_t limit = kDefaultLimit);

    // The one for all games of the current user.
    static const TextureCache& of_user();

    static Key key(std::string_view file, TextureUse use);
    std::optional<Texture> load(const Key& key) const;
    void store(const Key& key, const Texture& texture) const;

private:
    std::filesystem::path path(const Key& key) const;
    void remove_oldest() const;

    std::filesystem::path folder_;
    uint64_t limit_;
    std::filesystem::file_time_type started_ = std::filesystem::file_time_type::clock::now();
};

}  // namespace kiln
