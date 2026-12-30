#include "kiln/render/mesh_store.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/packing.hpp>
#include <iterator>
#include <unordered_set>
#include <utility>

#include "kiln/assets/levels.h"
#include "kiln/assets/terrain.h"
#include "kiln/core/parallel.h"
#include "kiln/render/gpu_device.h"

namespace kiln {
namespace {

constexpr uint64_t kMegabyte = uint64_t{1} << 20;
// If all meshes need less than this, they are always there.
constexpr uint64_t kAlwaysFits = 512 * kMegabyte;
// Shaders cannot see more of a buffer than this.
constexpr uint64_t kMostVertexBytes = (uint64_t{4} << 30) - kMegabyte;
// So much takes a graphics card with PCI Express 3 about 3 milliseconds, next to other work.
constexpr uint64_t kPerFrame = 24 * kMegabyte;
// The CPU keeps a copy of what is on its way.
constexpr uint64_t kAtOnce = 256 * kMegabyte;
// Goes through another buffer when gaps are closed.
constexpr uint64_t kMoved = 32 * kMegabyte;
// How much simpler everything gets in one step if there is not enough room.
constexpr float kSimpler = 1.25f;
constexpr uint64_t kVertex = sizeof(PackedVertex);
constexpr uint64_t kIndex = sizeof(uint32_t);
constexpr uint64_t kMoveNumbers = sizeof(ShapeMove) / sizeof(uint32_t);

nvrhi::BufferDesc structured(const char* name, uint64_t stride) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return desc;
}

// Some must stay free: a better version arrives while the one before is still in use.
uint64_t with_spare(uint64_t size) {
    return size + size / 8;
}

const std::vector<uint32_t>& indices_at(const Geometry& mesh, uint32_t level) {
    return level == 0 ? mesh.indices : mesh.levels[level - 1].indices;
}

std::vector<BoneBounds> bone_bounds(const Geometry& mesh) {
    std::map<uint32_t, Bounds> boxes;
    for (size_t i = 0; i < mesh.skin.size(); ++i) {
        const glm::vec3 position = mesh.vertices[i].position;
        for (int j = 0; j < 4; ++j) {
            if (mesh.skin[i].weights[j] <= 0.0f) continue;
            Bounds& box =
                boxes.try_emplace(mesh.skin[i].binds[j], Bounds{position, position}).first->second;
            box = {glm::min(box.low, position), glm::max(box.high, position)};
        }
    }
    std::vector<BoneBounds> bones;
    for (const auto& [bind, box] : boxes) bones.push_back({bind, box});
    return bones;
}

// Folds a direction onto a square. See vertices.glsl.
glm::vec2 fold(glm::vec3 direction) {
    const glm::vec3 size = glm::abs(direction);
    const float sum = size.x + size.y + size.z;
    // Also if one is not a number.
    if (!(sum > 0.0f)) return {0.0f, 0.0f};
    const glm::vec3 n = direction / sum;
    if (n.z >= 0.0f) return {n.x, n.y};
    return {(1.0f - std::abs(n.y)) * (n.x >= 0.0f ? 1.0f : -1.0f),
            (1.0f - std::abs(n.x)) * (n.y >= 0.0f ? 1.0f : -1.0f)};
}

}  // namespace

PackedVertex pack_vertex(const Vertex& vertex, uint32_t number, const Slide* slide) {
    PackedVertex packed;
    packed.position = vertex.position;
    packed.normal = glm::packSnorm2x16(fold(vertex.normal));
    packed.uv = {vertex.u, vertex.v};
    if (vertex.tangent.w != 0.0f) {
        const glm::uvec2 place(glm::round((fold(glm::vec3(vertex.tangent)) + 1.0f) * 1023.0f));
        packed.tangent =
            place.x | place.y << 11 | (vertex.tangent.w > 0.0f ? 1u << 22 : 0u) | 1u << 23;
    }
    if (slide != nullptr && slide->target != number) {
        packed.tangent |= slide->code << 24;
        packed.slide = static_cast<int32_t>(slide->target - number);
    }
    return packed;
}

std::optional<MeshStore::Block> MeshStore::Pool::take(uint64_t count) {
    if (count == 0) return Block{};
    for (auto gap = free.begin(); gap != free.end(); ++gap) {
        if (gap->second < count) continue;
        const Block block{gap->first, count};
        const uint64_t rest = gap->second - count;
        free.erase(gap);
        if (rest > 0) free.emplace(block.first + count, rest);
        return block;
    }
    return std::nullopt;
}

void MeshStore::Pool::give_back(Block block) {
    if (block.count == 0) return;
    auto next = free.lower_bound(block.first);
    if (next != free.end() && block.first + block.count == next->first) {
        block.count += next->second;
        next = free.erase(next);
    }
    if (next != free.begin()) {
        const auto before = std::prev(next);
        if (before->first + before->second == block.first) {
            before->second += block.count;
            return;
        }
    }
    free.emplace(block.first, block.count);
}

uint64_t MeshStore::Pool::used() const {
    uint64_t gaps = 0;
    for (const auto& [first, count] : free) gaps += count;
    return size - gaps;
}

MeshStore::MeshStore(nvrhi::IDevice* device, uint64_t limit) : device_(device), limit_(limit) {
    vertices_.stride = kVertex;
    vertices_.desc = structured("vertices", kVertex);
    vertices_.desc.canHaveUAVs = true;
    indices_.stride = kIndex;
    indices_.desc.debugName = "indices";
    indices_.desc.isIndexBuffer = true;
    indices_.desc.initialState = nvrhi::ResourceStates::IndexBuffer;
    indices_.desc.keepInitialState = true;
    skins_.stride = sizeof(VertexSkin);
    skins_.desc = structured("skins", sizeof(VertexSkin));
    shapes_.stride = sizeof(uint32_t);
    shapes_.desc = structured("blend shapes", sizeof(uint32_t));
}

uint64_t MeshStore::vertices_of(const Geometry& mesh, uint32_t best) {
    return best == 0 ? mesh.vertices.size() + mesh.level_vertices.size()
                     : mesh.levels[best - 1].vertex_count;
}

uint64_t MeshStore::indices_of(const Geometry& mesh, uint32_t best) {
    uint64_t count = 0;
    for (uint32_t i = best; i <= mesh.levels.size(); ++i) count += indices_at(mesh, i).size();
    return count;
}

uint64_t MeshStore::bytes_of(const Geometry& mesh, uint32_t best) {
    return vertices_of(mesh, best) * kVertex + indices_of(mesh, best) * kIndex;
}

uint32_t MeshStore::level_count(const Entry& entry) {
    return static_cast<uint32_t>(entry.levels.size());
}

size_t MeshStore::add(std::shared_ptr<const Geometry> mesh) {
    Entry entry;
    for (const Geometry::Level& level : mesh->levels) {
        entry.levels.push_back({static_cast<uint32_t>(level.indices.size()), 0, level.error});
    }
    entry.id = next_id_++;
    entry.best = level_count(entry);
    entry.mesh = std::move(mesh);
    const auto unused = std::find_if(entries_.begin(), entries_.end(),
                                     [](const Entry& one) { return one.mesh == nullptr; });
    const size_t index = static_cast<size_t>(unused - entries_.begin());
    by_mesh_[entry.mesh.get()] = index;
    if (unused == entries_.end()) {
        entries_.push_back(std::move(entry));
    } else {
        *unused = std::move(entry);
    }
    return index;
}

void MeshStore::choose_targets(const Needs& needs) {
    for (Entry& entry : entries_) {
        entry.wanted = entry.stays;
        entry.target = 0;
        entry.pixel_size = 0.0f;
    }
    for (size_t i = 0; i < meshes_.size(); ++i) {
        Entry& entry = entries_[shown_[shown_.size() - meshes_.size() + i]];
        const float size = streams_ ? needs.pixel_sizes[i] : 0.0f;
        // The same mesh can be in the list twice.
        entry.pixel_size = entry.wanted && !entry.stays ? std::min(entry.pixel_size, size) : size;
        entry.wanted = true;
    }
    // In a hurry, the result must not depend on what came before.
    const float before = std::exchange(scale_, 1.0f) * (needs.hurry ? 0.0f : 1.0f);
    if (!streams_) return;
    // Everything is a little simpler if there is not enough room.
    for (; scale_ < 1e6f; scale_ *= kSimpler) {
        const float error =
            std::max(needs.allowed_error, scale_ > 1.0f ? 0.1f : 0.0f) * kAhead * scale_;
        uint64_t vertices = 0;
        uint64_t indices = 0;
        for (Entry& entry : entries_) {
            if (!entry.wanted) continue;
            entry.target = level_count(entry);
            if (entry.pixel_size < INFINITY) {
                entry.target =
                    static_cast<uint32_t>(level_for(entry.levels, entry.pixel_size * error));
            }
            vertices += vertices_of(*entry.mesh, entry.target);
            indices += indices_of(*entry.mesh, entry.target);
        }
        // Better than before only if there is clearly enough room, or it would change all the time.
        const auto fits = [&](uint64_t size, const Pool& pool) {
            return with_spare(size) + (scale_ < before ? size / 6 : 0) <= pool.size;
        };
        if (fits(vertices, vertices_) && fits(indices, indices_)) return;
    }
}

void MeshStore::give_back(Entry& entry) {
    vertices_.give_back(entry.vertices);
    indices_.give_back(entry.indices);
    skins_.give_back(entry.skin);
    shapes_.give_back(entry.shapes);
    entry.vertices = entry.indices = entry.skin = entry.shapes = {};
    entry.is_there = false;
}

void MeshStore::trim() {
    for (size_t i = 0; i < entries_.size(); ++i) {
        Entry& entry = entries_[i];
        if (entry.mesh == nullptr || (arriving_ && arriving_->entry == i)) continue;
        if (!entry.wanted) {
            give_back(entry);
            by_mesh_.erase(entry.mesh.get());
            entry = {};
            continue;
        }
        if (!entry.is_there || entry.best >= entry.target) continue;
        const auto shorten = [](Pool& pool, Block& block, uint64_t count) {
            pool.give_back({block.first + count, block.count - count});
            block.count = count;
        };
        shorten(vertices_, entry.vertices, vertices_of(*entry.mesh, entry.target));
        shorten(indices_, entry.indices, indices_of(*entry.mesh, entry.target));
        entry.best = entry.target;
        changed_ = true;
    }
}

std::vector<MeshStore::Block*> MeshStore::blocks_of(Block Entry::*block,
                                                    Block Arriving::*arriving) {
    std::vector<Block*> blocks;
    for (Entry& entry : entries_) {
        if ((entry.*block).count > 0) blocks.push_back(&(entry.*block));
    }
    if (arriving_ && arriving != nullptr && ((*arriving_).*arriving).count > 0) {
        blocks.push_back(&((*arriving_).*arriving));
    }
    std::sort(blocks.begin(), blocks.end(),
              [](const Block* a, const Block* b) { return a->first < b->first; });
    return blocks;
}

void MeshStore::move_all(Pool& pool, Block Entry::*block, Block Arriving::*arriving, uint64_t size,
                         const Send& send) {
    nvrhi::BufferDesc desc = pool.desc;
    desc.byteSize = std::max<uint64_t>((size + (&pool == &vertices_ ? room_ : 0)) * pool.stride,
                                       std::max<uint64_t>(pool.stride, 16));
    const nvrhi::BufferHandle target = create_buffer(device_, desc);
    std::vector<Block*> blocks = blocks_of(block, arriving);
    uint64_t next = 0;
    if (!blocks.empty()) {
        send([&](nvrhi::ICommandList* list) {
            for (Block* one : blocks) {
                list->copyBuffer(target, next * pool.stride, pool.buffer, one->first * pool.stride,
                                 one->count * pool.stride);
                one->first = next;
                next += one->count;
            }
        });
    }
    pool.buffer = target;
    pool.size = size;
    pool.free.clear();
    if (size > next) pool.free.emplace(next, size - next);
    replaced_ = changed_ = true;
}

void MeshStore::close_gaps(Pool& pool, Block Entry::*block, Block Arriving::*arriving,
                           const Send& send) {
    std::vector<Block*> blocks = blocks_of(block, arriving);
    // A copy may not overlap itself, and there may be no memory left for a second buffer.
    nvrhi::BufferDesc desc = structured("moving meshes", pool.stride);
    desc.byteSize = kMoved / pool.stride * pool.stride;
    const nvrhi::BufferHandle between = create_buffer(device_, desc);
    uint64_t next = 0;
    send([&](nvrhi::ICommandList* list) {
        for (Block* one : blocks) {
            const uint64_t most = desc.byteSize / pool.stride;
            for (uint64_t done = 0; one->first != next && done < one->count; done += most) {
                const uint64_t bytes = std::min(most, one->count - done) * pool.stride;
                list->copyBuffer(between, 0, pool.buffer, (one->first + done) * pool.stride, bytes);
                list->copyBuffer(pool.buffer, (next + done) * pool.stride, between, 0, bytes);
            }
            one->first = next;
            next += one->count;
        }
    });
    pool.free.clear();
    if (pool.size > next) pool.free.emplace(next, pool.size - next);
    changed_ = true;
}

std::optional<MeshStore::Block> MeshStore::take(Pool& pool, Block Entry::*block,
                                                Block Arriving::*arriving, uint64_t count,
                                                const Send& send) {
    if (const auto found = pool.take(count)) return found;
    trim();
    if (const auto found = pool.take(count)) return found;
    if (pool.used() + count > pool.size) return std::nullopt;
    close_gaps(pool, block, arriving, send);
    return pool.take(count);
}

uint64_t MeshStore::send_some(uint64_t most, const Send& send) {
    Arriving& next = *arriving_;
    Entry& entry = entries_[next.entry];
    const Geometry& mesh = *entry.mesh;
    const uint64_t own = mesh.level_vertices.size();
    const uint64_t vertex_bytes = next.vertices.count * kVertex;
    const uint64_t all_bytes = vertex_bytes + next.indices.count * kIndex;
    const uint64_t before = next.sent;
    send([&](nvrhi::ICommandList* list) {
        std::vector<PackedVertex> packed;
        // Those of levels come first.
        while (next.sent < vertex_bytes && next.sent - before < most) {
            const uint64_t first = next.sent / kVertex;
            const bool of_levels = first < own;
            const std::vector<Vertex>& from = of_levels ? mesh.level_vertices : mesh.vertices;
            const uint64_t place = of_levels ? first : first - own;
            const uint64_t end =
                std::min<uint64_t>(from.size() - place, next.vertices.count - first);
            const uint64_t count =
                std::min(end, std::max<uint64_t>((most - (next.sent - before)) / kVertex, 1));
            packed.resize(count);
            constexpr uint64_t kTogether = 8192;
            parallel_for((count + kTogether - 1) / kTogether, [&](size_t part) {
                const uint64_t last = std::min(count, (part + 1) * kTogether);
                for (uint64_t i = part * kTogether; i < last; ++i) {
                    const uint64_t number = place + i;
                    const bool has_slide = !of_levels && !mesh.slides.empty();
                    packed[i] = pack_vertex(from[number], static_cast<uint32_t>(number),
                                            has_slide ? &mesh.slides[number] : nullptr);
                }
            });
            list->writeBuffer(vertices_.buffer, packed.data(), count * kVertex,
                              (next.vertices.first + first) * kVertex);
            next.sent += count * kVertex;
        }
        uint64_t start = vertex_bytes;  // of the level, from the simplest one
        std::vector<uint32_t> numbers;
        for (uint32_t level = level_count(entry); next.sent < all_bytes; --level) {
            const std::vector<uint32_t>& from = indices_at(mesh, level);
            const uint64_t end = start + from.size() * kIndex;
            while (next.sent >= start && next.sent < end && next.sent - before < most) {
                const uint64_t first = (next.sent - start) / kIndex;
                const uint64_t count =
                    std::min(from.size() - first,
                             std::max<uint64_t>((most - (next.sent - before)) / kIndex, 1));
                const uint32_t* data = &from[first];
                if (own > 0) {
                    // On the CPU, the vertices of levels have the last numbers.
                    const uint32_t rest = static_cast<uint32_t>(mesh.vertices.size());
                    numbers.assign(data, data + count);
                    for (uint32_t& number : numbers) {
                        number =
                            number < rest ? number + static_cast<uint32_t>(own) : number - rest;
                    }
                    data = numbers.data();
                }
                list->writeBuffer(indices_.buffer, data, count * kIndex,
                                  next.indices.first * kIndex + (next.sent - vertex_bytes));
                next.sent += count * kIndex;
            }
            if (next.sent - before >= most || level == 0) break;
            start = end;
        }
    });
    const uint64_t sent = next.sent - before;
    if (next.sent < all_bytes) return sent;
    vertices_.give_back(entry.vertices);
    indices_.give_back(entry.indices);
    entry.vertices = next.vertices;
    entry.indices = next.indices;
    entry.best = next.best;
    entry.is_there = true;
    arriving_.reset();
    changed_ = true;
    return sent;
}

bool MeshStore::start_next(const Send& send) {
    // At first what is not there at all, and then what looks the worst.
    size_t worst = SIZE_MAX;
    float most = -1.0f;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const Entry& entry = entries_[i];
        if (!entry.wanted || (entry.is_there && entry.best <= entry.target)) continue;
        const float error = !entry.is_there ? INFINITY
                            : entry.pixel_size > 0.0f
                                ? entry.levels[entry.best - 1].error / entry.pixel_size
                                : 1e9f;
        if (error <= most) continue;
        most = error;
        worst = i;
    }
    if (worst == SIZE_MAX) return false;
    const auto prepare = [&](uint32_t best) {
        const Geometry& mesh = *entries_[worst].mesh;
        const auto vertices =
            take(vertices_, &Entry::vertices, &Arriving::vertices, vertices_of(mesh, best), send);
        if (!vertices) return false;
        // Taking indices never moves vertices.
        const auto indices =
            take(indices_, &Entry::indices, &Arriving::indices, indices_of(mesh, best), send);
        if (!indices) {
            vertices_.give_back(*vertices);
            return false;
        }
        arriving_ = Arriving{worst, best, *vertices, *indices, 0};
        return true;
    };
    Entry& entry = entries_[worst];
    // With gaps between the blocks there can be less room than there should be.
    const uint32_t end = entry.is_there ? entry.best : level_count(entry) + 1;
    for (uint32_t best = entry.target; best < end; ++best) {
        if (prepare(best)) return true;
    }
    return false;
}

void MeshStore::send_all(const Send& send) {
    uint64_t sent = 0;
    while (arriving_ || start_next(send)) {
        sent += send_some(kAtOnce, send);
        if (sent < kAtOnce) continue;
        device_->waitForIdle();
        device_->runGarbageCollection();
        sent = 0;
    }
}

MeshRange MeshStore::range_of(const Entry& entry) const {
    MeshRange range;
    range.bounds = entry.bounds;
    range.id = entry.id;
    range.missing = entry.best;
    range.first_vertex = static_cast<int32_t>(entry.vertices.first);
    range.vertex_count = static_cast<uint32_t>(entry.vertices.count);
    if (entry.skin.count > 0) range.first_skin = static_cast<uint32_t>(entry.skin.first);
    if (entry.shapes.count > 0) range.first_shape = static_cast<uint32_t>(entry.shapes.first);
    if (!entry.is_there) return range;
    range.slides = !entry.mesh->slides.empty();
    if (!entry.mesh->regions.empty()) range.geometry = entry.mesh.get();
    range.levels.resize(entry.levels.size() - entry.best);
    uint32_t next = static_cast<uint32_t>(entry.indices.first);
    for (uint32_t level = level_count(entry); level > entry.best; --level) {
        MeshLevel& made = range.levels[level - entry.best - 1];
        made = entry.levels[level - 1];
        made.first_index = next;
        next += made.index_count;
    }
    range.first_index = next;
    range.index_count = static_cast<uint32_t>(indices_at(*entry.mesh, entry.best).size());
    return range;
}

std::span<const MeshPart> MeshStore::parts(size_t mesh, size_t level) {
    Entry& entry = entries_[shown_[mesh]];
    entry.parts.resize(entry.levels.size() + 1);
    level += entry.best;
    std::vector<MeshPart>& parts = entry.parts[level];
    if (!parts.empty()) return parts;
    const Geometry& geometry = *entry.mesh;
    const std::vector<uint32_t>& indices = indices_at(geometry, static_cast<uint32_t>(level));
    const size_t own = geometry.vertices.size();
    const auto add = [&](uint32_t first, uint32_t count) {
        MeshPart& part =
            parts.emplace_back(MeshPart{{glm::vec3(INFINITY), glm::vec3(-INFINITY)}, first, count});
        for (uint32_t i = first; i < first + count; ++i) {
            const uint32_t index = indices[i];
            const glm::vec3 place = index < own ? geometry.vertices[index].position
                                                : geometry.level_vertices[index - own].position;
            part.bounds.low = glm::min(part.bounds.low, place);
            part.bounds.high = glm::max(part.bounds.high, place);
        }
    };
    const uint32_t all = static_cast<uint32_t>(indices.size());
    if (geometry.regions.empty()) {
        for (uint32_t i = 0; i < all; i += kMeshPart) add(i, std::min(kMeshPart, all - i));
        return parts;
    }
    for (uint32_t number = 0; number < geometry.regions.size();) {
        const uint32_t end = geometry.regions[number].end;
        const Geometry::RegionLevel& region =
            geometry.region_levels[number * (geometry.levels.size() + 1) + level];
        const bool is_leaf = end == number + 1;
        // Halves of a little more would often be far too small.
        if (!is_leaf && region.count > kMeshPart * 3 / 2) {
            ++number;
            continue;
        }
        if (region.count > 0) {
            parts.push_back({{region.low, region.high}, region.first, region.count});
        }
        number = end;
    }
    return parts;
}

void MeshStore::set_meshes(const Meshes& meshes) {
    const size_t builtin = builtin_meshes().size();
    if (entries_.empty()) {
        for (const std::string& name : builtin_meshes()) {
            Geometry mesh = make_builtin_mesh(name);
            add_levels(mesh);
            shown_.push_back(add(std::make_shared<Geometry>(std::move(mesh))));
        }
        add(std::make_shared<Geometry>(make_patch_triangles()));
        add(std::make_shared<Geometry>(make_block_triangles()));
        for (size_t i = 0; i < entries_.size(); ++i) {
            entries_[i].stays = true;
            added_.push_back(i);
        }
    } else if (meshes == meshes_) {
        return;
    }
    shown_.resize(builtin);
    uint64_t total = 0;
    for (const std::shared_ptr<const Geometry>& mesh : meshes) {
        const auto found = by_mesh_.find(mesh.get());
        shown_.push_back(found != by_mesh_.end() ? found->second : add(mesh));
        if (found == by_mesh_.end()) added_.push_back(shown_.back());
        total += bytes_of(*mesh, 0);
    }
    meshes_ = meshes;
    streams_ = total > std::min(kAlwaysFits, limit_ / 2);
    changed_ = true;
    parallel_for(added_.size(), [&](size_t i) {
        Entry& entry = entries_[added_[i]];
        entry.bounds = {glm::vec3(INFINITY), glm::vec3(-INFINITY)};
        for (const Vertex& vertex : entry.mesh->vertices) {
            entry.bounds.low = glm::min(entry.bounds.low, vertex.position);
            entry.bounds.high = glm::max(entry.bounds.high, vertex.position);
        }
        entry.bones = bone_bounds(*entry.mesh);
    });
}

// Once, for as long as the scene has the same meshes. To grow, there would have to be memory for
// the old buffer and the new one at the same time.
void MeshStore::make_room() {
    uint64_t vertices = 0, indices = 0, least_vertices = 0, least_indices = 0;
    std::unordered_set<const Geometry*> seen;
    const auto count = [&](const Entry& entry) {
        if (!seen.insert(entry.mesh.get()).second) return;
        const uint32_t simplest = entry.stays ? 0 : level_count(entry);
        vertices += vertices_of(*entry.mesh, 0);
        indices += indices_of(*entry.mesh, 0);
        least_vertices += vertices_of(*entry.mesh, simplest);
        least_indices += indices_of(*entry.mesh, simplest);
    };
    for (const Entry& entry : entries_) {
        if (entry.mesh != nullptr && entry.stays) count(entry);
    }
    for (const size_t i : shown_) count(entries_[i]);
    vertices = with_spare(vertices);
    indices = with_spare(indices);
    const double share = std::min(
        static_cast<double>(limit_) / static_cast<double>(vertices * kVertex + indices * kIndex),
        1.0);
    // Meshes without simpler levels can need more than they should.
    const auto part = [&](uint64_t all, uint64_t least) {
        return std::max(static_cast<uint64_t>(static_cast<double>(all) * share), with_spare(least));
    };
    vertices = std::min(part(vertices, least_vertices), kMostVertexBytes / kVertex - room_);
    indices = part(indices, least_indices);
    if (vertices <= vertices_.size && indices <= indices_.size && room_is_there_) return;
    // The old ones go first, so everything is sent again.
    for (Entry& entry : entries_) {
        vertices_.give_back(entry.vertices);
        indices_.give_back(entry.indices);
        entry.vertices = entry.indices = {};
        entry.is_there = false;
    }
    arriving_.reset();
    vertices_.buffer = indices_.buffer = nullptr;
    device_->waitForIdle();
    device_->runGarbageCollection();
    const auto make = [&](Pool& pool, uint64_t size, uint64_t more) {
        pool.size = size;
        pool.desc.byteSize = (pool.size + more) * pool.stride;
        pool.buffer = create_buffer(device_, pool.desc);
        pool.free = {{0, pool.size}};
    };
    make(vertices_, vertices, room_);
    make(indices_, indices, 0);
    room_is_there_ = true;
    replaced_ = changed_ = is_empty_ = true;
}

void MeshStore::reserve(Pool& pool, Block Entry::*block, Block Arriving::*arriving, uint64_t count,
                        bool again, const Send& send) {
    const uint64_t needed = pool.used() + count;
    if (needed <= pool.size && pool.buffer && !again) return;
    const uint64_t size = pool.buffer ? needed + needed / 4 : needed;
    move_all(pool, block, arriving, std::max(size, pool.size), send);
}

void MeshStore::send_movements(const std::vector<size_t>& added, const Send& send) {
    const auto shape_size = [](const Geometry& mesh) -> uint64_t {
        if (mesh.shapes.moves.empty()) return 0;
        return mesh.shapes.first.size() + mesh.shapes.moves.size() * kMoveNumbers;
    };
    uint64_t skins = 0;
    uint64_t shapes = 0;
    for (const size_t i : added) {
        skins += entries_[i].mesh->skin.size();
        shapes += shape_size(*entries_[i].mesh);
    }
    reserve(skins_, &Entry::skin, nullptr, skins, false, send);
    reserve(shapes_, &Entry::shapes, nullptr, shapes, false, send);
    const auto write = [&](const Pool& pool, const void* data, uint64_t count, uint64_t first) {
        send([&](nvrhi::ICommandList* list) {
            list->writeBuffer(pool.buffer, data, count * pool.stride, first * pool.stride);
        });
    };
    for (const size_t i : added) {
        Entry& entry = entries_[i];
        const Geometry& mesh = *entry.mesh;
        if (!mesh.skin.empty()) {
            entry.skin = *take(skins_, &Entry::skin, nullptr, mesh.skin.size(), send);
            write(skins_, mesh.skin.data(), entry.skin.count, entry.skin.first);
        }
        const uint64_t size = shape_size(mesh);
        if (size == 0) continue;
        entry.shapes = *take(shapes_, &Entry::shapes, nullptr, size, send);
        // The shader finds the moves of a vertex counted from the first number.
        const uint64_t before = mesh.shapes.first.size();
        std::vector<uint32_t> first;
        first.reserve(before);
        for (const uint32_t move : mesh.shapes.first) {
            first.push_back(static_cast<uint32_t>(before + move * kMoveNumbers));
        }
        write(shapes_, first.data(), before, entry.shapes.first);
        write(shapes_, mesh.shapes.moves.data(), size - before, entry.shapes.first + before);
    }
}

bool MeshStore::update(const Needs& needs, const Send& send) {
    replaced_ = false;
    const std::vector<size_t> added = std::exchange(added_, {});
    const bool streamed = std::exchange(streamed_, streams_);
    const bool looks = streams_ || streamed || changed_;
    if (needs.room > room_) {
        room_ = needs.room + needs.room / 2;
        room_is_there_ = false;
    }
    if (streams_ && (changed_ || !room_is_there_)) make_room();
    if (looks) choose_targets(needs);
    if (!added.empty()) trim();
    if (!streams_) {
        uint64_t vertices = 0, indices = 0;
        for (const Entry& entry : entries_) {
            // Some can be there without their best levels, if other large meshes have just gone.
            if (!entry.wanted || (entry.is_there && entry.best == 0)) continue;
            vertices += vertices_of(*entry.mesh, 0);
            indices += indices_of(*entry.mesh, 0);
        }
        reserve(vertices_, &Entry::vertices, &Arriving::vertices, vertices, !room_is_there_, send);
        reserve(indices_, &Entry::indices, &Arriving::indices, indices, false, send);
        room_is_there_ = true;
    }
    send_movements(added, send);
    settled_ = true;
    // What is new must be there at once, because there is nothing to show instead.
    const bool shows_nothing = std::exchange(is_empty_, false) || !added.empty();
    if (needs.hurry || !streams_ || shows_nothing) {
        if (looks) send_all(send);
    } else {
        for (uint64_t sent = 0; sent < kPerFrame;) {
            if (!arriving_ && !start_next(send)) break;
            sent += send_some(kPerFrame - sent, send);
            settled_ = false;
        }
    }
    if (std::exchange(changed_, false)) {
        ranges_.clear();
        for (const size_t i : shown_) ranges_.push_back(range_of(entries_[i]));
        patch_ = range_of(entries_[builtin_meshes().size()]);
        block_ = range_of(entries_[builtin_meshes().size() + 1]);
        // The shader makes their vertices.
        patch_.first_vertex = block_.first_vertex = 0;
    }
    return replaced_;
}

}  // namespace kiln
