#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

inline constexpr const char* kShaderSuffix = ".glsl";

// A shader file of a game. It has one or more of these functions, which are put into the shaders of
// Kiln that draw the same things:
//
//   void surface(inout Surface surface, Place at)
//   void vertex(inout vec3 position, inout vec3 normal, Place at)
//   vec3 picture(vec2 uv)
//
// See custom_tools.glsl for what they can use.
class CustomShader {
public:
    enum class Stage {
        kVertex,
        kSolid,
        kCutout,
        kRichSolid,  // for scenes with a finish, see finish.glsl
        kRichCutout,
        kSeeThrough,
        kShadowVertex,
        kShadowCutoutVertex,
        kShadowCutout,
        kPicture,
        kCount
    };
    struct Parameter {
        std::string name;
        float value = 0.0f;  // unless a material sets another
    };
    // What a function can follow without any change in the scene. True if that is not certain.
    struct Follows {
        bool time = false;
        bool sun = false;
        bool camera = false;
    };
    static constexpr size_t kMaxParameters = 16;
    using Values = std::array<float, kMaxParameters>;

    // Name is how errors call the file.
    static Result<std::shared_ptr<const CustomShader>> load(const std::filesystem::path& file,
                                                            const std::string& name);

    // The one that grows the blades of the grass component, see grass.glsl. It only fits its
    // meshes.
    static const std::shared_ptr<const CustomShader>& grass();
    bool is_grass() const { return is_grass_; }

    bool has_surface() const { return has_surface_; }
    bool has_vertex() const { return has_vertex_; }
    bool has_picture() const { return has_picture_; }
    const Follows& vertex_follows() const { return vertex_follows_; }
    const Follows& surface_follows() const { return surface_follows_; }
    const std::vector<Parameter>& parameters() const { return parameters_; }
    // The defaults, changed by those of the given names that exist.
    Values values(const std::map<std::string, float>& changes) const;

    // SPIR-V. Compiled when it is asked for the first time, which takes a moment. Empty if a stage
    // does not compile, although load() has tried the function that it needs.
    const std::vector<uint32_t>& code(Stage stage) const;

private:
    CustomShader() = default;
    static Result<std::shared_ptr<const CustomShader>> read(const std::string& text,
                                                            const std::string& name, bool is_grass);
    Result<std::vector<uint32_t>> compile(Stage stage) const;

    std::string name_;
    std::string source_;
    bool is_grass_ = false;
    bool has_surface_ = false;
    bool has_vertex_ = false;
    bool has_picture_ = false;
    Follows vertex_follows_;
    Follows surface_follows_;
    std::vector<Parameter> parameters_;
    mutable std::array<std::unique_ptr<std::vector<uint32_t>>, static_cast<size_t>(Stage::kCount)>
        code_;
};

}  // namespace kiln
