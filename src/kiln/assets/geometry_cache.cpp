#include "kiln/assets/geometry_cache.h"

#include <cstring>
#include <utility>

#include "kiln/assets/levels.h"

namespace kiln {
namespace {

// Change it when meshes are read or simplified in another way, or when these files change.
constexpr uint64_t kVersion = 2;

// Each part starts with this, followed by a LevelHeader for each level, and then by the vertices,
// the indices, the skin, the vertices of levels, and the indices of each level.
struct PartHeader {
    uint64_t vertices = 0;
    uint64_t indices = 0;
    uint64_t skin = 0;
    uint64_t level_vertices = 0;
    uint64_t levels = 0;
};
struct LevelHeader {
    uint64_t indices = 0;
    uint32_t vertex_count = 0;
    float error = 0.0f;
};

class Reader {
public:
    explicit Reader(const std::string& file) : file_(file) {}

    template <typename T>
    bool read(T& value) {
        return copy(&value, sizeof(T));
    }
    template <typename T>
    bool read(std::vector<T>& list, uint64_t count) {
        if ((file_.size() - at_) / sizeof(T) < count) return false;
        list.resize(count);
        return count == 0 || copy(list.data(), count * sizeof(T));
    }

private:
    bool copy(void* to, size_t size) {
        if (file_.size() - at_ < size) return false;
        std::memcpy(to, file_.data() + at_, size);
        at_ += size;
        return true;
    }

    const std::string& file_;
    size_t at_ = 0;
};

bool read_part(Reader& reader, Geometry& part) {
    PartHeader header;
    if (!reader.read(header)) return false;
    std::vector<LevelHeader> levels;
    if (!reader.read(levels, header.levels)) return false;
    bool complete = reader.read(part.vertices, header.vertices) &&
                    reader.read(part.indices, header.indices) &&
                    reader.read(part.skin, header.skin) &&
                    reader.read(part.level_vertices, header.level_vertices);
    for (const LevelHeader& level : levels) {
        Geometry::Level& made = part.levels.emplace_back();
        made.error = level.error;
        made.vertex_count = level.vertex_count;
        complete = complete && reader.read(made.indices, level.indices);
    }
    return complete;
}

}  // namespace

const DiskCache& geometry_cache() {
    // Meshes with millions of triangles are normal, and each takes 100 MB.
    static const DiskCache cache(DiskCache::of_user("meshes"), ".kilnmesh", uint64_t{16} << 30);
    return cache;
}

std::string pack_geometry(const GeometryParts& parts) {
    std::string file;
    const auto add = [&](const void* data, size_t size) {
        if (size > 0) file.append(static_cast<const char*>(data), size);
    };
    const auto add_list = [&](const auto& list) {
        add(list.data(), list.size() * sizeof(list[0]));
    };
    const uint64_t count = parts.size();
    add(&count, sizeof(count));
    for (const auto& part : parts) {
        const PartHeader header{part->vertices.size(), part->indices.size(), part->skin.size(),
                                part->level_vertices.size(), part->levels.size()};
        add(&header, sizeof(header));
        for (const Geometry::Level& level : part->levels) {
            const LevelHeader about{level.indices.size(), level.vertex_count, level.error};
            add(&about, sizeof(about));
        }
        add_list(part->vertices);
        add_list(part->indices);
        add_list(part->skin);
        add_list(part->level_vertices);
        for (const Geometry::Level& level : part->levels) add_list(level.indices);
    }
    return file;
}

std::optional<GeometryParts> unpack_geometry(const std::string& file) {
    Reader reader(file);
    uint64_t count = 0;
    if (!reader.read(count)) return std::nullopt;
    GeometryParts parts;
    for (uint64_t i = 0; i < count; ++i) {
        auto part = std::make_shared<Geometry>();
        if (!read_part(reader, *part)) return std::nullopt;
        parts.push_back(std::move(part));
    }
    return parts;
}

std::optional<DiskCache::Key> geometry_key(const std::filesystem::path& file) {
    std::error_code error;
    // The same for every way to write it, or a game that is started from another folder would make
    // everything again.
    const std::string path = std::filesystem::canonical(file, error).generic_string();
    if (error) return std::nullopt;
    const uint64_t size = std::filesystem::file_size(file, error);
    if (error) return std::nullopt;
    const auto time = std::filesystem::last_write_time(file, error);
    if (error) return std::nullopt;
    const uint64_t numbers[] = {kVersion, size,
                                static_cast<uint64_t>(time.time_since_epoch().count())};
    DiskCache::Key key;
    key.add(numbers, sizeof(numbers));
    key.add(path.data(), path.size());
    return key;
}

void add_levels(Geometry& geometry, const DiskCache& cache) {
    if (geometry.indices.size() < kWorthKeeping) {
        add_levels(geometry);
        return;
    }
    DiskCache::Key key;
    const uint64_t version = kVersion;
    key.add(&version, sizeof(version));
    key.add(geometry.vertices.data(), geometry.vertices.size() * sizeof(Vertex));
    key.add(geometry.indices.data(), geometry.indices.size() * sizeof(uint32_t));
    key.add(geometry.skin.data(), geometry.skin.size() * sizeof(VertexSkin));
    if (const std::optional<std::string> file = cache.load(key)) {
        const std::optional<GeometryParts> known = unpack_geometry(*file);
        if (known && known->size() == 1) {
            geometry = *known->front();
            return;
        }
    }
    add_levels(geometry);
    cache.store(key, pack_geometry({std::make_shared<Geometry>(geometry)}));
}

}  // namespace kiln
