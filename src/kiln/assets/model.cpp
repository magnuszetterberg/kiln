#include "kiln/assets/model.h"

#include <cgltf.h>
#include <ufbx.h>

#include <algorithm>
#include <cstdlib>
#include <glm/gtc/type_ptr.hpp>
#include <map>
#include <optional>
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

// Gives every triangle its own vertices, with a normal that points straight out.
void make_flat_normals(Geometry& geometry) {
    Geometry flat;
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
    }
    geometry = std::move(flat);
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

// Returns what is wrong, or nothing.
std::string read_primitive(const cgltf_primitive& primitive, Geometry& geometry) {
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
    if (normal.empty()) make_flat_normals(geometry);
    // Tangents in the file are ignored. Not every tool agrees on which side is up in the image, and
    // the wrong side turns bumps into dents.
    make_tangents(geometry);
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

Result<Model> load_gltf(const fs::path& path) {
    const std::string name = path.generic_string();
    const auto fail = [&](const std::string& problem, const std::string& hint) {
        return Error{"cannot load this mesh file: " + problem, hint, name};
    };
    const std::string again = "export it again";
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    const cgltf_options options{};
    cgltf_data* parsed = nullptr;
    cgltf_result result = cgltf_parse(&options, file.value().data(), file.value().size(), &parsed);
    if (result != cgltf_result_success) return fail(gltf_problem(result), again);
    const std::unique_ptr<cgltf_data, GltfDeleter> data(parsed);

    const std::vector<std::string> known = {"KHR_mesh_quantization",
                                            "KHR_materials_emissive_strength"};
    for (size_t i = 0; i < data->extensions_required_count; ++i) {
        const std::string extension = data->extensions_required[i];
        if (std::find(known.begin(), known.end(), extension) == known.end()) {
            return fail("it needs the extension " + extension + ", which Kiln does not support",
                        "export it without that extension, for example without compression");
        }
    }
    result = cgltf_load_buffers(&options, data.get(), path.string().c_str());
    if (result != cgltf_result_success) return fail(gltf_problem(result), again);
    result = cgltf_validate(data.get());
    if (result != cgltf_result_success) return fail(gltf_problem(result), again);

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
            if (view->texture == nullptr || view->texture->image == nullptr) continue;
            const cgltf_image& image = *view->texture->image;
            images.load(&image, slot, material, [&] { return read_image(image, path); });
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
        for (size_t i = 0; i < data->nodes_count; ++i) nodes.push_back(&data->nodes[i]);
    }
    for (const cgltf_node* node : nodes) {
        if (node->mesh == nullptr) continue;
        glm::mat4 matrix;
        cgltf_node_transform_world(node, glm::value_ptr(matrix));
        for (size_t i = 0; i < node->mesh->primitives_count; ++i) {
            const cgltf_primitive& primitive = node->mesh->primitives[i];
            if (primitive.type != cgltf_primitive_type_triangles &&
                primitive.type != cgltf_primitive_type_triangle_strip &&
                primitive.type != cgltf_primitive_type_triangle_fan) {
                continue;
            }
            Geometry geometry;
            if (const std::string problem = read_primitive(primitive, geometry); !problem.empty()) {
                return fail(problem, again);
            }
            if (geometry.indices.empty()) continue;
            transform(geometry, matrix);
            const uint32_t material =
                primitive.material != nullptr
                    ? static_cast<uint32_t>(cgltf_material_index(data.get(), primitive.material))
                    : no_material;
            model.parts.push_back({std::make_shared<Geometry>(std::move(geometry)), material});
        }
    }
    return model;
}

struct UfbxDeleter {
    void operator()(ufbx_scene* scene) const { ufbx_free_scene(scene); }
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

Geometry read_part(const ufbx_mesh& mesh, const ufbx_mesh_part& part) {
    Geometry geometry;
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
        }
    }
    merge_vertices(geometry);
    make_tangents(geometry);
    return geometry;
}

Result<Model> load_fbx_or_obj(const fs::path& path) {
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
            if (texture == nullptr || !map->texture_enabled) continue;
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
    for (const ufbx_node* node : scene->nodes) {
        if (node->mesh == nullptr || !node->visible) continue;
        glm::mat4 matrix(1.0f);
        for (int column = 0; column < 4; ++column) {
            matrix[column] =
                glm::vec4(to_glm(node->geometry_to_world.cols[column]), column == 3 ? 1.0f : 0.0f);
        }
        for (const ufbx_mesh_part& part : node->mesh->material_parts) {
            if (part.num_triangles == 0) continue;
            Geometry geometry = read_part(*node->mesh, part);
            if (geometry.vertices.empty()) continue;
            transform(geometry, matrix);
            const uint32_t material = part.index < node->materials.count
                                          ? node->materials[part.index]->typed_id
                                          : no_material;
            model.parts.push_back({std::make_shared<Geometry>(std::move(geometry)), material});
        }
    }
    return model;
}

}  // namespace

TextureUse texture_use(TexturedMaterial::Slot slot, Transparency transparency) {
    if (slot == TexturedMaterial::kBaseColor && transparency != Transparency::kNone) {
        return transparency == Transparency::kCutout ? TextureUse::kCutout
                                                     : TextureUse::kColorAlpha;
    }
    if (slot == TexturedMaterial::kNormal) return TextureUse::kNormal;
    return slot == TexturedMaterial::kMetallicRoughness ? TextureUse::kData : TextureUse::kColor;
}

const std::vector<std::string>& model_suffixes() {
    static const std::vector<std::string> suffixes = {".glb", ".gltf", ".fbx", ".obj"};
    return suffixes;
}

bool is_model_file(const fs::path& path) {
    const std::vector<std::string>& known = model_suffixes();
    return std::find(known.begin(), known.end(), path.extension().string()) != known.end();
}

Result<Model> load_model(const fs::path& path) {
    const std::string suffix = path.extension().string();
    if (!is_model_file(path)) {
        return Error{"\"" + suffix + "\" is not a mesh format Kiln reads",
                     "use .glb, .gltf, .fbx, or .obj", path.generic_string()};
    }
    Result<Model> model =
        suffix == ".glb" || suffix == ".gltf" ? load_gltf(path) : load_fbx_or_obj(path);
    if (model.ok() && model.value().parts.empty()) {
        return Error{"this mesh file has no visible triangles", "export it again",
                     path.generic_string()};
    }
    return model;
}

}  // namespace kiln
