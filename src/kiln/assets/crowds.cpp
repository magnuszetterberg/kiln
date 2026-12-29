#include "kiln/assets/crowds.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <queue>
#include <span>
#include <tuple>
#include <utility>

namespace kiln {
namespace {

constexpr size_t kFewestPieces = 8;
constexpr size_t kMostPieces = 10'000;
constexpr size_t kMaxLevels = 6;
// The error of the first level that is tried, as a share of the size of the mesh.
constexpr float kFirstError = 0.001f;
constexpr float kLastError = 0.2f;
// A level is only worth it with this share of the triangles of the one before.
constexpr float kWorthIt = 0.65f;
// Pieces that have more of the surface than this many usual ones are always kept, like a trunk.
constexpr float kLargePiece = 4.0f;

// How much of what a piece gains in width counts as its error. For most pieces it is how far an
// edge moves. A long piece that is much thinner than a pixel only tints what is behind it, and
// wider it is seen by itself: a tuft with two wide blades in place of 28 thin ones shows as specks.
constexpr float kGrowthCounts = 0.5f;
constexpr float kThinGrowthCounts = 4.0f;

// What is left of a piece is at least this thick, as a share of its width.
constexpr float kThickness = 0.015f;
// Pieces with more triangles do not get checked for that, as it takes too long.
constexpr size_t kMostSides = 200;

struct Piece {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    // For each vertex, the next one at the same place, and after the last of them the first.
    std::vector<uint32_t> same_place;
    float area = 0.0f;
    glm::vec3 center{0.0f};
    glm::vec3 along{0.0f, 1.0f, 0.0f};  // where it is the longest
    std::array<glm::vec3, 2> ends{};
    float width = 0.0f;
    bool is_long = false;
    // Its middle, as far from the line through its center: at + by * t + by_square * t * t.
    glm::vec3 at{0.0f}, by{0.0f}, by_square{0.0f};
};

// The numbers of vertices, with those at the same place next to each other.
std::vector<uint32_t> sorted_by_place(std::span<const Vertex> vertices) {
    std::vector<uint32_t> order(vertices.size());
    std::iota(order.begin(), order.end(), 0u);
    const auto place = [&](uint32_t vertex) {
        const glm::vec3& position = vertices[vertex].position;
        return std::tuple(position.x, position.y, position.z);
    };
    std::sort(order.begin(), order.end(),
              [&](uint32_t a, uint32_t b) { return place(a) < place(b); });
    return order;
}

float area_of(std::span<const Vertex> vertices, std::span<const uint32_t> indices) {
    float area = 0.0f;
    for (size_t i = 0; i < indices.size(); i += 3) {
        const glm::vec3 a = vertices[indices[i]].position;
        area += 0.5f * glm::length(glm::cross(vertices[indices[i + 1]].position - a,
                                              vertices[indices[i + 2]].position - a));
    }
    return area;
}

// The axis with the most of a symmetric matrix, by applying the matrix again and again.
glm::vec3 longest_axis(const glm::mat3& spread) {
    glm::vec3 axis(0.0f);
    for (int i = 0; i < 3; ++i) {
        if (glm::length(spread[i]) > glm::length(axis)) axis = spread[i];
    }
    if (axis == glm::vec3(0.0f)) return {0.0f, 1.0f, 0.0f};
    for (int i = 0; i < 16; ++i) axis = spread * glm::normalize(axis);
    return glm::normalize(axis);
}

void measure(Piece& piece) {
    const std::vector<uint32_t> order = sorted_by_place(piece.vertices);
    piece.same_place.resize(order.size());
    for (size_t first = 0, i = 0; i < order.size(); ++i) {
        const bool last = i + 1 == order.size() || piece.vertices[order[i + 1]].position !=
                                                       piece.vertices[order[i]].position;
        piece.same_place[order[i]] = last ? order[first] : order[i + 1];
        if (last) first = i + 1;
    }
    const float count = static_cast<float>(piece.vertices.size());
    piece.area = area_of(piece.vertices, piece.indices);
    for (const Vertex& vertex : piece.vertices) piece.center += vertex.position / count;
    glm::mat3 spread(0.0f);
    for (const Vertex& vertex : piece.vertices) {
        const glm::vec3 offset = vertex.position - piece.center;
        spread += glm::outerProduct(offset, offset);
    }
    piece.along = longest_axis(spread);
    float low = 0.0f;
    float high = 0.0f;
    // The curve through the middle of a long piece, such as a bent blade: least squares.
    glm::mat3 powers(0.0f);
    glm::mat3 sums(0.0f);
    for (const Vertex& vertex : piece.vertices) {
        const glm::vec3 offset = vertex.position - piece.center;
        const float t = glm::dot(offset, piece.along);
        low = std::min(low, t);
        high = std::max(high, t);
        const glm::vec3 power(1.0f, t, t * t);
        powers += glm::outerProduct(power, power);
        sums += glm::outerProduct(offset - t * piece.along, power);
    }
    const float length = high - low;
    // Dividing the terms by what they are at the ends keeps the numbers alike.
    const float half = std::max(length * 0.5f, 1e-9f);
    const glm::vec3 scale(1.0f, 1.0f / half, 1.0f / (half * half));
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) powers[i][j] *= scale[i] * scale[j];
        sums[i] *= scale[i];
    }
    if (std::abs(glm::determinant(powers)) > 1e-3f * count) {
        const glm::mat3 curve = sums * glm::inverse(powers);
        piece.at = curve[0];
        piece.by = curve[1] * scale[1];
        piece.by_square = curve[2] * scale[2];
    }
    // Of a flat blade with two sides, which is about right for others too.
    piece.width = length > 0.0f ? piece.area / (2.0f * length) : 0.0f;
    piece.is_long = length > 4.0f * piece.width;
    const auto on_curve = [&](float t) {
        return piece.center + piece.along * t + piece.at + piece.by * t + piece.by_square * t * t;
    };
    piece.ends = {on_curve(low), on_curve(high)};
}

// Sorts triangles into pieces by a number for each of them.
std::vector<Piece> sort_into_pieces(const std::vector<Vertex>& vertices,
                                    const std::vector<uint32_t>& indices,
                                    const std::vector<uint32_t>& numbers) {
    std::map<uint32_t, size_t> piece_of;
    std::vector<Piece> pieces;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> places;  // by number and vertex
    for (size_t i = 0; i < indices.size(); ++i) {
        const uint32_t number = numbers[i / 3];
        const auto [found, is_new] = piece_of.try_emplace(number, pieces.size());
        if (is_new) pieces.emplace_back();
        Piece& piece = pieces[found->second];
        const auto [place, added] =
            places.try_emplace({number, indices[i]}, static_cast<uint32_t>(piece.vertices.size()));
        if (added) piece.vertices.push_back(vertices[indices[i]]);
        piece.indices.push_back(place->second);
    }
    for (Piece& piece : pieces) measure(piece);
    return pieces;
}

// Sets of numbers that can only grow together.
class Groups {
public:
    explicit Groups(size_t count) : parents_(count) {
        std::iota(parents_.begin(), parents_.end(), 0u);
    }
    uint32_t find(uint32_t member) {
        while (parents_[member] != member) {
            parents_[member] = parents_[parents_[member]];
            member = parents_[member];
        }
        return member;
    }
    // The first set keeps its number.
    void join(uint32_t first, uint32_t second) { parents_[find(second)] = find(first); }

private:
    std::vector<uint32_t> parents_;
};

// For each vertex, the first one at the same place.
std::vector<uint32_t> first_at_place(std::span<const Vertex> vertices) {
    const std::vector<uint32_t> order = sorted_by_place(vertices);
    std::vector<uint32_t> firsts(vertices.size());
    for (size_t i = 0; i < order.size(); ++i) {
        const bool same = i > 0 && vertices[order[i]].position == vertices[order[i - 1]].position;
        firsts[order[i]] = same ? firsts[order[i - 1]] : order[i];
    }
    return firsts;
}

// Cuts blades or branches off where they have grown together, or returns nothing if a piece is not
// mostly made of such. Going from the farthest points toward the root, each of them starts at its
// tip, and ends where it meets another one.
std::vector<Piece> split_branches(const Piece& piece) {
    // A branch is at least this long, as a share of the way from the root to the farthest tip.
    constexpr float kLongEnough = 0.25f;
    constexpr float kMostlyLong = 0.8f;
    constexpr size_t kFewestIndices = 3 * 24;
    if (piece.indices.size() < kFewestIndices) return {};
    const std::vector<Vertex>& vertices = piece.vertices;
    const std::vector<uint32_t> firsts = first_at_place(vertices);
    std::vector<std::vector<uint32_t>> neighbors(vertices.size());
    for (size_t i = 0; i < piece.indices.size(); ++i) {
        const uint32_t from = firsts[piece.indices[i]];
        const uint32_t to = firsts[piece.indices[i % 3 == 2 ? i - 2 : i + 1]];
        neighbors[from].push_back(to);
        neighbors[to].push_back(from);
    }

    // How far each point is from the lowest one, along the edges.
    constexpr float kFar = std::numeric_limits<float>::max();
    std::vector<float> ways(vertices.size(), kFar);
    uint32_t root = 0;
    for (uint32_t i = 0; i < vertices.size(); ++i) {
        if (vertices[i].position.y < vertices[root].position.y) root = i;
    }
    using Step = std::pair<float, uint32_t>;
    std::priority_queue<Step, std::vector<Step>, std::greater<>> next;
    ways[firsts[root]] = 0.0f;
    next.push({0.0f, firsts[root]});
    while (!next.empty()) {
        const auto [way, point] = next.top();
        next.pop();
        if (way > ways[point]) continue;
        for (const uint32_t other : neighbors[point]) {
            const float longer =
                way + glm::distance(vertices[point].position, vertices[other].position);
            if (longer >= ways[other]) continue;
            ways[other] = longer;
            next.push({longer, other});
        }
    }

    std::vector<uint32_t> order;
    for (uint32_t i = 0; i < vertices.size(); ++i) {
        if (firsts[i] == i && ways[i] < kFar) order.push_back(i);
    }
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return std::pair(ways[a], a) > std::pair(ways[b], b);
    });
    const float enough = kLongEnough * ways[order.front()];
    Groups groups(vertices.size());
    std::vector<float> tips = ways;
    std::vector<bool> is_done(vertices.size(), false);  // by group: it was cut off
    std::vector<bool> is_added(vertices.size(), false);
    for (const uint32_t point : order) {
        is_added[point] = true;
        for (const uint32_t neighbor : neighbors[point]) {
            if (!is_added[neighbor]) continue;
            uint32_t longer = groups.find(point);
            uint32_t shorter = groups.find(neighbor);
            if (longer == shorter || is_done[longer] || is_done[shorter]) continue;
            if (tips[longer] < tips[shorter]) std::swap(longer, shorter);
            if (tips[shorter] - ways[point] < enough) {
                groups.join(longer, shorter);
            } else {
                is_done[shorter] = true;
            }
        }
    }
    std::vector<uint32_t> numbers;
    for (size_t i = 0; i < piece.indices.size(); i += 3) {
        uint32_t farthest = firsts[piece.indices[i]];
        for (size_t k = 1; k < 3; ++k) {
            const uint32_t other = firsts[piece.indices[i + k]];
            if (ways[other] > ways[farthest]) farthest = other;
        }
        numbers.push_back(groups.find(farthest));
    }
    std::vector<Piece> branches = sort_into_pieces(vertices, piece.indices, numbers);
    float long_area = 0.0f;
    for (const Piece& branch : branches) long_area += branch.is_long ? branch.area : 0.0f;
    if (branches.size() < 2 || long_area < kMostlyLong * piece.area) return {};
    return branches;
}

// The separate pieces of a mesh, or none if there are too many.
std::vector<Piece> find_pieces(const Geometry& geometry) {
    const std::vector<uint32_t> firsts = first_at_place(geometry.vertices);
    Groups groups(geometry.vertices.size());
    for (size_t i = 0; i < geometry.indices.size(); i += 3) {
        groups.join(firsts[geometry.indices[i]], firsts[geometry.indices[i + 1]]);
        groups.join(firsts[geometry.indices[i]], firsts[geometry.indices[i + 2]]);
    }
    std::vector<uint32_t> numbers;
    for (size_t i = 0; i < geometry.indices.size(); i += 3) {
        numbers.push_back(groups.find(firsts[geometry.indices[i]]));
    }
    std::vector<Piece> pieces;
    for (Piece& piece : sort_into_pieces(geometry.vertices, geometry.indices, numbers)) {
        std::vector<Piece> branches = split_branches(piece);
        if (branches.empty()) branches.push_back(std::move(piece));
        std::move(branches.begin(), branches.end(), std::back_inserter(pieces));
        if (pieces.size() > kMostPieces) return {};
    }
    return pieces;
}

// Ericson, Real-Time Collision Detection, 5.1.5.
float distance_to_triangle(glm::vec3 point, glm::vec3 a, glm::vec3 b, glm::vec3 c) {
    const glm::vec3 ab = b - a, ac = c - a, ap = point - a;
    const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return glm::length(ap);
    const glm::vec3 bp = point - b;
    const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return glm::length(bp);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return glm::length(ap - ab * (d1 / (d1 - d3)));
    const glm::vec3 cp = point - c;
    const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return glm::length(cp);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return glm::length(ap - ac * (d2 / (d2 - d6)));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && d4 >= d3 && d5 >= d6) {
        return glm::length(bp - (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))));
    }
    const float all = va + vb + vc;
    if (all == 0.0f) return std::min({glm::length(ap), glm::length(bp), glm::length(cp)});
    return glm::length(ap - ab * (vb / all) - ac * (vc / all));
}

// How far each point of a piece is from its simpler version.
std::vector<float> distances(const Piece& piece, const std::vector<uint32_t>& simpler) {
    std::vector<float> result;
    for (const Vertex& vertex : piece.vertices) {
        float nearest = std::numeric_limits<float>::max();
        for (size_t i = 0; i < simpler.size(); i += 3) {
            nearest = std::min(
                nearest, distance_to_triangle(vertex.position, piece.vertices[simpler[i]].position,
                                              piece.vertices[simpler[i + 1]].position,
                                              piece.vertices[simpler[i + 2]].position));
        }
        result.push_back(nearest);
    }
    return result;
}

// The triangles of a piece, as few as an error in meters allows, but never none.
std::vector<uint32_t> simplify(const Piece& piece, float error) {
    // Changes of normals count a little, so that round things stay round.
    constexpr float kWeights[] = {0.002f, 0.002f, 0.002f};
    // Checking larger pieces takes too long.
    const bool can_check = piece.indices.size() * piece.vertices.size() < 3'000'000;
    std::vector<unsigned char> locks(piece.vertices.size(), 0);
    float allowed = error;
    for (int i = 0; i < 12; ++i) {
        std::vector<uint32_t> found(piece.indices.size());
        found.resize(meshopt_simplifyWithAttributes(
            found.data(), piece.indices.data(), piece.indices.size(), &piece.vertices[0].position.x,
            piece.vertices.size(), sizeof(Vertex), &piece.vertices[0].normal.x, sizeof(Vertex),
            kWeights, std::size(kWeights), locks.data(), 0, allowed,
            meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPermissive |
                meshopt_SimplifyErrorClamped,
            nullptr));
        if (!can_check && !found.empty()) return found;
        // Meshoptimizer only knows how far the planes of the triangles move. Almost nothing, if a
        // blade of grass loses its thin tip. So the points that get lost must stay.
        const std::vector<float> away = distances(piece, found);
        std::vector<uint32_t> lost;
        for (uint32_t k = 0; k < away.size(); ++k) {
            if (away[k] > error) lost.push_back(k);
        }
        if (lost.empty()) return found;
        std::sort(lost.begin(), lost.end(),
                  [&](uint32_t a, uint32_t b) { return away[a] > away[b]; });
        // One of those next to each other is enough.
        const size_t before = static_cast<size_t>(std::count(locks.begin(), locks.end(), 0));
        std::vector<uint32_t> kept;
        for (const uint32_t point : lost) {
            const glm::vec3 place = piece.vertices[point].position;
            const float space = std::min(away[point], glm::distance(piece.ends[0], piece.ends[1]));
            if (std::any_of(kept.begin(), kept.end(), [&](uint32_t other) {
                    return glm::distance(piece.vertices[other].position, place) < 0.7f * space;
                })) {
                continue;
            }
            kept.push_back(point);
            locks[point] = meshopt_SimplifyVertex_Lock;
        }
        if (static_cast<size_t>(std::count(locks.begin(), locks.end(), 0)) == before) {
            allowed *= 0.7f;
        }
    }
    return piece.indices;
}

// Which pieces to leave out, and how far off that is.
struct Thinning {
    std::vector<uint32_t> order;  // the pieces, with those that stay the longest first
    std::vector<float> errors;    // in meters, if only this many plus 1 stay
    std::vector<float> area;      // of those
};

float growth_counts(const Piece& piece) {
    return piece.is_long ? kThinGrowthCounts : kGrowthCounts;
}

Thinning thin_out(const std::vector<Piece>& pieces) {
    std::vector<float> areas;
    for (const Piece& piece : pieces) areas.push_back(piece.area);
    std::vector<float> sorted = areas;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<ptrdiff_t>(sorted.size() / 2),
                     sorted.end());
    const float large = kLargePiece * sorted[sorted.size() / 2];
    const float all = std::accumulate(areas.begin(), areas.end(), 0.0f);

    Thinning result;
    std::vector<float> gaps(pieces.size(), std::numeric_limits<float>::max());
    std::vector<bool> kept(pieces.size(), false);
    // Always adds the piece that is the farthest from those that already stay.
    for (size_t count = 0; count < pieces.size(); ++count) {
        size_t next = pieces.size();
        for (size_t i = 0; i < pieces.size(); ++i) {
            if (kept[i]) continue;
            if (next == pieces.size()) next = i;
            const bool is_large = areas[i] > large;
            const bool next_is_large = areas[next] > large;
            if (is_large != next_is_large ? is_large : gaps[i] > gaps[next]) next = i;
        }
        const Piece& added = pieces[next];
        kept[next] = true;
        gaps[next] = 0.0f;
        result.order.push_back(static_cast<uint32_t>(next));
        result.area.push_back((count > 0 ? result.area.back() : 0.0f) + added.area);
        // What was at one place is now at the next piece that stays, and those are wider.
        const float wider = all / std::max(result.area.back(), 1e-20f);
        float worst = 0.0f;
        for (size_t i = 0; i < pieces.size(); ++i) {
            const Piece& piece = pieces[i];
            if (!kept[i]) {
                const auto gap = [&](size_t end) {
                    return glm::distance(piece.ends[0], added.ends[end]) +
                           glm::distance(piece.ends[1], added.ends[1 - end]);
                };
                gaps[i] = std::min(gaps[i], 0.5f * std::min(gap(0), gap(1)));
                // A thin piece changes little of the picture, wherever it goes.
                worst = std::max(worst, std::min(gaps[i], std::sqrt(gaps[i] * piece.width)));
            } else {
                worst = std::max(worst, growth_counts(piece) * piece.width * (wider - 1.0f));
            }
        }
        result.errors.push_back(worst);
    }
    return result;
}

struct Side {
    std::array<glm::vec3, 3> corners;
    glm::vec3 facing{0.0f};  // all zero without a size
};

// How far in front of a side another one is that faces the other way, at a point of the first. No
// result if it is not in front of or behind that point.
std::optional<float> gap_at(glm::vec3 point, const Side& side, const Side& other) {
    const float slope = glm::dot(side.facing, other.facing);
    const float away = glm::dot(other.corners[0] - point, other.facing) / slope;
    const glm::vec3 hit = point + side.facing * away;
    for (size_t i = 0; i < 3; ++i) {
        const glm::vec3 edge = other.corners[(i + 1) % 3] - other.corners[i];
        if (glm::dot(glm::cross(edge, hit - other.corners[i]), other.facing) < 0.0f) {
            return std::nullopt;
        }
    }
    return away;
}

// How far each side has to move forward, so that both sides of a thin piece are in front of what is
// between them. Simplifying can leave them at the same place, or even behind each other.
std::vector<float> steps_apart(const std::vector<Side>& sides, float thickness, float error) {
    std::vector<float> steps(sides.size(), 0.0f);
    if (sides.size() > kMostSides) return steps;
    for (size_t i = 0; i < sides.size(); ++i) {
        const auto& [a, b, c] = sides[i].corners;
        for (const Side& other : sides) {
            if (glm::dot(sides[i].facing, other.facing) > -0.5f) continue;
            for (const glm::vec3& shares :
                 {glm::vec3(1, 1, 1), glm::vec3(4, 1, 1), glm::vec3(1, 4, 1), glm::vec3(1, 1, 4),
                  glm::vec3(1, 4, 4), glm::vec3(4, 1, 4), glm::vec3(4, 4, 1)}) {
                const glm::vec3 point =
                    (a * shares.x + b * shares.y + c * shares.z) / (shares.x + shares.y + shares.z);
                const std::optional<float> gap = gap_at(point, sides[i], other);
                // Farther in front, it is another part of the piece.
                if (!gap || *gap > 2.0f * error) continue;
                steps[i] = std::max(steps[i], 0.5f * (*gap + thickness));
            }
        }
    }
    return steps;
}

// Adds a piece to a level, wider than it is.
void add_piece(Geometry& geometry, Geometry::Level& level, const Piece& piece,
               const std::vector<uint32_t>& indices, float wider) {
    const auto widened = [&](glm::vec3 position) {
        const glm::vec3 offset = position - piece.center;
        if (!piece.is_long) return piece.center + offset * std::sqrt(wider);
        const float t = glm::dot(offset, piece.along);
        const glm::vec3 middle =
            piece.along * t + piece.at + piece.by * t + piece.by_square * t * t;
        return position + (offset - middle) * (wider - 1.0f);
    };
    std::vector<Side> sides;
    for (size_t i = 0; i < indices.size(); i += 3) {
        Side& side = sides.emplace_back();
        for (size_t k = 0; k < 3; ++k) {
            side.corners[k] = widened(piece.vertices[indices[i + k]].position);
        }
        const glm::vec3 across =
            glm::cross(side.corners[1] - side.corners[0], side.corners[2] - side.corners[0]);
        const float size = glm::length(across);
        if (size > 0.0f) side.facing = across / size;
    }
    const std::vector<float> steps = steps_apart(sides, kThickness * piece.width, level.error);

    constexpr uint32_t kNone = UINT32_MAX;
    std::vector<uint32_t> places(piece.vertices.size(), kNone);
    for (size_t i = 0; i < indices.size(); i += 3) {
        const Side& side = sides[i / 3];
        const float step = steps[i / 3];
        for (size_t corner = 0; corner < 3; ++corner) {
            // The simpler triangle can have gotten the vertex of another side that met here, such
            // as the one below a blade of grass. Its light would be wrong.
            const uint32_t start = indices[i + corner];
            uint32_t best = start;
            const auto fit = [&](uint32_t vertex) {
                return glm::dot(piece.vertices[vertex].normal, side.facing);
            };
            for (uint32_t other = piece.same_place[start]; other != start;
                 other = piece.same_place[other]) {
                if (fit(other) > fit(best)) best = other;
            }
            const bool fits = fit(best) >= 0.2f || side.facing == glm::vec3(0.0f);
            if (fits && step == 0.0f && places[best] != kNone) {
                level.indices.push_back(places[best]);
                continue;
            }
            Vertex vertex = piece.vertices[best];
            vertex.position = side.corners[corner] + side.facing * step;
            if (!fits) vertex.normal = side.facing;
            const uint32_t number =
                static_cast<uint32_t>(geometry.vertices.size() + geometry.level_vertices.size());
            if (fits && step == 0.0f) places[best] = number;
            geometry.level_vertices.push_back(vertex);
            level.indices.push_back(number);
        }
    }
}

}  // namespace

void add_crowd_levels(Geometry& geometry) {
    geometry.levels.clear();
    geometry.level_vertices.clear();
    // The levels get vertices of their own, which no skeleton or blend shape would move.
    const bool moves = !geometry.skin.empty() || !geometry.shapes.names.empty();
    if (moves || geometry.indices.empty()) return;
    std::vector<Piece> pieces = find_pieces(geometry);
    if (pieces.size() < kFewestPieces) return;
    const Thinning thinning = thin_out(pieces);
    const float all = thinning.area.back();
    if (!(all > 0.0f)) return;

    const float size = meshopt_simplifyScale(&geometry.vertices[0].position.x,
                                             geometry.vertices.size(), sizeof(Vertex));
    size_t last = geometry.indices.size();
    for (float error = kFirstError * size;
         error < kLastError * size && geometry.levels.size() < kMaxLevels; error *= 1.5f) {
        size_t count = pieces.size();
        while (count > 1 && thinning.errors[count - 2] <= error) --count;
        std::vector<std::vector<uint32_t>> simpler;
        size_t total = 0;
        for (size_t i = 0; i < count; ++i) {
            simpler.push_back(simplify(pieces[thinning.order[i]], error));
            total += simpler.back().size();
        }
        if (static_cast<float>(total) > kWorthIt * static_cast<float>(last)) continue;
        Geometry::Level level;
        level.error = error;
        for (size_t i = 0; i < count; ++i) {
            const Piece& piece = pieces[thinning.order[i]];
            const float left = area_of(piece.vertices, simpler[i]);
            const float lost = left > 0.0f ? piece.area / left : 1.0f;
            // Wider for the pieces that are gone, and for what this one lost, as far as the error
            // allows. A long piece must not gain more than that in all.
            const float thinner = all / thinning.area[count - 1];
            const float most = 1.0f + error / (growth_counts(piece) * std::max(piece.width, 1e-9f));
            const float wider =
                piece.is_long ? std::max(thinner, std::min(thinner * std::max(lost, 1.0f), most))
                              : thinner * std::clamp(lost, 1.0f, most);
            add_piece(geometry, level, piece, simpler[i], wider);
        }
        last = total;
        geometry.levels.push_back(std::move(level));
    }
}

}  // namespace kiln
