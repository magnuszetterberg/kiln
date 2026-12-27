#include "kiln/assets/texture_cache.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace kiln {
namespace {

// Change it when images are compressed or made smaller in another way.
constexpr uint64_t kVersion = 2;

// At the start of every file. All levels follow, from the largest to the smallest.
struct Header {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t use = 0;
    uint32_t format = 0;
};
static_assert(sizeof(Header) == 16);

// Calls visit(levels, format) for everything that an image consists of.
template <typename AnyTexture, typename Visit>
void for_each_part(AnyTexture& texture, Visit visit) {
    visit(texture.levels, texture.format);
    if (texture.use == TextureUse::kNormal) visit(texture.agreement, PixelFormat::kBc4);
}

}  // namespace

TextureCache::TextureCache(std::filesystem::path folder, uint64_t limit)
    : files_(std::move(folder), ".kilntexture", limit) {}

const TextureCache& TextureCache::of_user() {
    static const TextureCache cache(DiskCache::of_user("textures"));
    return cache;
}

DiskCache::Key TextureCache::key(std::string_view file, TextureUse use) {
    const uint64_t how[] = {kVersion, static_cast<uint64_t>(use)};
    DiskCache::Key key;
    key.add(how, sizeof(how));
    key.add(file.data(), file.size());
    return key;
}

std::optional<Texture> TextureCache::load(const DiskCache::Key& key) const {
    const std::optional<std::string> file = files_.load(key);
    if (!file) return std::nullopt;
    const std::string& bytes = *file;
    Header header;
    if (bytes.size() < sizeof(header)) return std::nullopt;
    std::memcpy(&header, bytes.data(), sizeof(header));
    Texture texture;
    texture.width = header.width;
    texture.height = header.height;
    texture.use = static_cast<TextureUse>(header.use);
    texture.format = static_cast<PixelFormat>(header.format);
    size_t at = sizeof(header);
    bool complete = true;
    for_each_part(texture, [&](std::vector<std::vector<uint8_t>>& levels, PixelFormat format) {
        for (uint32_t i = 0; complete && i < level_count(texture.width, texture.height); ++i) {
            const size_t size = level_size(format, std::max(texture.width >> i, 1u),
                                           std::max(texture.height >> i, 1u));
            complete = bytes.size() - at >= size;
            if (!complete) return;
            const auto* from = reinterpret_cast<const uint8_t*>(bytes.data() + at);
            levels.emplace_back(from, from + size);
            at += size;
        }
    });
    if (!complete) return std::nullopt;
    return texture;
}

void TextureCache::store(const DiskCache::Key& key, const Texture& texture) const {
    Header header;
    header.width = texture.width;
    header.height = texture.height;
    header.use = static_cast<uint32_t>(texture.use);
    header.format = static_cast<uint32_t>(texture.format);
    std::string bytes(reinterpret_cast<const char*>(&header), sizeof(header));
    for_each_part(texture, [&](const std::vector<std::vector<uint8_t>>& levels, PixelFormat) {
        for (const std::vector<uint8_t>& level : levels) {
            bytes.append(reinterpret_cast<const char*>(level.data()), level.size());
        }
    });
    files_.store(key, bytes);
}

}  // namespace kiln
