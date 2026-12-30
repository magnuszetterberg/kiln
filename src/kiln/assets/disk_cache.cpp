#include "kiln/assets/disk_cache.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <random>
#include <utility>
#include <vector>

#include "kiln/core/hash.h"
#include "kiln/core/text.h"
#include "kiln/platform/file_time.h"
#include "kiln/platform/folders.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

uint64_t sum_of(std::string_view contents) {
    return hash_bytes(1, contents.data(), contents.size());
}

}  // namespace

void DiskCache::Key::add(const void* data, size_t size) {
    for (uint64_t i = 0; i < std::size(parts); ++i) {
        parts[i] = hash_bytes(mix_hash(parts[i], i), data, size);
    }
}

DiskCache::DiskCache(fs::path folder, std::string suffix, uint64_t limit)
    : folder_(std::move(folder)), suffix_(std::move(suffix)), limit_(limit) {}

fs::path DiskCache::of_user(const char* name) {
    const fs::path folder = user_cache_folder();
    return folder.empty() ? folder : folder / "kiln" / name;
}

fs::path DiskCache::path(const Key& key) const {
    std::string name(32, '0');
    std::snprintf(name.data(), name.size() + 1, "%016llx%016llx",
                  static_cast<unsigned long long>(key.parts[0]),
                  static_cast<unsigned long long>(key.parts[1]));
    return folder_ / (name + suffix_);
}

std::optional<std::string> DiskCache::load(const Key& key) const {
    if (folder_.empty()) return std::nullopt;
    Result<std::string> file = read_file(path(key));
    if (!file.ok()) return std::nullopt;
    std::string contents = std::move(file.value());
    // The sum of everything else is at the end.
    uint64_t sum = 0;
    if (contents.size() < sizeof(sum)) return std::nullopt;
    const size_t size = contents.size() - sizeof(sum);
    std::memcpy(&sum, contents.data() + size, sizeof(sum));
    contents.resize(size);
    if (sum != sum_of(contents)) return std::nullopt;
    // Shows remove_oldest that it is still used.
    std::error_code ignored;
    set_file_time(path(key), fs::file_time_type::clock::now(), ignored);
    return contents;
}

void DiskCache::store(const Key& key, std::string_view contents) const {
    if (folder_.empty()) return;
    const uint64_t sum = sum_of(contents);
    std::string bytes;
    bytes.reserve(contents.size() + sizeof(sum));
    bytes.append(contents);
    bytes.append(reinterpret_cast<const char*>(&sum), sizeof(sum));
    // Written next to its place first, because another game may read it at the same time. If it
    // cannot be written, it is made again next time.
    const fs::path target = path(key);
    fs::path unfinished = target;
    unfinished += "." + std::to_string(std::random_device{}());
    std::error_code error;
    if (!write_file(unfinished, bytes)) fs::rename(unfinished, target, error);
    fs::remove(unfinished, error);
    remove_oldest();
}

void DiskCache::remove_oldest() const {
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
        if (entry->path().extension() != suffix_) continue;
        std::error_code unknown;
        const uint64_t size = entry->file_size(unknown);
        const fs::file_time_type time = file_time(entry->path(), unknown);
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
