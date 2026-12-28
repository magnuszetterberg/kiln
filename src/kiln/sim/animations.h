#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kiln/assets/animation.h"
#include "kiln/assets/model.h"
#include "kiln/core/result.h"
#include "kiln/scene/world.h"

namespace kiln {

// Moves the bones and blend shapes of entities that have an animator, and what is attached to
// bones.
class Animations {
public:
    // Files are relative to the root.
    Animations(World& world, std::filesystem::path root);

    struct Event {
        Entity entity;
        std::string name;    // empty when an animation reached its end
        std::string source;  // the animation
    };
    // Moves on by a time in seconds, and returns the events that were passed.
    std::vector<Event> update(float dt, Errors& errors);

    // Starts the entity's animation again from the beginning, even if it is already playing.
    void restart(Entity entity);
    // Seconds since the animation started, or since it last repeated.
    float time(Entity entity) const;
    // Where a bone is in the world after the last update. Nothing without this bone.
    std::optional<glm::vec3> bone_position(Entity entity, const std::string& bone) const;
    // Names of the entity's bones.
    std::vector<std::string> bones(Entity entity) const;

private:
    // An animation, matched to a skeleton.
    struct Clip {
        std::shared_ptr<const Animation> animation;
        std::vector<int> bones;
    };
    struct Playing {
        std::string mesh;  // and its rig
        std::string source;
        std::shared_ptr<const Skeleton> skeleton;
        float phase = 0.0f;  // from 0 to 1
        bool ended = false;
        std::vector<BonePose> pose;
        NumbersByName rest;  // the blend shapes of the mesh, with their weights in the file
        NumbersByName shapes;
        // What the pose was when the animation changed, and how much of the change is done.
        std::vector<BonePose> before;
        NumbersByName shapes_before;
        float changed = 1.0f;
        std::vector<glm::mat4> bones;  // in the space of the mesh
    };

    // A mesh file without its triangles.
    struct Movable {
        std::shared_ptr<const Skeleton> skeleton;
        std::vector<std::shared_ptr<const Animation>> animations;
        NumbersByName shapes;
    };

    std::shared_ptr<const Movable> model(const Mesh& mesh, Errors& errors);
    const Clip* clip(const Mesh& mesh, const std::string& source, const Skeleton& skeleton,
                     const NumbersByName& shapes, Errors& errors);
    void advance(Entity entity, const Animator& animator, const Mesh& mesh, Playing& playing,
                 float dt, std::vector<Event>& events, Errors& errors);
    void show(Entity entity, Playing& playing);
    void move_attachments();

    World& world_;
    std::filesystem::path root_;
    std::map<std::string, std::shared_ptr<const Movable>> models_;  // by mesh and rig
    std::map<std::string, Clip> clips_;                             // by mesh, rig, and source
    std::map<uint64_t, Playing> playing_;
};

}  // namespace kiln
