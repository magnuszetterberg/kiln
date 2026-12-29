#include "kiln/assets/copies.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>
#include <optional>
#include <string_view>
#include <utility>

#include "kiln/assets/terrain.h"
#include "kiln/core/json.h"
#include "kiln/core/parallel.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

// Puts copies that are close together next to each other, along a line that visits every corner of
// a small cube before it goes on to the next one (Morton 1966).
std::vector<Copy> sorted_by_place(const std::vector<Copy>& copies) {
    constexpr uint32_t kBits = 21;
    glm::vec3 low(INFINITY);
    glm::vec3 high(-INFINITY);
    for (const Copy& copy : copies) {
        low = glm::min(low, copy.position);
        high = glm::max(high, copy.position);
    }
    const glm::vec3 size = high - low;
    const float cell =
        std::max({size.x, size.y, size.z, 1e-6f}) / static_cast<float>((1u << kBits) - 1);
    // Puts two empty bits after each one.
    const auto spread = [](uint64_t bits) {
        bits = (bits | bits << 32) & 0x1F00000000FFFF;
        bits = (bits | bits << 16) & 0x1F0000FF0000FF;
        bits = (bits | bits << 8) & 0x100F00F00F00F00F;
        bits = (bits | bits << 4) & 0x10C30C30C30C30C3;
        return (bits | bits << 2) & 0x1249249249249249;
    };
    std::vector<std::pair<uint64_t, uint32_t>> order;
    order.reserve(copies.size());
    for (const Copy& copy : copies) {
        const glm::uvec3 steps((copy.position - low) / cell);
        order.emplace_back(spread(steps.x) | spread(steps.y) << 1 | spread(steps.z) << 2,
                           static_cast<uint32_t>(order.size()));
    }
    std::sort(order.begin(), order.end());
    std::vector<Copy> sorted;
    sorted.reserve(copies.size());
    for (const auto& [code, index] : order) sorted.push_back(copies[index]);
    return sorted;
}

void include(CopyTiles::Node& all, const CopyTiles::Node& more) {
    all.box.low = glm::min(all.box.low, more.box.low);
    all.box.high = glm::max(all.box.high, more.box.high);
    all.largest = std::max(all.largest, more.largest);
    all.smallest = std::min(all.smallest, more.smallest);
}

// Reads the usual form of these files, a hundred times faster than as JSON of any kind. They can
// have millions of copies. Returns nothing if there is something else in it, or a mistake.
std::optional<std::vector<Copy>> read_plain(std::string_view text) {
    const char* at = text.data();
    const char* const end = at + text.size();
    const auto skip = [&] {
        while (at < end && (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t')) ++at;
    };
    const auto take = [&](std::string_view word) {
        skip();
        if (static_cast<size_t>(end - at) < word.size() ||
            std::string_view(at, word.size()) != word) {
            return false;
        }
        at += word.size();
        return true;
    };
    if (!take("{") || !take("\"copies\"") || !take(":") || !take("[")) return std::nullopt;
    std::vector<Copy> copies;
    while (!take("]")) {
        if (!copies.empty() && !take(",")) return std::nullopt;
        if (!take("[")) return std::nullopt;
        float values[5] = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        size_t count = 0;
        do {
            skip();
            // JSON has no numbers such as inf, .5, or 01.
            const char* const digits = at < end && *at == '-' ? at + 1 : at;
            if (digits >= end || *digits < '0' || *digits > '9' || count == std::size(values)) {
                return std::nullopt;
            }
            if (*digits == '0' && digits + 1 < end && digits[1] >= '0' && digits[1] <= '9') {
                return std::nullopt;
            }
            const auto [next, problem] = decimal_from_chars(at, end, values[count++]);
            if (problem != std::errc() || next[-1] == '.') return std::nullopt;
            at = next;
        } while (take(","));
        if (!take("]") || count < 3 || values[4] <= 0.0f) return std::nullopt;
        copies.push_back({{values[0], values[1], values[2]}, values[3], values[4]});
    }
    if (!take("}")) return std::nullopt;
    skip();
    return at == end ? std::optional(std::move(copies)) : std::nullopt;
}

}  // namespace

glm::mat4 Copy::matrix() const {
    glm::mat4 matrix = glm::translate(glm::mat4(1.0f), position);
    matrix = glm::rotate(matrix, glm::radians(turn), glm::vec3(0, 1, 0));
    return glm::scale(matrix, glm::vec3(size));
}

std::vector<Copy> load_copies(const std::filesystem::path& path, Errors& errors) {
    if (const Result<std::string> text = read_file(path); text.ok()) {
        if (std::optional<std::vector<Copy>> copies = read_plain(text.value())) return *copies;
    }
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return {};
    }
    const JsonDocument& document = loaded.value();
    const std::string example = "write {\"copies\": [[x, y, z, turn, size], ...]}";
    if (!document.root.is_object() || document.root.size() != 1 ||
        !document.root.contains("copies") || !document.root["copies"].is_array()) {
        errors.push_back(
            document.error(document.root, "this file needs only a \"copies\" array", example));
        return {};
    }
    std::vector<Copy> copies;
    for (const Json& entry : document.root["copies"]) {
        float values[5] = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        bool good = entry.is_array() && entry.size() >= 3 && entry.size() <= 5;
        for (size_t i = 0; good && i < entry.size(); ++i) {
            good = entry[i].is_number();
            if (good) values[i] = entry[i].get<float>();
        }
        if (!good || values[4] <= 0.0f) {
            errors.push_back(document.error(
                entry, "a copy must be 3 to 5 numbers, and its size above 0", example));
            return {};
        }
        copies.push_back({{values[0], values[1], values[2]}, values[3], values[4]});
    }
    return copies;
}

PackedCopy::PackedCopy(const Copy& copy) : position(copy.position) {
    const float turns = copy.turn / 360.0f;
    const auto step = static_cast<uint32_t>(std::lround((turns - std::floor(turns)) * 65536.0f));
    turn_and_size = (step & 0xFFFF) | uint32_t{glm::packHalf1x16(copy.size)} << 16;
}

Copy PackedCopy::unpack() const {
    return {position, static_cast<float>(turn_and_size & 0xFFFF) * (360.0f / 65536.0f),
            glm::unpackHalf1x16(static_cast<uint16_t>(turn_and_size >> 16))};
}

CopyTiles::CopyTiles(const std::vector<Copy>& copies) : count_(copies.size()) {
    if (copies.empty()) return;
    const std::vector<Copy> sorted = sorted_by_place(copies);
    double sizes = 0.0;
    for (const Copy& copy : sorted) sizes += copy.size;
    mean_size_ = static_cast<float>(sizes / static_cast<double>(sorted.size()));
    if (sorted.size() < kManyCopies) {
        add_layer(sorted, 0.0f, 1.0f);
        return;
    }
    // Neighbors along the line are neighbors in the world, so every 64th of them is an even
    // selection.
    size_t before = 0;
    for (size_t step = 64; step >= 1; step /= 4) {
        std::vector<Copy> layer;
        for (size_t i = 0; i < sorted.size(); i += step) {
            if (step == 64 || i % (step * 4) != 0) layer.push_back(sorted[i]);
        }
        const auto share = [&](size_t count) {
            return static_cast<float>(static_cast<double>(count) /
                                      static_cast<double>(sorted.size()));
        };
        add_layer(layer, share(before), share(before + layer.size()));
        before += layer.size();
    }
}

void CopyTiles::add_layer(const std::vector<Copy>& copies, float from, float to) {
    Layer layer{
        from, to, static_cast<uint32_t>(clusters_.size()), 0, static_cast<uint32_t>(copies_.size()),
        {}};
    std::vector<Node> nodes;
    for (size_t start = 0; start < copies.size(); start += kPerCluster) {
        const size_t end = std::min(start + kPerCluster, copies.size());
        Node node;
        for (size_t i = start; i < end; ++i) {
            const Copy& copy = copies[i];
            include(node, {{copy.position, copy.position}, copy.size, copy.size});
            copies_.emplace_back(copy);
        }
        // Rounding when they are packed.
        node.largest *= 1.001f;
        node.smallest *= 0.999f;
        nodes.push_back(node);
        clusters_.push_back(
            {layer.first_copy + static_cast<uint32_t>(start), static_cast<uint32_t>(end - start)});
    }
    layer.cluster_count = static_cast<uint32_t>(nodes.size());
    copies_.resize((copies_.size() + kPerPage - 1) / kPerPage * kPerPage);
    page_count_ = static_cast<uint32_t>(copies_.size() / kPerPage);
    while (nodes.size() > 1) {
        std::vector<Node> above((nodes.size() + kChildren - 1) / kChildren);
        for (size_t i = 0; i < nodes.size(); ++i) include(above[i / kChildren], nodes[i]);
        layer.levels.push_back(std::exchange(nodes, std::move(above)));
    }
    layer.levels.push_back(std::move(nodes));
    layers_.push_back(std::move(layer));
}

namespace {

// Of a number whose bits are those of X and Z in turn.
glm::uvec2 place_on_curve(uint32_t number) {
    const auto every_second = [](uint32_t bits) {
        bits &= 0x55555555;
        bits = (bits | bits >> 1) & 0x33333333;
        bits = (bits | bits >> 2) & 0x0F0F0F0F;
        bits = (bits | bits >> 4) & 0x00FF00FF;
        return (bits | bits >> 8) & 0x0000FFFF;
    };
    return {every_second(number), every_second(number >> 1)};
}

// The PCG hash (Jarzynski and Olano 2020).
uint32_t next_random(uint32_t& state) {
    state = state * 747796405u + 2891336453u;
    const uint32_t word = ((state >> ((state >> 28) + 4)) ^ state) * 277803737u;
    return word >> 22 ^ word;
}

float lower_half(uint32_t bits) {
    return static_cast<float>(bits & 0xFFFF) / 65536.0f;
}
float upper_half(uint32_t bits) {
    return static_cast<float>(bits >> 16) / 65536.0f;
}

// The angle of the ground in degrees, over a square of this size around a place.
float slope_at(const Terrain& terrain, glm::vec2 share, float square) {
    const float last = static_cast<float>(terrain.points - 1);
    const auto points = [&](float middle) {
        return glm::uvec2(
            std::clamp(std::floor((middle - 0.5f * square) * last), 0.0f, last - 1.0f),
            std::clamp(std::ceil((middle + 0.5f * square) * last), 1.0f, last));
    };
    const glm::uvec2 x = points(share.x);
    const glm::uvec2 z = points(share.y);
    const auto steps = [](glm::uvec2 range) { return static_cast<float>(range.y - range.x); };
    const glm::vec2 rise(terrain.height(x.y, z.x) - terrain.height(x.x, z.x),
                         terrain.height(x.x, z.y) - terrain.height(x.x, z.x));
    const glm::vec2 way = glm::vec2(steps(x) * terrain.size.x, steps(z) * terrain.size.z) / last;
    return glm::degrees(std::atan(glm::length(rise / way)));
}

// Between the pixels of the mask, from 0 to 1.
float mask_at(const CoverMask& mask, glm::vec2 share) {
    if (mask.pixels.empty()) return 1.0f;
    const glm::vec2 last(static_cast<float>(mask.width - 1), static_cast<float>(mask.height - 1));
    const glm::vec2 place = glm::clamp(share * (last + 1.0f) - 0.5f, glm::vec2(0.0f), last);
    const glm::uvec2 low(place);
    const glm::uvec2 high = glm::min(low + 1u, glm::uvec2(last));
    const glm::vec2 part = place - glm::vec2(low);
    const auto pixel = [&](uint32_t x, uint32_t y) {
        return static_cast<float>(mask.pixels[size_t{y} * mask.width + x]);
    };
    return glm::mix(glm::mix(pixel(low.x, low.y), pixel(high.x, low.y), part.x),
                    glm::mix(pixel(low.x, high.y), pixel(high.x, high.y), part.x), part.y) /
           255.0f;
}

}  // namespace

Result<CopyTiles> CopyTiles::grow(std::shared_ptr<const Terrain> terrain, const CoverMask& mask,
                                  const CoverSettings& settings) {
    // Four layers with 1, 4, 16, and 64 parts of 85, because each tile has as many copies as one of
    // the next layer, which covers a quarter of it.
    constexpr uint32_t kLayers = 4;
    constexpr float kParts = 85.0f;
    constexpr uint32_t kMostPages = 1u << 21;
    const float largest = std::max(terrain->size.x, terrain->size.z);
    const float finest = std::sqrt(static_cast<float>(kPerPage) * kParts /
                                   (std::max(settings.density, 1e-6f) * 64.0f));
    uint32_t splits = kLayers - 1;
    while (splits < 16 && std::ldexp(finest, static_cast<int>(splits)) < largest) ++splits;
    CopyTiles tiles{std::vector<Copy>()};
    uint64_t pages = 0;
    for (uint32_t i = 0; i < kLayers; ++i) {
        Layer layer;
        layer.splits = splits - (kLayers - 1 - i);
        layer.from = i == 0 ? 0.0f : tiles.layers_.back().to;
        layer.to =
            i + 1 == kLayers ? 1.0f : layer.from + static_cast<float>(1u << (2 * i)) / kParts;
        layer.first_copy = static_cast<uint32_t>(pages * kPerPage);
        layer.cluster_count = (kPerPage / kPerCluster) << (2 * layer.splits);
        pages += uint64_t{1} << (2 * layer.splits);
        if (pages > kMostPages) {
            return Error{"too much would grow on this landscape",
                         "lower the density, or split the landscape"};
        }
        tiles.layers_.push_back(std::move(layer));
    }
    tiles.page_count_ = static_cast<uint32_t>(pages);
    tiles.count_ = static_cast<size_t>(settings.density * terrain->size.x * terrain->size.z);
    tiles.mean_size_ = 0.5f * (settings.min_size + settings.max_size);

    auto cover = std::make_shared<Cover>();
    cover->settings = settings;
    cover->side = std::ldexp(finest, static_cast<int>(splits));
    cover->across = std::clamp(terrain->points - 1, 1u, 2048u);
    cover->growth.resize(size_t{cover->across} * cover->across);
    const float square = 1.0f / static_cast<float>(cover->across);
    parallel_for(cover->across, [&](size_t z) {
        for (uint32_t x = 0; x < cover->across; ++x) {
            const glm::vec2 share =
                (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + 0.5f) * square;
            // Fades out over the last degrees.
            constexpr float kFades = 8.0f;
            float grows = mask_at(mask, share);
            if (settings.max_slope < 90.0f) {
                grows *= std::clamp(
                    (settings.max_slope - slope_at(*terrain, share, square)) / kFades, 0.0f, 1.0f);
            }
            cover->growth[z * cover->across + x] =
                static_cast<uint8_t>(std::lround(grows * 255.0f));
        }
    });

    // Down to clusters, but not smaller than what fits into a few megabytes.
    const uint32_t deepest = std::min(splits + 2, 10u);
    cover->ranges.resize(deepest + 1);
    const uint32_t row = 1u << deepest;
    cover->ranges[deepest].resize(size_t{row} * row);
    parallel_for(row, [&](size_t z) {
        const glm::vec2 to_share =
            cover->side / static_cast<float>(row) / glm::vec2(terrain->size.x, terrain->size.z);
        const auto points = [&](float from, float to, uint32_t count, float more) {
            const float last = static_cast<float>(count);
            return glm::uvec2(std::clamp(std::floor(from * last - more), 0.0f, last),
                              std::clamp(std::ceil(to * last + more), 0.0f, last));
        };
        for (uint32_t x = 0; x < row; ++x) {
            const glm::vec2 low =
                glm::vec2(static_cast<float>(x), static_cast<float>(z)) * to_share;
            const glm::vec2 high = low + to_share;
            if (low.x >= 1.0f || low.y >= 1.0f) continue;
            // Copies look at the squares around them too.
            const glm::uvec2 grow_x = points(low.x, high.x, cover->across, 1.0f);
            const glm::uvec2 grow_z = points(low.y, high.y, cover->across, 1.0f);
            bool grows = false;
            for (uint32_t j = grow_z.x; j < grow_z.y && !grows; ++j) {
                const auto start = cover->growth.begin() + ptrdiff_t{j} * cover->across;
                grows = std::any_of(start + grow_x.x, start + grow_x.y,
                                    [](uint8_t value) { return value != 0; });
            }
            if (!grows) continue;
            Cover::Range& range = cover->ranges[deepest][z * row + x];
            const glm::uvec2 at_x = points(low.x, high.x, terrain->points - 1, 0.0f);
            const glm::uvec2 at_z = points(low.y, high.y, terrain->points - 1, 0.0f);
            for (uint32_t j = at_z.x; j <= at_z.y; ++j) {
                for (uint32_t i = at_x.x; i <= at_x.y; ++i) {
                    const uint16_t height = terrain->heights[size_t{j} * terrain->points + i];
                    range.low = std::min(range.low, height);
                    range.high = std::max(range.high, height);
                }
            }
        }
    });
    for (uint32_t depth = deepest; depth-- > 0;) {
        const uint32_t count = 1u << depth;
        cover->ranges[depth].resize(size_t{count} * count);
        for (uint32_t z = 0; z < count * 2; ++z) {
            for (uint32_t x = 0; x < count * 2; ++x) {
                const Cover::Range& from = cover->ranges[depth + 1][size_t{z} * count * 2 + x];
                Cover::Range& into = cover->ranges[depth][size_t{z / 2} * count + x / 2];
                into.low = std::min(into.low, from.low);
                into.high = std::max(into.high, from.high);
            }
        }
    }
    cover->terrain = std::move(terrain);
    tiles.cover_ = std::move(cover);
    return tiles;
}

CopyTiles::Node CopyTiles::grown_node(const Layer& layer, size_t level, uint32_t index) const {
    const uint32_t depth = static_cast<uint32_t>(top_level(layer) - level);
    const uint32_t deepest = static_cast<uint32_t>(cover_->ranges.size() - 1);
    const glm::uvec2 place = place_on_curve(index);
    const uint32_t more = depth > deepest ? depth - deepest : 0;
    const glm::uvec2 known = place >> more;
    const Cover::Range range =
        cover_->ranges[depth - more][(size_t{known.y} << (depth - more)) + known.x];
    if (range.low > range.high) return {{}, 0.0f, 0.0f};
    const glm::vec3 size = cover_->terrain->size;
    const float side = std::ldexp(cover_->side, -static_cast<int>(depth));
    const glm::vec2 low = glm::vec2(place) * side - glm::vec2(size.x, size.z) * 0.5f;
    const float to_height = size.y / 65535.0f;
    const CoverSettings& settings = cover_->settings;
    // Rounding when they are packed.
    return {{{low.x, static_cast<float>(range.low) * to_height, low.y},
             {low.x + side, static_cast<float>(range.high) * to_height, low.y + side}},
            settings.max_size * 1.001f,
            settings.min_size * 0.999f};
}

Copy CopyTiles::grown(uint32_t index) const {
    const auto layer = std::find_if(layers_.rbegin(), layers_.rend(),
                                    [&](const Layer& one) { return index >= one.first_copy; });
    const Terrain& terrain = *cover_->terrain;
    const CoverSettings& settings = cover_->settings;
    const glm::vec2 size(terrain.size.x, terrain.size.z);
    uint32_t state = index ^ settings.seed * 2654435769u;
    const uint32_t first = next_random(state);
    const uint32_t second = next_random(state);
    const uint32_t third = next_random(state);
    // One in each square of a grid. There are 32 along each side of a page.
    const glm::vec2 square(place_on_curve(index - layer->first_copy));
    const float side = std::ldexp(cover_->side, -static_cast<int>(layer->splits + 5));
    const glm::vec2 place = (square + glm::vec2(lower_half(first), upper_half(first))) * side;
    const glm::vec2 share = place / size;
    Copy copy;
    copy.size = 0.0f;
    if (share.x >= 1.0f || share.y >= 1.0f) return copy;
    // A random square nearby, so that nobody sees them.
    const glm::vec2 from(static_cast<float>(third >> 16 & 0xFF) / 256.0f - 0.5f,
                         static_cast<float>(third >> 24) / 256.0f - 0.5f);
    const float across = static_cast<float>(cover_->across);
    const glm::uvec2 grows(glm::clamp(share * across + from, 0.0f, across - 1.0f));
    const uint8_t growth = cover_->growth[size_t{grows.y} * cover_->across + grows.x];
    if (lower_half(second) * 255.0f >= static_cast<float>(growth)) return copy;

    const glm::vec2 on_grid = share * static_cast<float>(terrain.points - 1);
    const glm::uvec2 corner = glm::min(glm::uvec2(on_grid), glm::uvec2(terrain.points - 2));
    const glm::vec2 part = on_grid - glm::vec2(corner);
    const float low = terrain.height(corner.x, corner.y);
    const float high = terrain.height(corner.x + 1, corner.y + 1);
    // The same two triangles that are drawn.
    const float height = part.x > part.y
                             ? low + part.x * (terrain.height(corner.x + 1, corner.y) - low) +
                                   part.y * (high - terrain.height(corner.x + 1, corner.y))
                             : low + part.y * (terrain.height(corner.x, corner.y + 1) - low) +
                                   part.x * (high - terrain.height(corner.x, corner.y + 1));
    copy.position = {place.x - 0.5f * size.x, height, place.y - 0.5f * size.y};
    copy.turn = upper_half(second) * 360.0f;
    copy.size = glm::mix(settings.min_size, settings.max_size, lower_half(third));
    return copy;
}

float Thinning::limit(float distance, float full) {
    if (full <= 0.0f || distance <= full) return 1.0f / (1.0f - kFade);
    const float share = full / distance;
    return std::max(share * share, kLeast) / (1.0f - kFade);
}

float Thinning::growth(float limit) {
    const float whole = limit * (1.0f - kFade);
    if (whole >= 1.0f) return 1.0f;
    // The rest of the area is that of those that are about to go.
    const float last = std::max((limit - 1.0f) / (kFade * limit), 0.0f);
    return 1.0f / std::sqrt(whole + kFade * limit / 3.0f * (1.0f - last * last * last));
}

float Thinning::fade(float limit, float rank) {
    return std::clamp((limit - rank) / (kFade * limit), 0.0f, 1.0f);
}

float Thinning::rank(const CopyTiles::Layer& layer, uint32_t index_in_layer) {
    // Steps of the golden ratio.
    const float share = static_cast<float>((index_in_layer * 2654435769u) >> 8) / 16777216.0f;
    return layer.from + (layer.to - layer.from) * share;
}

}  // namespace kiln
