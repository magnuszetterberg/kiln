#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kiln/assets/animation.h"
#include "kiln/assets/model.h"
#include "kiln/core/result.h"
#include "kiln/scene/running_extensions.h"
#include "kiln/scene/world.h"

namespace kiln {

// Moves the bones and blend shapes of entities that have an animator, and what is attached to
// bones.
class Animations : public Poses {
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

    // Shows what extensions have written since the last call.
    void apply_written();
    const kiln_model* model(Entity entity) override;
    void read(Entity entity, kiln_transform* bones, float* shapes) override;
    void write(Entity entity, const kiln_transform* bones, const float* shapes) override;
    Result<kiln_clip> clip(Entity entity, const std::string& animation) override;
    bool playing(Entity entity, kiln_playing& playing) override;
    void read_at(Entity entity, const std::string& animation, double seconds, kiln_transform* bones,
                 float* shapes) override;
    Result<std::vector<MeshSurface>> surfaces(Entity entity) override;

    // Starts the entity's animation again from the beginning, even if it is already playing.
    void restart(Entity entity);
    // How far into the animation it is, in seconds.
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
        std::vector<int> shapes;
    };
    // A mesh file without its triangles.
    struct Movable {
        std::shared_ptr<const Skeleton> skeleton;  // null if nothing can move
        std::vector<std::shared_ptr<const Animation>> animations;
        std::shared_ptr<const std::vector<std::string>> shape_names;  // sorted
        std::vector<float> shape_rest;                                // the weights in the file
        // The same for extensions. The model points to the lists, and to names of the others.
        std::vector<kiln_bone> bone_list;
        std::vector<kiln_shape> shape_list;
        std::vector<std::string> part_names;
        std::vector<std::vector<uint32_t>> part_shapes;
        std::vector<kiln_part> part_list;
        kiln_model model{};
    };
    struct Playing {
        std::string mesh;  // and its rig
        std::string source;
        float from = 0.0f;  // the part of the animation
        float to = 0.0f;
        std::shared_ptr<const Skeleton> skeleton;
        float phase = 0.0f;  // from 0 to 1
        bool ended = false;
        std::vector<BonePose> pose;
        // The blend shapes of the mesh, and their weights in the file and now.
        std::shared_ptr<const std::vector<std::string>> shape_names;
        std::vector<float> shape_rest;
        std::vector<float> shapes;
        // What the pose was when the animation changed, and how much of the change is done.
        std::vector<BonePose> before;
        std::vector<float> shapes_before;
        float changed = 1.0f;
        std::vector<glm::mat4> bones;  // in the space of the mesh
        // What extensions have made of it in this tick. Empty if they have not. The next tick goes
        // on from the pose above, so that it never has their changes.
        std::vector<BonePose> written_pose;
        std::vector<float> written_shapes;
        bool is_written = false;  // and not shown yet
        // An extension moves it, so it stays here without an animator.
        bool by_extension = false;
    };

    static void describe(const Model& model, uint64_t id, Movable& made);
    // The file of a mesh, without what a rig adds. Empty for a landscape.
    Result<Model> read_file(const Mesh& mesh) const;
    std::shared_ptr<const Movable> load(const Mesh& mesh);
    std::shared_ptr<const Movable> movable(const Mesh& mesh, Errors& errors);
    // Null if it cannot move.
    const Movable* movable(Entity entity);
    Playing& start_playing(Entity entity, const Mesh& mesh, const Movable& with);
    std::vector<BonePose> pose_of(const Movable& movable, const Playing* playing) const;
    std::vector<float> shapes_of(const Movable& movable, const Mesh& mesh,
                                 const Playing* playing) const;
    const Clip* clip(const Mesh& mesh, const std::string& source, const Skeleton& skeleton,
                     const std::vector<std::string>& shapes, Errors& errors);
    void advance(Entity entity, const Animator& animator, const Mesh& mesh, Playing& playing,
                 float dt, std::vector<Event>& events, Errors& errors);
    void show(Entity entity, Playing& playing, const std::vector<BonePose>& pose);
    void move_attachments();

    World& world_;
    std::filesystem::path root_;
    std::map<std::string, std::shared_ptr<const Movable>> models_;  // by mesh and rig
    std::map<std::string, Clip> clips_;                             // by mesh, rig, and source
    std::map<uint64_t, Playing> playing_;
    std::set<std::string> reported_;  // meshes that cannot move, but have an animator
    Errors problems_;                 // with files, since the last update
};

}  // namespace kiln
