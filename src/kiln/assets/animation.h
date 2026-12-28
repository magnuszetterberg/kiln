#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/extension.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

// Place, rotation, and size of a bone relative to its parent.
struct BonePose {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    glm::mat4 matrix() const;
};

// The closest one to a matrix, which can also lean.
BonePose to_pose(const glm::mat4& matrix);
// The same for extensions.
kiln_transform to_transform(const BonePose& pose);
BonePose to_pose(const kiln_transform& place);

struct Skeleton {
    struct Bone {
        std::string name;
        int parent = -1;  // comes before its children
        BonePose rest;
    };
    // What vertices are attached to: a bone, and the matrix from the mesh to that bone at rest.
    struct Bind {
        uint32_t bone = 0;
        glm::mat4 inverse{1.0f};
    };
    std::vector<Bone> bones;
    std::vector<Bind> binds;

    // -1 if there is none.
    int find(const std::string& name) const;
    std::vector<std::string> names() const;
};

struct Animation {
    template <typename T>
    using Keys = std::vector<std::pair<float, T>>;  // by time in seconds

    struct Track {
        std::string bone;
        Keys<glm::vec3> positions;
        Keys<glm::quat> rotations;
        Keys<glm::vec3> scales;
    };
    std::string name;
    float length = 1.0f;
    bool loop = true;
    // Whether the keys are added to the pose at rest, instead of replacing it.
    bool relative = false;
    std::vector<Track> tracks;
    std::map<std::string, Keys<float>> shapes;  // weights of blend shapes, by their names
    Keys<std::string> events;
};

// Which bone each track moves, or -1.
std::vector<int> bones_of_tracks(const Animation& animation, const Skeleton& skeleton);

// The pose at a time. Bones without a track stay at rest.
std::vector<BonePose> sample(const Animation& animation, const Skeleton& skeleton,
                             const std::vector<int>& bones, float time);

// Which blend shape each one in the animation is, or -1. The names must be sorted.
std::vector<int> places_of_shapes(const Animation& animation,
                                  const std::vector<std::string>& names);
// The weights at a time. Blend shapes that the animation does not change keep those at rest.
std::vector<float> sample_shapes(const Animation& animation, const std::vector<int>& places,
                                 const std::vector<float>& rest, float time);

// A skeleton written as text, for a mesh that has none.
struct Rig {
    // Vertices follow the bones whose line is nearest, measured in units of its radius.
    struct Line {
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        float radius = 0.1f;
    };
    Skeleton skeleton;
    std::vector<Line> lines;  // one for each bone
};

inline constexpr const char* kRigSuffix = ".rig.json";
inline constexpr const char* kAnimationSuffix = ".animation.json";

Rig load_rig(const std::filesystem::path& path, Errors& errors);
Animation load_animation(const std::filesystem::path& path, Errors& errors);

// For the schema.
const StructType& rig_bone_type();
const StructType& animation_type();
const StructType& bone_change_type();

}  // namespace kiln
