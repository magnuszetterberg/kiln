#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

#include "kiln/assets/disk_cache.h"
#include "kiln/assets/texture.h"

namespace kiln {

// Compressed images on disk.
class TextureCache {
public:
    // See DiskCache.
    explicit TextureCache(std::filesystem::path folder, uint64_t limit = DiskCache::kDefaultLimit);

    // The one for all games of the current user.
    static const TextureCache& of_user();

    // Of the contents of an image file and what it is used for.
    static DiskCache::Key key(std::string_view file, TextureUse use);
    std::optional<Texture> load(const DiskCache::Key& key) const;
    void store(const DiskCache::Key& key, const Texture& texture) const;

private:
    DiskCache files_;
};

}  // namespace kiln
