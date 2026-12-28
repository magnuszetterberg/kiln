#include "kiln/assets/model.h"
#include "kiln/assets/levels.h"

#include <cgltf.h>
#include <ufbx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <glm/gtc/type_ptr.hpp>
#include <locale>
#include <map>
#include <numeric>
#include <optional>
#include <sstream>
#include <tuple>
#include <utility>

#include "kiln/assets/tangents.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

// Moves geometry into place, and keeps its triangles facing the same way if it is mirrored.
void transform(Geometry& geometry, const glm::mat4& matrix) {
    const glm::mat3 m(matrix);
    const float side = glm::determinant(m) < 0.0f ? -1.0f : 1.0f;
    const glm::mat3 cofactor(glm::cross(m[1], m[2]), glm::cross(m[2], m[0]),
                             glm::cross(m[0], m[1]));
    for (Vertex& vertex : geometry.vertices) {
        vertex.position = glm::vec3(matrix * glm::vec4(vertex.position, 1.0f));
        const glm::vec3 normal = cofactor * vertex.normal * side;
        const float length = glm::length(normal);
        vertex.normal = length > 0.0f ? normal / length : glm::vec3(0, 1, 0);
        const glm::vec3 tangent = m * glm::vec3(vertex.tangent);
        const float tangent_length = glm::length(tangent);
        vertex.tangent = tangent_length > 0.0f
                             ? glm::vec4(tangent / tangent_length, vertex.tangent.w * side)
                             : glm::vec4(0.0f);
    }
    if (side < 0.0f) {
        for (size_t i = 0; i + 2 < geometry.indices.size(); i += 3) {
            std::swap(geometry.indices[i + 1], geometry.indices[i + 2]);
        }
    }
}

// Gives every triangle its own vertices, with a normal that points straight out. Keeps the numbers
// of vertices.
void make_flat_normals(Geometry& geometry, std::vector<uint32_t>& numbers) {
    Geometry flat;
    std::vector<uint32_t> flat_numbers;
    for (size_t i = 0; i + 2 < geometry.indices.size(); i += 3) {
        Vertex corners[3];
        for (size_t j = 0; j < 3; ++j) corners[j] = geometry.vertices[geometry.indices[i + j]];
        const glm::vec3 normal = glm::cross(corners[1].position - corners[0].position,
                                            corners[2].position - corners[0].position);
        const float length = glm::length(normal);
        for (Vertex& corner : corners) {
            corner.normal = length > 0.0f ? normal / length : glm::vec3(0, 1, 0);
            flat.indices.push_back(static_cast<uint32_t>(flat.vertices.size()));
            flat.vertices.push_back(corner);
        }
        for (size_t j = 0; j < 3; ++j) {
            const uint32_t index = geometry.indices[i + j];
            if (!geometry.skin.empty()) flat.skin.push_back(geometry.skin[index]);
            flat_numbers.push_back(numbers[index]);
        }
    }
    geometry = std::move(flat);
    numbers = std::move(flat_numbers);
}

// A blend shape as it is in a file, with a change for every vertex there. Normals can be missing.
struct FileShape {
    std::string name;
    float rest = 0.0f;
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
};

// Adds the blend shapes of a mesh that the matrix will move into place. The numbers tell which
// vertex of the file each vertex was.
void add_shapes(Geometry& geometry, const std::vector<FileShape>& shapes,
                const std::vector<uint32_t>& numbers, const glm::mat4& matrix) {
    if (shapes.empty()) return;
    const glm::mat3 m(matrix);
    const float side = glm::determinant(m) < 0.0f ? -1.0f : 1.0f;
    const glm::mat3 cofactor =
        side * glm::mat3(glm::cross(m[1], m[2]), glm::cross(m[2], m[0]), glm::cross(m[0], m[1]));
    glm::vec3 low(INFINITY);
    glm::vec3 high(-INFINITY);
    for (const Vertex& vertex : geometry.vertices) {
        low = glm::min(low, m * vertex.position);
        high = glm::max(high, m * vertex.position);
    }
    // Many files also list the vertices that stay where they are, sometimes with rounding errors.
    const float least_move = 1e-5f * glm::length(high - low);
    constexpr float kLeastTurn = 1e-3f;
    BlendShapes& made = geometry.shapes;
    for (const FileShape& shape : shapes) {
        made.names.push_back(shape.name);
        made.rest.push_back(shape.rest);
    }
    made.first.push_back(0);
    for (size_t i = 0; i < geometry.vertices.size(); ++i) {
        const uint32_t number = numbers[i];
        const float length = glm::length(cofactor * geometry.vertices[i].normal);
        for (size_t j = 0; j < shapes.size(); ++j) {
            const FileShape& shape = shapes[j];
            glm::vec3 position(0.0f);
            glm::vec3 normal(0.0f);
            if (number < shape.positions.size()) position = m * shape.positions[number];
            if (number < shape.normals.size() && length > 0.0f) {
                normal = cofactor * shape.normals[number] / length;
            }
            if (glm::length(position) <= least_move && glm::length(normal) <= kLeastTurn) continue;
            made.moves.emplace_back(static_cast<uint32_t>(j), position, normal);
        }
        made.first.push_back(static_cast<uint32_t>(made.moves.size()));
    }
}

std::string shape_name(const char* name, size_t length, size_t index) {
    return length > 0 ? std::string(name, length) : "shape_" + std::to_string(index);
}

// Attaches a whole mesh to one bone.
void bind_to_bone(Geometry& geometry, uint32_t bind) {
    geometry.skin.assign(geometry.vertices.size(), VertexSkin{glm::uvec4(bind, 0, 0, 0)});
}

// Makes weights add up to 1. Vertices without any follow the first bind.
void add_skin(Geometry& geometry, VertexSkin skin, uint32_t first_bind) {
    const float sum = skin.weights.x + skin.weights.y + skin.weights.z + skin.weights.w;
    skin.weights = sum > 0.0f ? skin.weights / sum : glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    skin.binds += first_bind;
    geometry.skin.push_back(skin);
}

struct GltfDeleter {
    void operator()(cgltf_data* data) const { cgltf_free(data); }
};

std::string gltf_problem(cgltf_result result) {
    switch (result) {
        case cgltf_result_file_not_found:
            return "a .bin file it refers to is missing";
        case cgltf_result_data_too_short:
            return "it ends too early";
        case cgltf_result_legacy_gltf:
            return "it uses glTF 1.0";
        default:
            return "it is not valid glTF";
    }
}

std::vector<float> read_floats(const cgltf_accessor& accessor, size_t components) {
    std::vector<float> values;
    if (cgltf_num_components(accessor.type) != components) return values;
    values.resize(accessor.count * components);
    if (cgltf_accessor_unpack_floats(&accessor, values.data(), values.size()) != values.size()) {
        values.clear();
    }
    return values;
}

// Reads the weights of a skin whose first bind has this number. Returns what is wrong, or nothing.
std::string read_skin(const cgltf_primitive& primitive, const cgltf_skin& skin, uint32_t first_bind,
                      Geometry& geometry) {
    const cgltf_accessor* joints = cgltf_find_accessor(&primitive, cgltf_attribute_type_joints, 0);
    const cgltf_accessor* weights =
        cgltf_find_accessor(&primitive, cgltf_attribute_type_weights, 0);
    const size_t count = geometry.vertices.size();
    if (joints == nullptr || weights == nullptr || joints->count != count) {
        return "a skinned mesh has no weights";
    }
    const std::vector<float> weight = read_floats(*weights, 4);
    if (weight.size() != count * 4) return "a skinned mesh has unreadable weights";
    for (size_t i = 0; i < count; ++i) {
        VertexSkin vertex;
        if (cgltf_accessor_read_uint(joints, i, &vertex.binds[0], 4) == 0) {
            return "a skinned mesh has unreadable joints";
        }
        for (int j = 0; j < 4; ++j) {
            if (vertex.binds[j] >= skin.joints_count) return "a mesh refers to a missing joint";
        }
        vertex.weights = glm::make_vec4(&weight[i * 4]);
        add_skin(geometry, vertex, first_bind);
    }
    return {};
}

std::string name_of_target(const cgltf_mesh& mesh, size_t index) {
    const char* name = index < mesh.target_names_count ? mesh.target_names[index] : nullptr;
    return shape_name(name, name != nullptr ? std::strlen(name) : 0, index);
}

// Returns what is wrong, or nothing.
std::string read_shapes(const cgltf_primitive& primitive, const cgltf_node& node,
                        size_t vertex_count, std::vector<FileShape>& shapes) {
    const cgltf_mesh& mesh = *node.mesh;
    const auto read = [&](const cgltf_accessor& accessor, std::vector<glm::vec3>& list) {
        const std::vector<float> values = read_floats(accessor, 3);
        if (values.size() != vertex_count * 3) return false;
        list.resize(vertex_count);
        std::memcpy(list.data(), values.data(), values.size() * sizeof(float));
        return true;
    };
    for (size_t i = 0; i < primitive.targets_count; ++i) {
        FileShape& shape = shapes.emplace_back();
        shape.name = name_of_target(mesh, i);
        if (i < mesh.weights_count) shape.rest = mesh.weights[i];
        if (i < node.weights_count) shape.rest = node.weights[i];
        const cgltf_morph_target& target = primitive.targets[i];
        for (size_t j = 0; j < target.attributes_count; ++j) {
            const cgltf_attribute& attribute = target.attributes[j];
            const bool ok = attribute.type == cgltf_attribute_type_position
                                ? read(*attribute.data, shape.positions)
                            : attribute.type == cgltf_attribute_type_normal
                                ? read(*attribute.data, shape.normals)
                                : true;
            if (!ok) return "the blend shape \"" + shape.name + "\" does not fit its mesh";
        }
    }
    return {};
}

// Reads a part of the mesh of a node, which the matrix will move into place. Returns what is wrong,
// or nothing.
std::string read_primitive(const cgltf_primitive& primitive, const cgltf_node& node,
                           uint32_t first_bind, const glm::mat4& matrix, Geometry& geometry) {
    const cgltf_skin* skin = node.skin;
    const cgltf_accessor* positions =
        cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
    const cgltf_accessor* normals = cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
    const cgltf_accessor* uvs = cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, 0);
    if (positions == nullptr) return "a mesh has no positions";
    const std::vector<float> position = read_floats(*positions, 3);
    const std::vector<float> normal =
        normals != nullptr ? read_floats(*normals, 3) : std::vector<float>();
    const std::vector<float> uv = uvs != nullptr ? read_floats(*uvs, 2) : std::vector<float>();
    if (position.empty()) return "a mesh has unreadable positions";
    if (!normal.empty() && normal.size() != position.size()) return "a mesh has too few normals";
    if (!uv.empty() && uv.size() / 2 != position.size() / 3) return "a mesh has too few UVs";

    const size_t count = position.size() / 3;
    geometry.vertices.resize(count);
    for (size_t i = 0; i < count; ++i) {
        Vertex& vertex = geometry.vertices[i];
        vertex.position = glm::make_vec3(&position[i * 3]);
        vertex.normal = normal.empty() ? glm::vec3(0.0f) : glm::make_vec3(&normal[i * 3]);
        vertex.u = uv.empty() ? 0.0f : uv[i * 2];
        vertex.v = uv.empty() ? 0.0f : uv[i * 2 + 1];
    }
    if (skin != nullptr) {
        const std::string problem = read_skin(primitive, *skin, first_bind, geometry);
        if (!problem.empty()) return problem;
    }
    const size_t corners = primitive.indices != nullptr ? primitive.indices->count : count;
    std::vector<uint32_t> order(corners);
    for (size_t i = 0; i < corners; ++i) {
        const size_t index =
            primitive.indices != nullptr ? cgltf_accessor_read_index(primitive.indices, i) : i;
        if (index >= count) return "a mesh refers to a vertex that does not exist";
        order[i] = static_cast<uint32_t>(index);
    }
    if (primitive.type == cgltf_primitive_type_triangles) {
        order.resize(corners - corners % 3);
        geometry.indices = std::move(order);
    } else {
        const bool fan = primitive.type == cgltf_primitive_type_triangle_fan;
        for (size_t i = 0; i + 2 < corners; ++i) {
            // Every second triangle of a strip is wound the other way.
            const size_t flip = !fan && i % 2 == 1 ? 1 : 0;
            geometry.indices.push_back(order[fan ? 0 : i]);
            geometry.indices.push_back(order[i + 1 + flip]);
            geometry.indices.push_back(order[i + 2 - flip]);
        }
    }
    std::vector<FileShape> shapes;
    const std::string problem = read_shapes(primitive, node, count, shapes);
    if (!problem.empty()) return problem;
    std::vector<uint32_t> numbers(count);
    std::iota(numbers.begin(), numbers.end(), 0u);
    if (normal.empty()) {
        make_flat_normals(geometry, numbers);
        for (FileShape& shape : shapes) shape.normals.clear();
    }
    // Tangents in the file are ignored. Not every tool agrees on which side is up in the image, and
    // the wrong side turns bumps into dents.
    make_tangents(geometry, shapes.empty() ? nullptr : &numbers);
    add_shapes(geometry, shapes, numbers, matrix);
    return {};
}

TexturedMaterial read_material(const cgltf_material& source) {
    TexturedMaterial material;
    const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
    // glTF's defaults, for a material without this block.
    material.base_color = glm::vec3(1.0f);
    material.metallic = 1.0f;
    material.roughness = 1.0f;
    if (source.has_pbr_metallic_roughness != 0) {
        material.base_color = glm::make_vec3(pbr.base_color_factor);
        material.metallic = pbr.metallic_factor;
        material.roughness = pbr.roughness_factor;
    }
    material.emissive = glm::make_vec3(source.emissive_factor);
    if (source.has_emissive_strength != 0) {
        material.emissive *= source.emissive_strength.emissive_strength;
    }
    if (source.has_clearcoat != 0 && source.clearcoat.clearcoat_factor > 0.0f) {
        material.finish = Finish::kClearCoat;
        material.finish_strength = source.clearcoat.clearcoat_factor;
        material.finish_roughness = source.clearcoat.clearcoat_roughness_factor;
    } else if (source.has_sheen != 0) {
        const glm::vec3 color = glm::make_vec3(source.sheen.sheen_color_factor);
        const float strength = std::max({color.r, color.g, color.b});
        if (strength > 0.0f) {
            material.finish = Finish::kCloth;
            material.finish_strength = strength;
            material.finish_roughness = source.sheen.sheen_roughness_factor;
            const float gray = std::min({color.r, color.g, color.b}) / strength;
            material.finish_tint = 1.0f - gray;
        }
    } else if (source.has_anisotropy != 0 && source.anisotropy.anisotropy_strength > 0.0f) {
        material.finish = Finish::kBrushed;
        material.finish_strength = source.anisotropy.anisotropy_strength;
    }
    if (source.alpha_mode != cgltf_alpha_mode_opaque) {
        const bool cutout = source.alpha_mode == cgltf_alpha_mode_mask;
        material.transparency = cutout ? Transparency::kCutout : Transparency::kFade;
        if (source.has_pbr_metallic_roughness != 0) material.opacity = pbr.base_color_factor[3];
        material.cutoff = source.alpha_cutoff;
    }
    material.double_sided = source.double_sided != 0;
    return material;
}

// Loads the images of a model, each only once for every way it is used.
class ImageLoader {
public:
    explicit ImageLoader(const fs::path& model) : model_(model) {}

    // The key identifies the image. File gives its contents, and is only called the first time.
    template <typename File>
    void load(const void* key, TexturedMaterial::Slot slot, TexturedMaterial& material, File file) {
        const TextureUse use = texture_use(slot, material.transparency);
        auto [entry, added] = loaded_.try_emplace({key, use});
        if (added && !error_) {
            const Result<std::string> content = file();
            const auto texture = content.ok()
                                     ? decode_texture(content.value(), use, model_.generic_string())
                                     : Result<std::shared_ptr<const Texture>>(content.error());
            if (texture.ok()) {
                entry->second = texture.value();
            } else {
                error_ = texture.error();
            }
        }
        material.textures[slot] = entry->second;
    }
    const std::optional<Error>& error() const { return error_; }

private:
    fs::path model_;
    std::map<std::pair<const void*, TextureUse>, std::shared_ptr<const Texture>> loaded_;
    std::optional<Error> error_;
};

Result<std::string> read_image(const cgltf_image& image, const fs::path& model) {
    if (image.buffer_view != nullptr) {
        const auto* data = reinterpret_cast<const char*>(cgltf_buffer_view_data(image.buffer_view));
        if (data == nullptr) return std::string();
        return std::string(data, image.buffer_view->size);
    }
    std::string uri = image.uri != nullptr ? image.uri : "";
    if (!uri.starts_with("data:")) {
        uri.resize(cgltf_decode_uri(uri.data()));
        return read_file(model.parent_path() / fs::path(uri));
    }
    const size_t start = uri.find("base64,");
    if (start == std::string::npos) return std::string();
    std::string text = uri.substr(start + 7);
    while (text.ends_with('=')) text.pop_back();
    const size_t size = text.size() * 3 / 4;
    void* decoded = nullptr;
    const cgltf_options options{};
    if (cgltf_load_buffer_base64(&options, size, text.c_str(), &decoded) != cgltf_result_success) {
        return std::string();
    }
    std::string bytes(static_cast<const char*>(decoded), size);
    std::free(decoded);
    return bytes;
}

BonePose rest_of(const cgltf_node& node) {
    glm::mat4 matrix;
    cgltf_node_transform_local(&node, glm::value_ptr(matrix));
    BonePose rest;
    if (node.has_matrix != 0) return to_pose(matrix);
    rest.position = glm::make_vec3(node.translation);
    rest.rotation = glm::normalize(
        glm::quat(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]));
    rest.scale = glm::make_vec3(node.scale);
    return rest;
}

// Turns one channel of an animation into keys that are connected by straight lines. With several
// columns, there are as many values for each key, and only one of them is read.
template <typename T, int N>
void read_keys(const cgltf_animation_sampler& sampler, Animation::Keys<T>& keys, float& length,
               size_t columns = 1, size_t column = 0) {
    const std::vector<float> times = read_floats(*sampler.input, 1);
    const std::vector<float> values = read_floats(*sampler.output, N);
    const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
    // Curves have the slope before and after each value.
    const size_t stride = cubic ? 3 : 1;
    if (times.empty() || values.size() < times.size() * stride * columns * N) return;
    using Numbers = glm::vec<N, float>;
    const auto number = [&](size_t key, size_t part) {
        Numbers result;
        for (int i = 0; i < N; ++i) {
            result[i] =
                values[((key * stride + part) * columns + column) * N + static_cast<size_t>(i)];
        }
        return result;
    };
    const auto add = [&](float time, const Numbers& value) {
        if constexpr (N == 4) {
            keys.emplace_back(time, glm::normalize(glm::quat(value.w, value.x, value.y, value.z)));
        } else if constexpr (N == 1) {
            keys.emplace_back(time, value.x);
        } else {
            keys.emplace_back(time, value);
        }
    };
    for (size_t i = 0; i < times.size(); ++i) {
        const Numbers value = number(i, cubic ? 1 : 0);
        if (i > 0 && sampler.interpolation == cgltf_interpolation_type_step) {
            add(times[i] - 1e-5f, number(i - 1, 0));
        }
        if (i > 0 && cubic) {
            const float width = times[i] - times[i - 1];
            const int steps = static_cast<int>(std::ceil(width * 60.0f));
            for (int step = 1; step < steps; ++step) {
                const float t = static_cast<float>(step) / static_cast<float>(steps);
                const float t2 = t * t;
                const float t3 = t2 * t;
                add(times[i - 1] + width * t, (2.0f * t3 - 3.0f * t2 + 1.0f) * number(i - 1, 1) +
                                                  (t3 - 2.0f * t2 + t) * width * number(i - 1, 2) +
                                                  (3.0f * t2 - 2.0f * t3) * value +
                                                  (t3 - t2) * width * number(i, 0));
            }
        }
        add(times[i], value);
    }
    length = std::max(length, times.back());
}

std::shared_ptr<const Animation> read_animation(const cgltf_animation& source, size_t index,
                                                const std::map<const cgltf_node*, int>& bones,
                                                const Skeleton& skeleton) {
    Animation animation;
    animation.name = source.name != nullptr ? source.name : std::to_string(index);
    animation.length = 0.0f;
    std::map<int, Animation::Track> tracks;
    for (size_t i = 0; i < source.channels_count; ++i) {
        const cgltf_animation_channel& channel = source.channels[i];
        const auto bone = bones.find(channel.target_node);
        if (bone == bones.end()) continue;
        if (channel.target_path == cgltf_animation_path_type_weights) {
            const cgltf_mesh* mesh = channel.target_node->mesh;
            const size_t count = mesh != nullptr && mesh->primitives_count > 0
                                     ? mesh->primitives[0].targets_count
                                     : 0;
            for (size_t j = 0; j < count; ++j) {
                // Parts of a face often have the same shapes, and move together.
                Animation::Keys<float>& keys = animation.shapes[name_of_target(*mesh, j)];
                if (!keys.empty()) continue;
                read_keys<float, 1>(*channel.sampler, keys, animation.length, count, j);
            }
            continue;
        }
        Animation::Track& track = tracks[bone->second];
        track.bone = skeleton.bones[static_cast<size_t>(bone->second)].name;
        if (channel.target_path == cgltf_animation_path_type_translation) {
            read_keys<glm::vec3, 3>(*channel.sampler, track.positions, animation.length);
        } else if (channel.target_path == cgltf_animation_path_type_rotation) {
            read_keys<glm::quat, 4>(*channel.sampler, track.rotations, animation.length);
        } else if (channel.target_path == cgltf_animation_path_type_scale) {
            read_keys<glm::vec3, 3>(*channel.sampler, track.scales, animation.length);
        }
    }
    for (auto& [bone, track] : tracks) animation.tracks.push_back(std::move(track));
    animation.length = std::max(animation.length, 0.01f);
    return std::make_shared<Animation>(std::move(animation));
}

// Bones are found by name, so names must be unique.
std::string unique_name(const char* name, size_t length, const Skeleton& skeleton) {
    std::string base(name, length);
    if (base.empty()) base = "bone";
    std::string unique = base;
    for (int i = 2; skeleton.find(unique) >= 0; ++i) unique = base + "_" + std::to_string(i);
    return unique;
}

struct GlbHeader {
    std::string json;   // says what is in the file
    uint64_t data = 0;  // where the rest begins
};

std::optional<GlbHeader> read_glb_header(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    // Three numbers for the whole file, and two for its first chunk, which has the JSON.
    std::array<uint32_t, 5> start{};
    if (!stream.read(reinterpret_cast<char*>(start.data()), sizeof(start))) return std::nullopt;
    constexpr uint32_t kGlb = 0x46546C67;
    constexpr uint32_t kJson = 0x4E4F534A;
    if (start[0] != kGlb || start[4] != kJson || start[3] > start[2]) return std::nullopt;
    // The second chunk also starts with two numbers.
    GlbHeader header{std::string(start[3], ' '), sizeof(start) + uint64_t{start[3]} + 8};
    if (!stream.read(header.json.data(), static_cast<std::streamsize>(header.json.size()))) {
        return std::nullopt;
    }
    return header;
}

// An image inside of a .glb file, without reading the rest.
Result<std::string> read_glb_image(const cgltf_buffer_view& view, const fs::path& path,
                                   const GlbHeader& header) {
    std::ifstream stream(path, std::ios::binary);
    std::string image(view.size, '\0');
    stream.seekg(static_cast<std::streamoff>(header.data + view.offset));
    if (!stream.read(image.data(), static_cast<std::streamsize>(image.size()))) {
        return Error{"cannot read an image in this file", "export it again", path.generic_string()};
    }
    return image;
}

size_t count_parts(const cgltf_data& data) {
    size_t parts = 0;
    for (size_t i = 0; i < data.nodes_count; ++i) {
        if (data.nodes[i].mesh != nullptr) parts += data.nodes[i].mesh->primitives_count;
    }
    return parts;
}

// Parts that are ready are used if they fit, and then most files are not read any further than
// their header.
Result<Model> load_gltf(const fs::path& path, bool with_images,
                        const GeometryParts* ready = nullptr, bool only_header = true) {
    const std::string name = path.generic_string();
    const auto fail = [&](const std::string& problem, const std::string& hint) {
        return Error{"cannot load this mesh file: " + problem, hint, name};
    };
    const std::string again = "export it again";
    const cgltf_options options{};
    const std::optional<GlbHeader> header =
        ready != nullptr && only_header ? read_glb_header(path) : std::nullopt;
    const Result<std::string> file = header ? header->json : read_file(path);
    if (!file.ok()) return file.error();
    cgltf_data* parsed = nullptr;
    cgltf_result result = cgltf_parse(&options, file.value().data(), file.value().size(), &parsed);
    if (result != cgltf_result_success) return fail(gltf_problem(result), again);
    const std::unique_ptr<cgltf_data, GltfDeleter> data(parsed);
    if (header) {
        const bool needs_more = data->skins_count > 0 || data->animations_count > 0;
        if (needs_more) return load_gltf(path, with_images, ready, false);
    }
    // Some can be left out, such as those without triangles, and then it is not known which.
    if (ready != nullptr && count_parts(*data) != ready->size()) {
        return load_gltf(path, with_images);
    }

    const std::vector<std::string> known = {
        "KHR_mesh_quantization", "KHR_materials_emissive_strength", "KHR_materials_clearcoat",
        "KHR_materials_sheen", "KHR_materials_anisotropy"};
    for (size_t i = 0; i < data->extensions_required_count; ++i) {
        const std::string extension = data->extensions_required[i];
        if (std::find(known.begin(), known.end(), extension) == known.end()) {
            return fail("it needs the extension " + extension + ", which Kiln does not support",
                        "export it without that extension, for example without compression");
        }
    }
    if (!header) {
        result = cgltf_load_buffers(&options, data.get(), path.string().c_str());
        if (result != cgltf_result_success) return fail(gltf_problem(result), again);
        result = cgltf_validate(data.get());
        if (result != cgltf_result_success) return fail(gltf_problem(result), again);
    }

    Model model;
    ImageLoader images(path);
    for (size_t i = 0; i < data->materials_count; ++i) {
        const cgltf_material& source = data->materials[i];
        TexturedMaterial& material = model.materials.emplace_back(read_material(source));
        const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
        const std::pair<TexturedMaterial::Slot, const cgltf_texture_view*> views[] = {
            {TexturedMaterial::kBaseColor, &pbr.base_color_texture},
            {TexturedMaterial::kMetallicRoughness, &pbr.metallic_roughness_texture},
            {TexturedMaterial::kNormal, &source.normal_texture},
            {TexturedMaterial::kEmissive, &source.emissive_texture}};
        for (const auto& [slot, view] : views) {
            if (!with_images || view->texture == nullptr || view->texture->image == nullptr) {
                continue;
            }
            const cgltf_image& image = *view->texture->image;
            images.load(&image, slot, material, [&] {
                return header && image.buffer_view != nullptr
                           ? read_glb_image(*image.buffer_view, path, *header)
                           : read_image(image, path);
            });
        }
        if (source.normal_texture.texture != nullptr) {
            material.normal_strength = source.normal_texture.scale;
        }
    }
    if (images.error()) return *images.error();
    const uint32_t no_material = static_cast<uint32_t>(model.materials.size());
    model.materials.emplace_back();

    // Only what is in the file's scene is visible. Files without a scene show everything.
    const cgltf_scene* scene = data->scene != nullptr   ? data->scene
                               : data->scenes_count > 0 ? data->scenes
                                                        : nullptr;
    std::vector<const cgltf_node*> nodes;
    if (scene != nullptr) {
        nodes.assign(scene->nodes, scene->nodes + scene->nodes_count);
        for (size_t i = 0; i < nodes.size(); ++i) {
            const cgltf_node* node = nodes[i];
            nodes.insert(nodes.end(), node->children, node->children + node->children_count);
        }
    } else {
        for (size_t i = 0; i < data->nodes_count; ++i) {
            if (data->nodes[i].parent == nullptr) nodes.push_back(&data->nodes[i]);
        }
        for (size_t i = 0; i < nodes.size(); ++i) {
            const cgltf_node* node = nodes[i];
            nodes.insert(nodes.end(), node->children, node->children + node->children_count);
        }
    }

    // If anything can move, every node becomes a bone, so animations can move any of them.
    Skeleton skeleton;
    std::map<const cgltf_node*, int> bones;
    if (data->skins_count > 0 || data->animations_count > 0) {
        for (const cgltf_node* node : nodes) {
            const auto parent = bones.find(node->parent);
            const std::string bone =
                unique_name(node->name != nullptr ? node->name : "",
                            node->name != nullptr ? std::strlen(node->name) : 0, skeleton);
            bones[node] = static_cast<int>(skeleton.bones.size());
            skeleton.bones.push_back(
                {bone, parent != bones.end() ? parent->second : -1, rest_of(*node)});
        }
    }
    for (const cgltf_node* node : nodes) {
        if (node->mesh == nullptr) continue;
        glm::mat4 matrix;
        cgltf_node_transform_world(node, glm::value_ptr(matrix));
        const uint32_t first_bind = static_cast<uint32_t>(skeleton.binds.size());
        const cgltf_skin* skin = node->skin;
        if (skin != nullptr && skin->joints_count > 0) {
            // Vertices of skinned meshes can be in any space. They are moved to where the first
            // joint puts them, which is their place at rest.
            std::vector<glm::mat4> inverses(skin->joints_count, glm::mat4(1.0f));
            for (size_t i = 0; i < skin->joints_count; ++i) {
                if (skin->inverse_bind_matrices == nullptr) continue;
                cgltf_accessor_read_float(skin->inverse_bind_matrices, i,
                                          glm::value_ptr(inverses[i]), 16);
            }
            cgltf_node_transform_world(skin->joints[0], glm::value_ptr(matrix));
            matrix *= inverses[0];
            for (size_t i = 0; i < skin->joints_count; ++i) {
                const auto bone = bones.find(skin->joints[i]);
                if (bone == bones.end()) return fail("a joint is not in the scene", again);
                skeleton.binds.push_back(
                    {static_cast<uint32_t>(bone->second), inverses[i] * glm::inverse(matrix)});
            }
        } else if (!skeleton.bones.empty()) {
            skeleton.binds.push_back({static_cast<uint32_t>(bones.at(node)), glm::inverse(matrix)});
        }
        const uint32_t object = static_cast<uint32_t>(model.objects.size());
        const char* const name_in_file = node->name != nullptr ? node->name : node->mesh->name;
        model.objects.emplace_back(name_in_file != nullptr ? name_in_file : "");
        for (size_t i = 0; i < node->mesh->primitives_count; ++i) {
            const cgltf_primitive& primitive = node->mesh->primitives[i];
            if (primitive.type != cgltf_primitive_type_triangles &&
                primitive.type != cgltf_primitive_type_triangle_strip &&
                primitive.type != cgltf_primitive_type_triangle_fan) {
                continue;
            }
            const uint32_t material =
                primitive.material != nullptr
                    ? static_cast<uint32_t>(cgltf_material_index(data.get(), primitive.material))
                    : no_material;
            if (ready != nullptr) {
                if (model.parts.size() == ready->size()) return load_gltf(path, with_images);
                model.parts.push_back({(*ready)[model.parts.size()], material, object});
                continue;
            }
            Geometry geometry;
            const std::string problem =
                read_primitive(primitive, *node, first_bind, matrix, geometry);
            if (!problem.empty()) return fail(problem, again);
            if (geometry.indices.empty()) continue;
            transform(geometry, matrix);
            if (skin == nullptr && !skeleton.bones.empty()) bind_to_bone(geometry, first_bind);
            model.parts.push_back(
                {std::make_shared<Geometry>(std::move(geometry)), material, object});
        }
    }
    if (skeleton.bones.empty()) return model;
    for (size_t i = 0; i < data->animations_count; ++i) {
        model.animations.push_back(read_animation(data->animations[i], i, bones, skeleton));
    }
    model.skeleton = std::make_shared<Skeleton>(std::move(skeleton));
    return model;
}

struct UfbxDeleter {
    void operator()(ufbx_scene* scene) const { ufbx_free_scene(scene); }
    void operator()(ufbx_baked_anim* animation) const { ufbx_free_baked_anim(animation); }
};

glm::vec3 to_glm(ufbx_vec3 v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

TexturedMaterial read_material(const ufbx_material& source) {
    TexturedMaterial material;
    const auto factor = [](const ufbx_material_map& map) {
        return map.has_value ? static_cast<float>(map.value_real) : 1.0f;
    };
    if (source.pbr.base_color.has_value) {
        material.base_color = glm::clamp(
            to_glm(source.pbr.base_color.value_vec3) * factor(source.pbr.base_factor), 0.0f, 1.0f);
    }
    if (source.pbr.metalness.has_value) material.metallic = factor(source.pbr.metalness);
    if (source.pbr.roughness.has_value) material.roughness = factor(source.pbr.roughness);
    if (source.pbr.emission_color.has_value) {
        material.emissive =
            to_glm(source.pbr.emission_color.value_vec3) * factor(source.pbr.emission_factor);
    }
    const float opacity = factor(source.pbr.opacity);
    if (opacity < 1.0f) {
        material.transparency = Transparency::kFade;
        material.opacity = std::max(opacity, 0.0f);
    }
    material.double_sided = source.features.double_sided.enabled;
    return material;
}

glm::quat to_glm(ufbx_quat q) {
    return glm::normalize(glm::quat(static_cast<float>(q.w), static_cast<float>(q.x),
                                    static_cast<float>(q.y), static_cast<float>(q.z)));
}

glm::mat4 to_glm(const ufbx_matrix& source) {
    glm::mat4 matrix(1.0f);
    for (int column = 0; column < 4; ++column) {
        matrix[column] = glm::vec4(to_glm(source.cols[column]), column == 3 ? 1.0f : 0.0f);
    }
    return matrix;
}

const ufbx_skin_deformer* skin_of(const ufbx_mesh& mesh) {
    if (mesh.skin_deformers.count == 0) return nullptr;
    const ufbx_skin_deformer* skin = mesh.skin_deformers[0];
    return skin->clusters.count > 0 ? skin : nullptr;
}

std::string name_of(const ufbx_blend_channel& channel) {
    return shape_name(channel.name.data, channel.name.length, channel.typed_id);
}

// Shapes between rest and full weight are left out.
std::vector<FileShape> read_shapes(const ufbx_mesh& mesh) {
    std::vector<FileShape> shapes;
    for (const ufbx_blend_deformer* deformer : mesh.blend_deformers) {
        for (const ufbx_blend_channel* channel : deformer->channels) {
            if (channel->target_shape == nullptr) continue;
            const ufbx_blend_shape& source = *channel->target_shape;
            FileShape& shape = shapes.emplace_back();
            shape.name = name_of(*channel);
            shape.rest = static_cast<float>(channel->weight);
            shape.positions.resize(mesh.num_vertices);
            const bool has_normals = source.normal_offsets.count == source.num_offsets;
            if (has_normals) shape.normals.resize(mesh.num_vertices);
            for (size_t i = 0; i < source.num_offsets; ++i) {
                const uint32_t vertex = source.offset_vertices[i];
                if (vertex >= mesh.num_vertices) continue;
                const float weight = i < source.offset_weights.count
                                         ? static_cast<float>(source.offset_weights[i])
                                         : 1.0f;
                shape.positions[vertex] = weight * to_glm(source.position_offsets[i]);
                if (has_normals) shape.normals[vertex] = weight * to_glm(source.normal_offsets[i]);
            }
        }
    }
    return shapes;
}

std::shared_ptr<const Animation> read_animation(const ufbx_scene& scene,
                                                const ufbx_anim_stack& source,
                                                const Skeleton& skeleton) {
    const std::unique_ptr<ufbx_baked_anim, UfbxDeleter> baked(
        ufbx_bake_anim(&scene, source.anim, nullptr, nullptr));
    if (baked == nullptr) return nullptr;
    Animation animation;
    animation.name = std::string(source.name.data, source.name.length);
    const auto time_of = [&](double time) {
        return static_cast<float>(time - baked->playback_time_begin);
    };
    for (const ufbx_baked_node& node : baked->nodes) {
        Animation::Track& track = animation.tracks.emplace_back();
        track.bone = skeleton.bones[node.typed_id].name;
        for (const ufbx_baked_vec3& key : node.translation_keys) {
            track.positions.emplace_back(time_of(key.time), to_glm(key.value));
        }
        for (const ufbx_baked_quat& key : node.rotation_keys) {
            track.rotations.emplace_back(time_of(key.time), to_glm(key.value));
        }
        for (const ufbx_baked_vec3& key : node.scale_keys) {
            track.scales.emplace_back(time_of(key.time), to_glm(key.value));
        }
    }
    for (const ufbx_blend_channel* channel : scene.blend_channels) {
        const ufbx_baked_element* element =
            ufbx_find_baked_element_by_element_id(baked.get(), channel->element_id);
        if (element == nullptr) continue;
        for (const ufbx_baked_prop& property : element->props) {
            if (std::strcmp(property.name.data, UFBX_DeformPercent) != 0) continue;
            Animation::Keys<float>& keys = animation.shapes[name_of(*channel)];
            if (!keys.empty()) continue;
            for (const ufbx_baked_vec3& key : property.keys) {
                keys.emplace_back(time_of(key.time), static_cast<float>(key.value.x) / 100.0f);
            }
        }
    }
    if (animation.tracks.empty() && animation.shapes.empty()) return nullptr;
    animation.length = static_cast<float>(baked->playback_duration);
    if (animation.length <= 0.0f) {
        // Not every file says how long its animation is.
        for (const Animation::Track& track : animation.tracks) {
            if (!track.rotations.empty()) {
                animation.length = std::max(animation.length, track.rotations.back().first);
            }
            if (!track.positions.empty()) {
                animation.length = std::max(animation.length, track.positions.back().first);
            }
        }
        for (const auto& [name, keys] : animation.shapes) {
            if (!keys.empty()) animation.length = std::max(animation.length, keys.back().first);
        }
    }
    animation.length = std::max(animation.length, 0.01f);
    return std::make_shared<Animation>(std::move(animation));
}

// The matrix will move it into place.
Geometry read_part(const ufbx_mesh& mesh, const ufbx_mesh_part& part, uint32_t first_bind,
                   const std::vector<FileShape>& shapes, const glm::mat4& matrix) {
    const ufbx_skin_deformer* skin = skin_of(mesh);
    Geometry geometry;
    std::vector<uint32_t> numbers;
    std::vector<uint32_t> triangles(mesh.max_face_triangles * 3);
    for (const uint32_t face : part.face_indices) {
        const uint32_t count =
            ufbx_triangulate_face(triangles.data(), triangles.size(), &mesh, mesh.faces[face]);
        for (uint32_t i = 0; i < count * 3; ++i) {
            const uint32_t corner = triangles[i];
            Vertex vertex{};
            vertex.position = to_glm(mesh.vertex_position[corner]);
            vertex.normal = to_glm(mesh.vertex_normal[corner]);
            if (mesh.vertex_uv.exists) {
                // These formats count V upward, and Kiln counts it downward.
                vertex.u = static_cast<float>(mesh.vertex_uv[corner].x);
                vertex.v = 1.0f - static_cast<float>(mesh.vertex_uv[corner].y);
            }
            geometry.vertices.push_back(vertex);
            numbers.push_back(mesh.vertex_indices[corner]);
            if (skin == nullptr) continue;
            VertexSkin weights;
            weights.weights = glm::vec4(0.0f);
            const uint32_t index = mesh.vertex_indices[corner];
            if (index < skin->vertices.count) {
                const ufbx_skin_vertex& source = skin->vertices[index];
                // The heaviest come first.
                for (uint32_t j = 0; j < std::min(source.num_weights, 4u); ++j) {
                    const ufbx_skin_weight& weight = skin->weights[source.weight_begin + j];
                    weights.binds[static_cast<int>(j)] = weight.cluster_index;
                    weights.weights[static_cast<int>(j)] = static_cast<float>(weight.weight);
                }
            }
            add_skin(geometry, weights, first_bind);
        }
    }
    std::vector<uint32_t>* const kept = shapes.empty() ? nullptr : &numbers;
    merge_vertices(geometry, kept);
    make_tangents(geometry, kept);
    add_shapes(geometry, shapes, numbers, matrix);
    return geometry;
}

Result<Model> load_fbx_or_obj(const fs::path& path, bool with_images) {
    const std::string name = path.generic_string();
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    ufbx_load_opts options{};
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0f;
    options.generate_missing_normals = true;
    // The colors of an .obj file are in a separate .mtl file.
    options.load_external_files = true;
    options.ignore_missing_external_files = true;
    const std::string native = path.string();
    options.filename = {native.data(), native.size()};
    ufbx_error error;
    const std::unique_ptr<ufbx_scene, UfbxDeleter> scene(
        ufbx_load_memory(file.value().data(), file.value().size(), &options, &error));
    if (scene == nullptr) {
        std::string problem(error.description.data, error.description.length);
        if (error.info_length > 0) problem += ": " + std::string(error.info, error.info_length);
        return Error{"cannot load this mesh file: " + problem,
                     "export it again, preferably as .glb", name};
    }

    Model model;
    ImageLoader images(path);
    for (const ufbx_material* source : scene->materials) {
        TexturedMaterial& material = model.materials.emplace_back(read_material(*source));
        const std::pair<TexturedMaterial::Slot, const ufbx_material_map*> maps[] = {
            {TexturedMaterial::kBaseColor, &source->pbr.base_color},
            {TexturedMaterial::kNormal, &source->pbr.normal_map},
            {TexturedMaterial::kEmissive, &source->pbr.emission_color}};
        for (const auto& [slot, map] : maps) {
            const ufbx_texture* texture = map->texture;
            if (!with_images || texture == nullptr || !map->texture_enabled) continue;
            images.load(texture, slot, material, [&]() -> Result<std::string> {
                if (texture->content.size > 0) {
                    return std::string(static_cast<const char*>(texture->content.data),
                                       texture->content.size);
                }
                std::string relative(texture->relative_filename.data,
                                     texture->relative_filename.length);
                std::replace(relative.begin(), relative.end(), '\\', '/');
                return read_file(path.parent_path() / fs::path(relative));
            });
        }
    }
    if (images.error()) return *images.error();
    const uint32_t no_material = static_cast<uint32_t>(model.materials.size());
    model.materials.emplace_back();
    // If anything can move, every node becomes a bone, with the same number.
    Skeleton skeleton;
    for (const ufbx_node* node : scene->nodes) {
        const ufbx_transform& rest = node->local_transform;
        skeleton.bones.push_back(
            {unique_name(node->name.data, node->name.length, skeleton),
             node->parent != nullptr ? static_cast<int>(node->parent->typed_id) : -1,
             {to_glm(rest.translation), to_glm(rest.rotation), to_glm(rest.scale)}});
    }
    for (const ufbx_anim_stack* stack : scene->anim_stacks) {
        if (auto animation = read_animation(*scene, *stack, skeleton)) {
            model.animations.push_back(std::move(animation));
        }
    }
    const bool can_move =
        !model.animations.empty() ||
        std::any_of(scene->meshes.begin(), scene->meshes.end(),
                    [](const ufbx_mesh* mesh) { return skin_of(*mesh) != nullptr; });
    for (const ufbx_node* node : scene->nodes) {
        if (node->mesh == nullptr || !node->visible) continue;
        glm::mat4 matrix = to_glm(node->geometry_to_world);
        const ufbx_skin_deformer* skin = skin_of(*node->mesh);
        const uint32_t first_bind = static_cast<uint32_t>(skeleton.binds.size());
        if (skin != nullptr) {
            matrix = to_glm(skin->clusters[0]->geometry_to_world);
            for (const ufbx_skin_cluster* cluster : skin->clusters) {
                skeleton.binds.push_back(
                    {cluster->bone_node->typed_id,
                     to_glm(cluster->geometry_to_bone) * glm::inverse(matrix)});
            }
        } else if (can_move) {
            skeleton.binds.push_back({node->typed_id, glm::inverse(to_glm(node->node_to_world))});
        }
        const std::vector<FileShape> shapes = read_shapes(*node->mesh);
        const uint32_t object = static_cast<uint32_t>(model.objects.size());
        model.objects.emplace_back(node->name.data, node->name.length);
        for (const ufbx_mesh_part& part : node->mesh->material_parts) {
            if (part.num_triangles == 0) continue;
            Geometry geometry = read_part(*node->mesh, part, first_bind, shapes, matrix);
            if (geometry.vertices.empty()) continue;
            transform(geometry, matrix);
            if (skin == nullptr && can_move) bind_to_bone(geometry, first_bind);
            const uint32_t material = part.index < node->materials.count
                                          ? node->materials[part.index]->typed_id
                                          : no_material;
            model.parts.push_back(
                {std::make_shared<Geometry>(std::move(geometry)), material, object});
        }
    }
    if (can_move) model.skeleton = std::make_shared<Skeleton>(std::move(skeleton));
    return model;
}

// Has only triangles, so edges sharper than 40 degrees stay hard, and all others become smooth.
Geometry read_stl(const std::vector<glm::vec3>& corners) {
    const auto less = [](glm::vec3 a, glm::vec3 b) {
        return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
    };
    std::vector<glm::vec3> normals;  // as long as the area is large
    std::map<glm::vec3, std::vector<size_t>, decltype(less)> faces_at(less);
    for (size_t i = 0; i + 2 < corners.size(); i += 3) {
        normals.push_back(glm::cross(corners[i + 1] - corners[i], corners[i + 2] - corners[i]));
        for (size_t j = 0; j < 3; ++j) faces_at[corners[i + j]].push_back(i / 3);
    }
    Geometry geometry;
    constexpr float kSmoothBelow = 0.766f;  // cosine of 40 degrees
    for (size_t face = 0; face < normals.size(); ++face) {
        const float area = glm::length(normals[face]);
        if (area <= 0.0f) continue;
        for (size_t j = 0; j < 3; ++j) {
            const glm::vec3 corner = corners[face * 3 + j];
            glm::vec3 normal(0.0f);
            for (const size_t other : faces_at.at(corner)) {
                const float size = glm::length(normals[other]);
                if (glm::dot(normals[other], normals[face]) >= kSmoothBelow * size * area) {
                    normal += normals[other];
                }
            }
            geometry.indices.push_back(static_cast<uint32_t>(geometry.vertices.size()));
            geometry.vertices.push_back({corner, 0.0f, glm::normalize(normal), 0.0f});
        }
    }
    merge_vertices(geometry);
    return geometry;
}

Result<Model> load_stl(const fs::path& path) {
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    const std::string& data = file.value();
    std::vector<glm::vec3> corners;
    // Binary files have a count of triangles that fits the size. Some also begin with "solid", so
    // that word alone does not tell them from text.
    constexpr size_t kHeader = 84;
    constexpr size_t kTriangle = 50;
    uint32_t count = 0;
    if (data.size() >= kHeader) std::memcpy(&count, data.data() + 80, sizeof(count));
    if (data.size() >= kHeader && data.size() - kHeader >= count * kTriangle &&
        (count > 0 || !data.starts_with("solid"))) {
        for (size_t i = 0; i < count; ++i) {
            glm::vec3 triangle[3];
            std::memcpy(triangle, data.data() + kHeader + i * kTriangle + 12, sizeof(triangle));
            corners.insert(corners.end(), {triangle[0], triangle[1], triangle[2]});
        }
    } else {
        std::istringstream words(data);
        words.imbue(std::locale::classic());
        for (std::string word; words >> word;) {
            glm::vec3 corner;
            if (word == "vertex" && words >> corner.x >> corner.y >> corner.z) {
                corners.push_back(corner);
            }
        }
    }
    for (const glm::vec3 corner : corners) {
        if (std::isfinite(corner.x) && std::isfinite(corner.y) && std::isfinite(corner.z)) continue;
        return Error{"this mesh file is damaged", "export it again", path.generic_string()};
    }
    Model model;
    Geometry geometry = read_stl(corners);
    if (geometry.indices.empty()) return model;
    model.materials.emplace_back();
    model.parts.push_back({std::make_shared<Geometry>(std::move(geometry))});
    model.objects.emplace_back();
    return model;
}

float distance_to_line(glm::vec3 point, const Rig::Line& line) {
    const glm::vec3 along = line.to - line.from;
    const float length = glm::dot(along, along);
    const float t =
        length > 0.0f ? glm::clamp(glm::dot(point - line.from, along) / length, 0.0f, 1.0f) : 0.0f;
    return glm::distance(point, line.from + along * t);
}

}  // namespace

TextureUse texture_use(TexturedMaterial::Slot slot, Transparency transparency) {
    if (slot == TexturedMaterial::kBaseColor && transparency != Transparency::kNone) {
        return transparency == Transparency::kCutout ? TextureUse::kCutout
                                                     : TextureUse::kColorAlpha;
    }
    if (slot == TexturedMaterial::kNormal) return TextureUse::kNormal;
    return slot == TexturedMaterial::kMetallicRoughness ? TextureUse::kSurface : TextureUse::kColor;
}

const std::vector<std::string>& model_suffixes() {
    static const std::vector<std::string> suffixes = {".glb", ".gltf", ".fbx",
                                                      ".obj", ".stl",  kTerrainSuffix};
    return suffixes;
}

NumbersByName Model::shapes() const {
    NumbersByName shapes;
    for (const Part& part : parts) {
        const BlendShapes& own = part.geometry->shapes;
        for (size_t i = 0; i < own.names.size(); ++i) shapes.emplace(own.names[i], own.rest[i]);
    }
    return shapes;
}

bool is_model_file(const fs::path& path) {
    const std::vector<std::string>& known = model_suffixes();
    const std::string name = path.filename().string();
    return std::any_of(known.begin(), known.end(),
                       [&](const std::string& suffix) { return name.ends_with(suffix); });
}

void apply_rig(Model& model, const Rig& rig) {
    for (Model::Part& part : model.parts) {
        Geometry geometry = *part.geometry;
        geometry.skin.clear();
        for (const Vertex& vertex : geometry.vertices) {
            std::vector<std::pair<float, uint32_t>> weights;
            for (size_t i = 0; i < rig.lines.size(); ++i) {
                const Rig::Line& line = rig.lines[i];
                const float radii = distance_to_line(vertex.position, line) / line.radius;
                // Falls off fast enough that a joint bends in one place, but still smoothly.
                weights.emplace_back(std::pow(std::max(radii, 0.05f), -6.0f),
                                     static_cast<uint32_t>(i));
            }
            const size_t count = std::min<size_t>(weights.size(), 4);
            std::partial_sort(weights.begin(), weights.begin() + static_cast<ptrdiff_t>(count),
                              weights.end(), std::greater<>());
            VertexSkin skin;
            skin.weights = glm::vec4(0.0f);
            for (size_t i = 0; i < count; ++i) {
                skin.weights[static_cast<int>(i)] = weights[i].first;
                skin.binds[static_cast<int>(i)] = weights[i].second;
            }
            add_skin(geometry, skin, 0);
        }
        part.geometry = std::make_shared<Geometry>(std::move(geometry));
    }
    model.skeleton = std::make_shared<Skeleton>(rig.skeleton);
    model.animations.clear();
}

Result<Model> load_project_model(const fs::path& root, const std::string& path, bool with_images) {
    if (!path.ends_with(kTerrainSuffix)) return load_model(root / path, with_images);
    Result<Terrain> terrain = load_terrain(root, root / path);
    if (!terrain.ok()) return terrain.error();
    Model model;
    model.terrain = std::make_shared<Terrain>(std::move(terrain.value()));
    model.materials.emplace_back();
    return model;
}

Result<Model> load_model(const fs::path& path, bool with_images) {
    const std::string suffix = path.extension().string();
    if (!is_model_file(path)) {
        return Error{"\"" + suffix + "\" is not a mesh format Kiln reads",
                     "use .glb, .gltf, .fbx, .obj, or .stl", path.generic_string()};
    }
    Result<Model> model = suffix == ".glb" || suffix == ".gltf" ? load_gltf(path, with_images)
                          : suffix == ".stl"                    ? load_stl(path)
                                             : load_fbx_or_obj(path, with_images);
    if (model.ok() && model.value().parts.empty()) {
        return Error{"this mesh file has no visible triangles", "export it again",
                     path.generic_string()};
    }
    return model;
}

Result<Model> load_ready_model(const fs::path& root, const std::string& path,
                               const DiskCache& cache) {
    // Others can need more files than one, or have little that takes long.
    const bool keeps = path.ends_with(".glb");
    const std::optional<DiskCache::Key> key = keeps ? geometry_key(root / path) : std::nullopt;
    if (key) {
        if (const std::optional<std::string> file = cache.load(*key)) {
            if (const std::optional<GeometryParts> ready = unpack_geometry(*file)) {
                Result<Model> model = load_gltf(root / path, true, &*ready);
                const bool fits = model.ok() && !ready->empty() && !model.value().parts.empty() &&
                                  model.value().parts[0].geometry == ready->front();
                if (fits) return model;
            }
        }
    }
    Result<Model> loaded = load_project_model(root, path);
    if (!loaded.ok()) return loaded;
    GeometryParts parts;
    size_t indices = 0;
    for (Model::Part& part : loaded.value().parts) {
        Geometry geometry = *part.geometry;
        if (keeps) {
            add_levels(geometry);
        } else {
            add_levels(geometry, cache);
        }
        indices += geometry.indices.size();
        part.geometry = std::make_shared<Geometry>(std::move(geometry));
        parts.push_back(part.geometry);
    }
    if (key && indices >= kWorthKeeping) cache.store(*key, pack_geometry(parts));
    return loaded;
}

}  // namespace kiln
