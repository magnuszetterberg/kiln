#include "kiln/assets/simplify.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <numeric>
#include <unordered_map>
#include <utility>

#include "kiln/core/parallel.h"

namespace kiln {
namespace {

// How much a wrong normal and a shifted image count, compared to a surface that is in the wrong
// place. A normal that is off by 1 over a distance looks like a dent of that size. More of this
// keeps more relief, for more triangles: see docs/rendering-research.md.
constexpr float kNormal = 0.6f;
constexpr float kImage = 0.3f;
// An open edge is an outline, which shows more than anything else.
constexpr float kOutline = 2.0f;
// No triangle may turn by more than about 75 degrees in one step.
constexpr float kMostTurn = 0.25f;
constexpr float kNever = INFINITY;
constexpr size_t kTogether = 4096;  // places that one core looks at in a row

// Which of the two sums a value is a part of.
int kind(int value) {
    return value < 3 ? 0 : 1;
}

void in_parallel(size_t count, const std::function<void(size_t, size_t)>& work) {
    parallel_for((count + kTogether - 1) / kTogether, [&](size_t part) {
        work(part * kTogether, std::min((part + 1) * kTogether, count));
    });
}

}  // namespace

struct Simplifier::Neighbor {
    uint32_t place = 0;
    // The vertices at both ends, in the triangle that goes there, and in the one that comes back.
    std::pair<uint32_t, uint32_t> out, in;
    uint8_t outs = 0, ins = 0;

    bool is_edge() const { return outs + ins == 1; }
    // The surface looks different on both sides, for example because an image ends here. If only
    // the other end does, such as at the pole of a globe, this one can still move past it.
    bool is_seam() const { return outs == 1 && ins == 1 && out.first != in.first; }
};

void Simplifier::Quadric::add_plane(glm::vec3 normal, float weight) {
    xx += weight * normal.x * normal.x;
    yy += weight * normal.y * normal.y;
    zz += weight * normal.z * normal.z;
    xy += weight * normal.x * normal.y;
    xz += weight * normal.x * normal.z;
    yz += weight * normal.y * normal.z;
}

void Simplifier::Quadric::add(const Quadric& other) {
    xx += other.xx;
    yy += other.yy;
    zz += other.zz;
    xy += other.xy;
    xz += other.xz;
    yz += other.yz;
    b += other.b;
    c += other.c;
}

void Simplifier::Quadric::move(glm::vec3 by) {
    const glm::vec3 turned(xx * by.x + xy * by.y + xz * by.z, xy * by.x + yy * by.y + yz * by.z,
                           xz * by.x + yz * by.y + zz * by.z);
    c += glm::dot(by, turned) + 2.0f * glm::dot(b, by);
    b += turned;
}

float Simplifier::Quadric::at(glm::vec3 place) const {
    const glm::vec3 turned(xx * place.x + xy * place.y + xz * place.z,
                           xy * place.x + yy * place.y + yz * place.z,
                           xz * place.x + yz * place.y + zz * place.z);
    return glm::dot(place, turned) + 2.0f * glm::dot(b, place) + c;
}

void Simplifier::Look::add(const Look& other) {
    for (size_t i = 0; i < std::size(squares); ++i) squares[i].add(other.squares[i]);
    for (int i = 0; i < kValues; ++i) {
        slope[i] += other.slope[i];
        offset[i] += other.offset[i];
    }
    weight += other.weight;
}

// Each triangle is off by slope·place + offset - change. These are the sums of the squares.
glm::vec2 Simplifier::Look::at(glm::vec3 place, const Values& change) const {
    glm::vec2 sums(squares[0].at(place), squares[1].at(place));
    for (int i = 0; i < kValues; ++i) {
        sums[kind(i)] +=
            change[i] * (weight * change[i] - 2.0f * (glm::dot(slope[i], place) + offset[i]));
    }
    return sums;
}

void Simplifier::Look::move(glm::vec3 by, const Values& change) {
    const glm::vec2 now = at(by, change);
    for (int i = 0; i < 2; ++i) {
        squares[i].move(by);
        squares[i].c = now[i];
    }
    for (int i = 0; i < kValues; ++i) {
        squares[kind(i)].b -= change[i] * slope[i];
        offset[i] += glm::dot(slope[i], by) - weight * change[i];
    }
}

Simplifier::Simplifier(const Geometry& geometry)
    : geometry_(geometry),
      indices_(geometry.indices),
      origins_(geometry.indices.size() / 3),
      targets_(geometry.vertices.size()),
      errors_(geometry.vertices.size()),
      busy_(geometry.vertices.size()) {
    std::iota(origins_.begin(), origins_.end(), 0u);
    std::iota(targets_.begin(), targets_.end(), 0u);
    find_places();
    drop_flat();
    measure();
}

void Simplifier::find_places() {
    const auto hash = [](const glm::vec3& at) {
        const auto bits = [](float value) {
            // Both zeros are the same place.
            return static_cast<uint64_t>(std::hash<float>{}(value == 0.0f ? 0.0f : value));
        };
        uint64_t mixed = bits(at.x) * 0x9E3779B97F4A7C15u;
        mixed = (mixed ^ (mixed >> 32) ^ bits(at.y)) * 0xD6E8FEB86659FD93u;
        mixed = (mixed ^ (mixed >> 32) ^ bits(at.z)) * 0x9E3779B97F4A7C15u;
        return static_cast<size_t>(mixed ^ (mixed >> 32));
    };
    const size_t count = geometry_.vertices.size();
    size_t size = 1;
    while (size < count * 2) size *= 2;
    std::vector<uint32_t> table(size, UINT32_MAX);
    places_.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        size_t slot = hash(position(i)) & (size - 1);
        while (table[slot] != UINT32_MAX && position(table[slot]) != position(i)) {
            slot = (slot + 1) & (size - 1);
        }
        if (table[slot] == UINT32_MAX) table[slot] = i;
        places_[i] = table[slot];
    }
}

void Simplifier::drop_flat() {
    size_t kept = 0;
    for (size_t i = 0; i < indices_.size(); i += 3) {
        const uint32_t a = places_[indices_[i]];
        const uint32_t b = places_[indices_[i + 1]];
        const uint32_t c = places_[indices_[i + 2]];
        if (a == b || b == c || c == a) continue;
        origins_[kept / 3] = origins_[i / 3];
        for (size_t k = 0; k < 3; ++k) indices_[kept++] = indices_[i + k];
    }
    indices_.resize(kept);
    origins_.resize(kept / 3);
}

void Simplifier::values_between(uint32_t from, uint32_t to, Values& change) const {
    const Vertex& a = geometry_.vertices[from];
    const Vertex& b = geometry_.vertices[to];
    const glm::vec3 turn = b.normal - a.normal;
    change[0] = turn.x;
    change[1] = turn.y;
    change[2] = turn.z;
    change[3] = (b.u - a.u) * image_size_;
    change[4] = (b.v - a.v) * image_size_;
}

void Simplifier::measure() {
    // An image that repeats often shows a shift as much as one that does not.
    double surface = 0.0;
    double image = 0.0;
    for (size_t i = 0; i < indices_.size(); i += 3) {
        const Vertex& a = geometry_.vertices[indices_[i]];
        const Vertex& b = geometry_.vertices[indices_[i + 1]];
        const Vertex& c = geometry_.vertices[indices_[i + 2]];
        surface += glm::length(glm::cross(b.position - a.position, c.position - a.position));
        image += std::abs((b.u - a.u) * (c.v - a.v) - (c.u - a.u) * (b.v - a.v));
    }
    image_size_ = image > 0.0 ? static_cast<float>(std::sqrt(surface / image)) : 0.0f;

    shapes_.assign(geometry_.vertices.size(), {});
    looks_.assign(geometry_.vertices.size(), {});
    find_triangles();
    in_parallel(geometry_.vertices.size(), [&](size_t begin, size_t end) {
        std::vector<Neighbor> neighbors;
        for (size_t at = begin; at < end; ++at) {
            const uint32_t place = static_cast<uint32_t>(at);
            if (places_[place] != place || triangles_at(place).empty()) continue;
            Shape& shape = shapes_[place];
            for (const uint32_t triangle : triangles_at(place)) {
                const uint32_t* const corners = &indices_[triangle];
                const glm::vec3 one = position(corners[1]) - position(corners[0]);
                const glm::vec3 other = position(corners[2]) - position(corners[0]);
                glm::vec3 normal = glm::cross(one, other);
                const float size = glm::length(normal);
                if (size == 0.0f) continue;
                normal /= size;
                shape.planes.add_plane(normal, size);
                shape.weight += size;
                for (int k = 0; k < 3; ++k) {
                    if (places_[corners[k]] != place) continue;
                    Look& look = looks_[corners[k]];
                    look.weight += size;
                    Values first;
                    Values second;
                    values_between(corners[0], corners[1], first);
                    values_between(corners[0], corners[2], second);
                    // Along the triangle, a value grows by these amounts on two of its sides.
                    const glm::vec3 to_first = glm::cross(other, normal) / size;
                    const glm::vec3 to_second = glm::cross(normal, one) / size;
                    for (int value = 0; value < kValues; ++value) {
                        const glm::vec3 slope = to_first * first[value] + to_second * second[value];
                        look.squares[kind(value)].add_plane(slope, size);
                        look.slope[value] += slope * size;
                    }
                }
            }
            // Open edges have a plane that stands on the surface, so that they keep their outline.
            for (const uint32_t triangle : triangles_at(place)) {
                const uint32_t* const corners = &indices_[triangle];
                const glm::vec3 normal = glm::cross(position(corners[1]) - position(corners[0]),
                                                    position(corners[2]) - position(corners[0]));
                for (int k = 0; k < 3; ++k) {
                    const uint32_t a = places_[corners[k]];
                    const uint32_t b = places_[corners[(k + 1) % 3]];
                    if (a != place && b != place) continue;
                    // Has any other triangle this edge?
                    bool is_open = true;
                    for (const uint32_t other : triangles_at(place)) {
                        if (other == triangle) continue;
                        bool has_a = false;
                        bool has_b = false;
                        for (int j = 0; j < 3; ++j) {
                            has_a |= places_[indices_[other + static_cast<uint32_t>(j)]] == a;
                            has_b |= places_[indices_[other + static_cast<uint32_t>(j)]] == b;
                        }
                        is_open &= !(has_a && has_b);
                    }
                    if (!is_open) continue;
                    const glm::vec3 along = position(b) - position(a);
                    const glm::vec3 side = glm::cross(along, normal);
                    const float length = glm::length(side);
                    if (length > 0.0f) {
                        shape.planes.add_plane(side / length, kOutline * glm::dot(along, along));
                    }
                }
            }
        }
    });
}

void Simplifier::find_triangles() {
    first_.assign(geometry_.vertices.size() + 1, 0);
    for (const uint32_t index : indices_) ++first_[places_[index] + 1];
    std::partial_sum(first_.begin(), first_.end(), first_.begin());
    around_.resize(indices_.size());
    std::vector<uint32_t> next(first_.begin(), first_.end() - 1);
    for (uint32_t i = 0; i < indices_.size(); ++i) {
        around_[next[places_[indices_[i]]]++] = i / 3 * 3;
    }
}

bool Simplifier::look_around(uint32_t place, std::vector<Neighbor>& neighbors) const {
    neighbors.clear();
    const auto find = [&](uint32_t other) -> Neighbor& {
        for (Neighbor& one : neighbors) {
            if (one.place == other) return one;
        }
        neighbors.push_back({other, {}, {}, 0, 0});
        return neighbors.back();
    };
    for (const uint32_t triangle : triangles_at(place)) {
        uint32_t k = triangle;
        while (places_[indices_[k]] != place) ++k;
        const uint32_t own = indices_[k];
        const uint32_t next = indices_[triangle + (k - triangle + 1) % 3];
        const uint32_t last = indices_[triangle + (k - triangle + 2) % 3];
        Neighbor& to = find(places_[next]);
        to.out = {own, next};
        if (++to.outs > 1) return false;
        Neighbor& from = find(places_[last]);
        from.in = {own, last};
        if (++from.ins > 1) return false;
    }
    int edges = 0;
    int seams = 0;
    for (const Neighbor& one : neighbors) {
        edges += one.is_edge() ? 1 : 0;
        seams += one.is_seam() ? 1 : 0;
    }
    if (edges == 0 && seams == 0) return true;
    // On an edge or a seam, it can only move along that. Where several meet, it stays.
    if (!(edges == 2 && seams == 0) && !(edges == 0 && seams == 2)) return false;
    std::erase_if(neighbors, [](const Neighbor& one) { return !one.is_edge() && !one.is_seam(); });
    return true;
}

bool Simplifier::match(uint32_t from, uint32_t to,
                       std::vector<std::pair<uint32_t, uint32_t>>& pairs) const {
    pairs.clear();
    for (const uint32_t triangle : triangles_at(from)) {
        uint32_t own = UINT32_MAX;
        uint32_t other = UINT32_MAX;
        for (uint32_t k = triangle; k < triangle + 3; ++k) {
            const uint32_t vertex = indices_[k];
            if (places_[vertex] == from) own = vertex;
            if (places_[vertex] == to) other = vertex;
        }
        if (own == UINT32_MAX || other == UINT32_MAX) continue;
        const auto known = std::find_if(pairs.begin(), pairs.end(),
                                        [&](const auto& pair) { return pair.first == own; });
        if (known == pairs.end()) {
            pairs.emplace_back(own, other);
        } else if (known->second != other) {
            return false;
        }
    }
    if (pairs.empty()) return false;
    for (const uint32_t triangle : triangles_at(from)) {
        for (uint32_t k = triangle; k < triangle + 3; ++k) {
            if (places_[indices_[k]] != from) continue;
            if (std::none_of(pairs.begin(), pairs.end(),
                             [&](const auto& pair) { return pair.first == indices_[k]; })) {
                return false;
            }
        }
    }
    return true;
}

bool Simplifier::turns_over(uint32_t from, uint32_t to) const {
    const glm::vec3 target = position(to);
    // Both can have only as many neighbors in common as they have triangles in common. With more,
    // two parts of the surface would be glued together.
    uint32_t shared = 0;
    uint32_t common[8];
    size_t commons = 0;
    for (const uint32_t triangle : triangles_at(from)) {
        glm::vec3 corners[3];
        int own = -1;
        bool vanishes = false;
        bool is_flat = false;
        for (int k = 0; k < 3; ++k) {
            const uint32_t place = places_[indices_[triangle + static_cast<uint32_t>(k)]];
            corners[k] = position(place);
            if (place == from) own = k;
            vanishes |= place == to;
        }
        if (own < 0) continue;  // has moved away in this round
        const uint32_t next = places_[indices_[triangle + static_cast<uint32_t>((own + 1) % 3)]];
        const uint32_t last = places_[indices_[triangle + static_cast<uint32_t>((own + 2) % 3)]];
        is_flat = next == last;
        if (is_flat) continue;
        if (vanishes) {
            ++shared;
            continue;
        }
        for (const uint32_t place : {next, last}) {
            if (std::find(common, common + commons, place) != common + commons) continue;
            for (const uint32_t other : triangles_at(to)) {
                bool has = false;
                bool still = false;
                for (uint32_t k = other; k < other + 3; ++k) {
                    has |= places_[indices_[k]] == place;
                    still |= places_[indices_[k]] == to;
                }
                if (!has || !still) continue;
                if (commons == std::size(common)) return true;
                common[commons++] = place;
                break;
            }
        }
        const glm::vec3 before = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
        corners[own] = target;
        const glm::vec3 after = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
        if (before == glm::vec3(0.0f)) continue;
        const float least = kMostTurn * glm::length(before) * glm::length(after);
        if (glm::dot(before, after) <= least) return true;
    }
    // Those in triangles that vanish are only seen here if another triangle has them too, which is
    // the normal case, so there are at most as many as such triangles.
    return commons > shared;
}

float Simplifier::error_of(uint32_t from, uint32_t to,
                           std::span<const std::pair<uint32_t, uint32_t>> pairs) const {
    const glm::vec3 way = position(to) - position(from);
    const Shape& shape = shapes_[from];
    float square = shape.weight > 0.0f ? shape.planes.at(way) / shape.weight : 0.0f;
    glm::vec2 look(0.0f);
    float weight = 0.0f;
    for (const auto& [own, other] : pairs) {
        Values change;
        values_between(own, other, change);
        look += looks_[own].at(way, change);
        weight += looks_[own].weight;
    }
    if (weight > 0.0f) {
        look = glm::max(look, 0.0f);
        // Of the normals, the sum counts and not the average. Otherwise, the large triangles of a
        // mesh would have to give away as many as the small ones.
        square += kNormal * kNormal * look.x + kImage * kImage * look.y / weight;
    }
    return std::sqrt(std::max(square, 0.0f));
}

Simplifier::Step Simplifier::best_step(uint32_t place) const {
    thread_local std::vector<Neighbor> neighbors;
    thread_local std::vector<std::pair<uint32_t, uint32_t>> pairs;
    thread_local std::vector<Step> steps;
    if (!look_around(place, neighbors)) return {place, place, kNever};
    steps.clear();
    for (const Neighbor& one : neighbors) {
        if (match(place, one.place, pairs)) {
            steps.push_back({place, one.place, error_of(place, one.place, pairs)});
        }
    }
    std::sort(steps.begin(), steps.end(), [](const Step& a, const Step& b) {
        return std::pair(a.error, a.to) < std::pair(b.error, b.to);
    });
    for (const Step& step : steps) {
        if (!turns_over(place, step.to)) return step;
    }
    return {place, place, kNever};
}

void Simplifier::take(const Step& step, std::span<const std::pair<uint32_t, uint32_t>> pairs) {
    const glm::vec3 way = position(step.to) - position(step.from);
    Shape& shape = shapes_[step.from];
    shape.planes.move(way);
    shapes_[step.to].planes.add(shape.planes);
    shapes_[step.to].weight += shape.weight;
    for (const auto& [own, other] : pairs) {
        Values change;
        values_between(own, other, change);
        looks_[own].move(way, change);
        looks_[other].add(looks_[own]);
        targets_[own] = other;
        errors_[own] = step.error;
    }
    for (const uint32_t triangle : triangles_at(step.from)) {
        for (uint32_t k = triangle; k < triangle + 3; ++k) {
            if (places_[indices_[k]] != step.from) continue;
            for (const auto& [own, other] : pairs) {
                if (indices_[k] == own) {
                    indices_[k] = other;
                    break;
                }
            }
        }
    }
}

size_t Simplifier::take_steps(std::vector<Step>& steps, size_t goal, size_t round, float limit) {
    const auto worse = [](const Step& a, const Step& b) {
        return std::pair(a.error, a.from) < std::pair(b.error, b.from);
    };
    std::erase_if(steps, [&](const Step& step) { return !(step.error <= limit); });
    if (steps.empty()) return 0;
    const size_t enough = std::min(round, steps.size());
    const auto end = steps.begin() + static_cast<ptrdiff_t>(enough);
    if (enough < steps.size()) std::nth_element(steps.begin(), end, steps.end(), worse);
    std::sort(steps.begin(), end, worse);
    std::fill(busy_.begin(), busy_.end(), uint8_t{0});
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    size_t gone = 0;
    for (auto step = steps.begin(); step != end && gone < goal; ++step) {
        if (busy_[step->from] != 0 || busy_[step->to] != 0) continue;
        // Its neighbors may have moved in this round.
        if (!match(step->from, step->to, pairs) || turns_over(step->from, step->to)) continue;
        size_t vanish = 0;
        for (const uint32_t triangle : triangles_at(step->from)) {
            bool has_from = false;
            bool has_to = false;
            bool is_flat = false;
            for (uint32_t k = 0; k < 3; ++k) {
                const uint32_t place = places_[indices_[triangle + k]];
                has_from |= place == step->from;
                has_to |= place == step->to;
                is_flat |= place == places_[indices_[triangle + (k + 1) % 3]];
            }
            vanish += has_from && has_to && !is_flat ? 1 : 0;
        }
        take(*step, pairs);
        // The triangles that came with it are not in the list of the target.
        busy_[step->from] = busy_[step->to] = 1;
        error_ = std::max(error_, step->error);
        gone += vanish;
    }
    return gone;
}

float Simplifier::reduce(size_t index_count, float most) {
    if (indices_.size() <= index_count) return error_;
    // Better steps can show up after others, so it takes several rounds. Each step takes two
    // triangles away.
    constexpr size_t kRounds = 4;
    const size_t round = (indices_.size() - index_count) / 6 / kRounds + 16;
    // The last few steps can be far worse than all others, for example where many edges of an image
    // meet. Then it is better to end with a few more triangles.
    constexpr float kFarWorse = 3.0f;
    const size_t enough = indices_.size() / 10 * 7;
    while (indices_.size() > index_count) {
        if (indices_.size() <= enough && error_ > 0.0f) most = std::min(most, kFarWorse * error_);
        find_triangles();
        const size_t count = geometry_.vertices.size();
        std::vector<Step> all(count);
        in_parallel(count, [&](size_t begin, size_t end) {
            for (size_t i = begin; i < end; ++i) {
                const uint32_t place = static_cast<uint32_t>(i);
                all[i] = places_[i] == place && !triangles_at(place).empty()
                             ? best_step(place)
                             : Step{place, place, kNever};
            }
        });
        const size_t before = indices_.size();
        const size_t gone = take_steps(all, (before - index_count + 2) / 3, round, most);
        if (gone == 0) break;
        drop_flat();
        // It would take many rounds for the last few.
        if ((before - indices_.size()) * 200 < before) break;
    }
    return error_;
}

std::vector<Simplifier::Move> Simplifier::take_moves() {
    std::vector<Move> moves(targets_.size());
    for (uint32_t i = 0; i < targets_.size(); ++i) {
        Move& move = moves[i];
        move.target = i;
        while (targets_[move.target] != move.target) {
            move.error = std::max(move.error, errors_[move.target]);
            move.target = targets_[move.target];
        }
    }
    // The next time counts from here. What has moved has no triangles anymore.
    std::iota(targets_.begin(), targets_.end(), 0u);
    return moves;
}

float Simplifier::merge_close(size_t index_count, float most) {
    glm::vec3 low(INFINITY);
    glm::vec3 high(-INFINITY);
    for (const uint32_t index : indices_) {
        low = glm::min(low, position(index));
        high = glm::max(high, position(index));
    }
    // Finds the smallest boxes that leave few enough triangles.
    std::vector<uint64_t> boxes(geometry_.vertices.size());
    const auto box_all = [&](float size) {
        in_parallel(boxes.size(), [&](size_t begin, size_t end) {
            for (size_t i = begin; i < end; ++i) {
                const glm::uvec3 box((position(static_cast<uint32_t>(i)) - low) / size);
                boxes[i] = uint64_t{box.x} << 42 | uint64_t{box.y} << 21 | box.z;
            }
        });
        size_t left = 0;
        for (size_t i = 0; i < indices_.size(); i += 3) {
            const uint64_t a = boxes[indices_[i]];
            const uint64_t b = boxes[indices_[i + 1]];
            const uint64_t c = boxes[indices_[i + 2]];
            left += a != b && b != c && c != a ? 3 : 0;
        }
        return left;
    };
    const glm::vec3 whole = high - low;
    const float largest = std::max({whole.x, whole.y, whole.z});
    if (indices_.empty() || !(largest > 0.0f)) return error_;
    float fine = largest / 2097000.0f;
    float coarse = std::min(largest * 1.001f, most);
    if (coarse <= fine || box_all(coarse) > index_count) return error_;
    for (int i = 0; i < 12; ++i) {
        const float middle = std::sqrt(fine * coarse);
        (box_all(middle) > index_count ? fine : coarse) = middle;
    }
    box_all(coarse);

    // The place that is the closest to all others in its box stays.
    struct Box {
        glm::vec3 sum{0.0f};
        float count = 0.0f;
        uint32_t best = UINT32_MAX;
        float distance = INFINITY;
    };
    std::unordered_map<uint64_t, Box> found;
    std::vector<uint8_t> is_used(geometry_.vertices.size());
    for (const uint32_t index : indices_) is_used[index] = 1;
    for (uint32_t i = 0; i < is_used.size(); ++i) {
        if (is_used[i] == 0) continue;
        Box& box = found[boxes[i]];
        box.sum += position(i);
        box.count += 1.0f;
    }
    for (uint32_t i = 0; i < is_used.size(); ++i) {
        if (is_used[i] == 0) continue;
        Box& box = found[boxes[i]];
        const float away = glm::distance(position(i), box.sum / box.count);
        if (away >= box.distance) continue;
        box.distance = away;
        box.best = places_[i];
    }
    // Of the vertices there, each one goes to the one that looks the most like it.
    std::unordered_map<uint32_t, std::vector<uint32_t>> at_place;
    for (uint32_t i = 0; i < is_used.size(); ++i) {
        if (is_used[i] != 0 && found[boxes[i]].best == places_[i])
            at_place[places_[i]].push_back(i);
    }
    float worst = 0.0f;
    for (uint32_t i = 0; i < is_used.size(); ++i) {
        if (is_used[i] == 0) continue;
        const uint32_t place = found[boxes[i]].best;
        if (place == places_[i]) continue;
        float most_alike = -INFINITY;
        for (const uint32_t other : at_place[place]) {
            const float alike =
                glm::dot(geometry_.vertices[i].normal, geometry_.vertices[other].normal);
            if (alike <= most_alike) continue;
            most_alike = alike;
            targets_[i] = other;
        }
        errors_[i] = glm::distance(position(i), position(place));
        worst = std::max(worst, errors_[i]);
    }
    for (uint32_t& index : indices_) index = targets_[index];
    drop_flat();
    error_ = std::max(error_, worst);
    // What was known about the surface no longer fits.
    measure();
    return error_;
}

}  // namespace kiln
