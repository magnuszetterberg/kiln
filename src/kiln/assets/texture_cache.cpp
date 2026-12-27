#include "kiln/assets/texture_cache.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "kiln/core/hash.h"
#include "kiln/core/text.h"
#include "kiln/platform/folders.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

// Change it when images are compressed or made smaller in another way.
constexpr uint64_t kVersion = 1;
constexpr const char* kSuffix = ".kilntexture";

// At the start of every file. All levels follow, from the largest to the smallest.
struct Header {
    uint64_t version = kVersion;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t use = 0;
    uint32_t format = 0;
    uint64_t sum = 0;  // of everything, with 0 in this place
};
static_assert(sizeof(Header) == 32);

uint64_t sum_of(Header header, std::string_view file) {
    header.sum = 0;
    const std::string_view levels = file.substr(sizeof(header));
    return hash_bytes(hash_bytes(0, &header, sizeof(header)), levels.data(), levels.size());
}

// Calls visit(levels, format) for everything that an image consists of.
template <typename AnyTexture, typename Visit>
void for_each_part(AnyTexture& texture, Visit visit) {
    visit(texture.levels, texture.format);
    if (texture.use == TextureUse::kNormal) visit(texture.agreement, PixelFormat::kBc4);
}

}  // namespace

TextureCache::TextureCache(fs::path folder, uint64_t limit)
    : folder_(std::move(folder)), limit_(limit) {}

const TextureCache& TextureCache::of_user() {
    const auto make = [] {
        const fs::path folder = user_cache_folder();
        return TextureCache(folder.empty() ? folder : folder / "kiln" / "textures");
    };
    static const TextureCache cache = make();
    return cache;
}

TextureCache::Key TextureCache::key(std::string_view file, TextureUse use) {
    Key key;
    for (uint64_t i = 0; i < std::size(key.parts); ++i) {
        const uint64_t start = mix_hash(mix_hash(i, kVersion), static_cast<uint64_t>(use));
        key.parts[i] = hash_bytes(start, file.data(), file.size());
    }
    return key;
}

fs::path TextureCache::path(const Key& key) const {
    std::string name(32, '0');
    std::snprintf(name.data(), name.size() + 1, "%016llx%016llx",
                  static_cast<unsigned long long>(key.parts[0]),
                  static_cast<unsigned long long>(key.parts[1]));
    return folder_ / (name + kSuffix);
}

std::optional<Texture> TextureCache::load(const Key& key) const {
    if (folder_.empty()) return std::nullopt;
    const Result<std::string> file = read_file(path(key));
    if (!file.ok()) return std::nullopt;
    const std::string& bytes = file.value();
    Header header;
    if (bytes.size() < sizeof(header)) return std::nullopt;
    std::memcpy(&header, bytes.data(), sizeof(header));
    if (header.version != kVersion || header.sum != sum_of(header, bytes)) return std::nullopt;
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
    // Shows remove_oldest that it is still used.
    std::error_code ignored;
    fs::last_write_time(path(key), fs::file_time_type::clock::now(), ignored);
    return texture;
}

void TextureCache::store(const Key& key, const Texture& texture) const {
    if (folder_.empty()) return;
    std::string bytes(sizeof(Header), '\0');
    for_each_part(texture, [&](const std::vector<std::vector<uint8_t>>& levels, PixelFormat) {
        for (const std::vector<uint8_t>& level : levels) {
            bytes.append(reinterpret_cast<const char*>(level.data()), level.size());
        }
    });
    Header header;
    header.width = texture.width;
    header.height = texture.height;
    header.use = static_cast<uint32_t>(texture.use);
    header.format = static_cast<uint32_t>(texture.format);
    header.sum = sum_of(header, bytes);
    std::memcpy(bytes.data(), &header, sizeof(header));
    // Written next to its place first, because another game may read it at the same time. If it
    // cannot be written, the image is compressed again next time.
    const fs::path target = path(key);
    fs::path unfinished = target;
    unfinished += "." + std::to_string(std::random_device{}());
    std::error_code error;
    if (!write_file(unfinished, bytes)) fs::rename(unfinished, target, error);
    fs::remove(unfinished, error);
    remove_oldest();
}

void TextureCache::remove_oldest() const {
    struct File {
        fs::file_time_type time;
        uint64_t size = 0;
        fs::path path;
    };
    std::vector<File> files;
    uint64_t total = 0;
    std::error_code error;
    for (fs::directory_iterator entry(folder_, error), end; !error && entry != end;
         entry.increment(error)) {
        if (entry->path().extension() != kSuffix) continue;
        std::error_code unknown;
        const uint64_t size = entry->file_size(unknown);
        const fs::file_time_type time = entry->last_write_time(unknown);
        // Another game may have removed it.
        if (unknown) continue;
        files.push_back({time, size, entry->path()});
        total += size;
    }
    if (total <= limit_) return;
    std::sort(files.begin(), files.end(),
              [](const File& a, const File& b) { return a.time < b.time; });
    for (const File& file : files) {
        if (total <= limit_ || file.time >= started_) return;
        fs::remove(file.path, error);
        total -= file.size;
    }
}

}  // namespace kiln
