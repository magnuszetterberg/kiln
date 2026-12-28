#include "kiln/sim/animations.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "kiln/core/text.h"

namespace kiln {
namespace {

// The phase before the first moment, so that events at time 0 come after it.
constexpr float kNotStarted = -1.0f;

uint64_t key_of(Entity entity) {
    return uint64_t{entity.index} << 32 | entity.generation;
}

std::vector<BonePose> mix_poses(const std::vector<BonePose>& a, const std::vector<BonePose>& b,
                                float amount) {
    std::vector<BonePose> mixed = a;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        mixed[i].position = glm::mix(a[i].position, b[i].position, amount);
        mixed[i].rotation = glm::slerp(a[i].rotation, b[i].rotation, amount);
        mixed[i].scale = glm::mix(a[i].scale, b[i].scale, amount);
    }
    return mixed;
}

// Both have the same names.
NumbersByName mix_shapes(const NumbersByName& a, const NumbersByName& b, float amount) {
    NumbersByName mixed = a;
    for (auto& [name, weight] : mixed) {
        const auto other = b.find(name);
        if (other != b.end()) weight = glm::mix(weight, other->second, amount);
    }
    return mixed;
}

std::string name_of(const Mesh& mesh) {
    return mesh.source + "|" + mesh.rig;
}

}  // namespace

Animations::Animations(World& world, std::filesystem::path root)
    : world_(world), root_(std::move(root)) {}

// Null if nothing in the mesh can move or it cannot be loaded.
std::shared_ptr<const Animations::Movable> Animations::model(const Mesh& mesh, Errors& errors) {
    const auto [entry, added] = models_.try_emplace(name_of(mesh));
    if (!added) return entry->second;
    auto loaded = std::make_shared<Movable>();
    if (!is_builtin_mesh(mesh.source)) {
        Result<Model> model = load_model(root_ / mesh.source, false);
        if (!model.ok()) {
            errors.push_back(model.error());
            return nullptr;
        }
        *loaded = {model.value().skeleton, model.value().animations, model.value().shapes()};
    }
    if (!mesh.rig.empty()) {
        const size_t before = errors.size();
        const Rig rig = load_rig(root_ / mesh.rig, errors);
        if (errors.size() > before) return nullptr;
        // Only the renderer needs the weights.
        loaded->skeleton = std::make_shared<Skeleton>(rig.skeleton);
    }
    // Shapes alone can be animated too.
    if (loaded->skeleton == nullptr && !loaded->shapes.empty()) {
        loaded->skeleton = std::make_shared<Skeleton>();
    }
    if (loaded->skeleton == nullptr) {
        errors.push_back({"the mesh \"" + mesh.source + "\" has no skeleton to animate",
                          "give the mesh component a rig, or use a mesh file with a skeleton"});
        return nullptr;
    }
    entry->second = std::move(loaded);
    return entry->second;
}

// Null if it cannot be played. Problems are only reported the first time.
const Animations::Clip* Animations::clip(const Mesh& mesh, const std::string& source,
                                         const Skeleton& skeleton, const NumbersByName& shapes,
                                         Errors& errors) {
    if (source.empty()) return nullptr;
    const auto [entry, added] = clips_.try_emplace(name_of(mesh) + "|" + source);
    Clip& clip = entry->second;
    if (!added) return clip.animation != nullptr ? &clip : nullptr;

    const size_t hash = source.find('#');
    if (hash == std::string::npos) {
        const size_t before = errors.size();
        auto animation = std::make_shared<Animation>(load_animation(root_ / source, errors));
        if (errors.size() > before) return nullptr;
        clip.animation = std::move(animation);
    } else {
        // An animation inside a mesh file, by default that of the entity itself.
        Mesh owner = mesh;
        if (hash > 0) {
            owner = {};
            owner.source = source.substr(0, hash);
        }
        const std::shared_ptr<const Movable> from = model(owner, errors);
        if (from == nullptr) return nullptr;
        const std::string name = source.substr(hash + 1);
        std::vector<std::string> names;
        for (const auto& animation : from->animations) {
            if (animation->name == name) clip.animation = animation;
            names.push_back(animation->name);
        }
        if (clip.animation == nullptr) {
            errors.push_back({"\"" + owner.source + "\" has no animation \"" + name + "\"",
                              suggest(name, names)});
            return nullptr;
        }
    }
    clip.bones = bones_of_tracks(*clip.animation, skeleton);
    for (size_t i = 0; i < clip.bones.size(); ++i) {
        // Animations made for a similar skeleton may have a few more bones.
        if (clip.bones[i] >= 0 || !clip.animation->relative) continue;
        const std::string& bone = clip.animation->tracks[i].bone;
        errors.push_back({"the animation moves the bone \"" + bone + "\", which the mesh lacks",
                          suggest(bone, skeleton.names()), source});
    }
    for (const auto& [shape, keys] : clip.animation->shapes) {
        if (shapes.contains(shape) || !clip.animation->relative) continue;
        std::vector<std::string> names;
        for (const auto& [name, rest] : shapes) names.push_back(name);
        errors.push_back(
            {"the animation has the blend shape \"" + shape + "\", which the mesh lacks",
             suggest(shape, names), source});
    }
    return &clip;
}

void Animations::advance(Entity entity, const Animator& animator, const Mesh& mesh,
                         Playing& playing, float dt, std::vector<Event>& events, Errors& errors) {
    if (playing.source != animator.animation) {
        // A mesh with shapes only has a pose without bones.
        const bool is_new = playing.pose.empty() && playing.shapes.empty();
        playing.before = std::exchange(playing.pose, {});
        playing.shapes_before = std::exchange(playing.shapes, {});
        playing.changed = is_new || animator.fade <= 0.0f ? 1.0f : 0.0f;
        playing.source = animator.animation;
        playing.phase = kNotStarted;
        playing.ended = false;
    }
    const Clip* first = clip(mesh, animator.animation, *playing.skeleton, playing.rest, errors);
    const Clip* second =
        clip(mesh, animator.blend_animation, *playing.skeleton, playing.rest, errors);
    if (first == nullptr) {
        playing.pose.clear();
        for (const Skeleton::Bone& bone : playing.skeleton->bones)
            playing.pose.push_back(bone.rest);
        playing.shapes = playing.rest;
    } else {
        const Animation& animation = *first->animation;
        const float blend = second != nullptr ? animator.blend : 0.0f;
        // Both animations go through their steps together, so that feet stay on the ground.
        const float length = second != nullptr
                                 ? glm::mix(animation.length, second->animation->length, blend)
                                 : animation.length;
        const bool loop = animation.loop && !animator.once;
        const float from = playing.phase;
        float to = std::max(from, 0.0f) + dt * animator.speed / length;
        if (playing.ended) to = from;
        // Adding up many small steps is not exact, and events belong to the tick that shows them.
        constexpr float kTolerance = 1e-4f;
        const auto pass = [&](float after, float until) {
            for (const auto& [time, name] : animation.events) {
                const float at = time / animation.length;
                if (at > after + kTolerance && at <= until + kTolerance) {
                    events.push_back({entity, name, animator.animation});
                }
            }
        };
        if (to < 1.0f - kTolerance) {
            pass(from, to);
        } else if (loop) {
            pass(from, 1.0f);
            to = std::max(to - std::floor(to + kTolerance), 0.0f);
            pass(kNotStarted, to);
        } else if (!playing.ended) {
            pass(from, 1.0f);
            to = 1.0f;
            playing.ended = true;
            events.push_back({entity, "", animator.animation});
        }
        playing.phase = to;
        playing.pose =
            sample(animation, *playing.skeleton, first->bones, playing.phase * animation.length);
        playing.shapes = sample_shapes(animation, playing.rest, playing.phase * animation.length);
        if (blend > 0.0f) {
            playing.pose = mix_poses(playing.pose,
                                     sample(*second->animation, *playing.skeleton, second->bones,
                                            playing.phase * second->animation->length),
                                     blend);
            playing.shapes = mix_shapes(playing.shapes,
                                        sample_shapes(*second->animation, playing.rest,
                                                      playing.phase * second->animation->length),
                                        blend);
        }
    }
    if (playing.changed < 1.0f) {
        playing.changed = std::min(playing.changed + dt / animator.fade, 1.0f);
        const float t = playing.changed;
        const float amount = t * t * (3.0f - 2.0f * t);
        // The next frame starts from here again, so the pose before the change is kept.
        const std::vector<BonePose> target = playing.pose;
        playing.pose = mix_poses(playing.before, target, amount);
        playing.shapes = mix_shapes(playing.shapes_before, playing.shapes, amount);
    }
}

void Animations::show(Entity entity, Playing& playing) {
    const Skeleton& skeleton = *playing.skeleton;
    playing.bones.resize(skeleton.bones.size());
    for (size_t i = 0; i < skeleton.bones.size(); ++i) {
        const int parent = skeleton.bones[i].parent;
        const glm::mat4 local = playing.pose[i].matrix();
        playing.bones[i] = parent < 0 ? local : playing.bones[static_cast<size_t>(parent)] * local;
    }
    auto pose = std::make_shared<std::vector<glm::mat4>>();
    for (const Skeleton::Bind& bind : skeleton.binds) {
        pose->push_back(playing.bones[bind.bone] * bind.inverse);
    }
    world_.set_pose(entity, std::move(pose));
    if (playing.shapes.empty()) return;
    world_.set_shapes(entity, std::make_shared<NumbersByName>(playing.shapes));
}

void Animations::move_attachments() {
    for (const Entity entity : world_.with<BoneAttachment>()) {
        const auto playing = playing_.find(key_of(world_.parent(entity)));
        if (playing == playing_.end()) continue;
        const int bone = playing->second.skeleton->find(world_.get<BoneAttachment>(entity)->bone);
        if (bone < 0) continue;
        const glm::mat4& matrix = playing->second.bones[static_cast<size_t>(bone)];
        glm::mat3 axes(matrix);
        for (int i = 0; i < 3; ++i) axes[i] = glm::normalize(axes[i]);
        Transform& transform = world_.add<Transform>(entity);
        transform.position = glm::vec3(matrix[3]);
        transform.rotation = to_degrees(glm::quat_cast(axes));
    }
}

std::vector<Animations::Event> Animations::update(float dt, Errors& errors) {
    std::vector<Event> events;
    for (auto it = playing_.begin(); it != playing_.end();) {
        const Entity entity{static_cast<uint32_t>(it->first >> 32),
                            static_cast<uint32_t>(it->first)};
        const bool gone = world_.get<Animator>(entity) == nullptr;
        if (gone) {
            world_.set_pose(entity, nullptr);
            world_.set_shapes(entity, nullptr);
        }
        it = gone ? playing_.erase(it) : std::next(it);
    }
    for (const Entity entity : world_.with<Animator>()) {
        const Mesh* mesh = world_.get<Mesh>(entity);
        if (mesh == nullptr) continue;
        const std::shared_ptr<const Movable> loaded = model(*mesh, errors);
        if (loaded == nullptr) continue;
        Playing& playing = playing_[key_of(entity)];
        if (playing.mesh != name_of(*mesh)) {
            playing = {};
            playing.mesh = name_of(*mesh);
            playing.skeleton = loaded->skeleton;
            playing.rest = loaded->shapes;
            world_.set_shapes(entity, nullptr);
        }
        advance(entity, *world_.get<Animator>(entity), *mesh, playing, dt, events, errors);
        show(entity, playing);
    }
    move_attachments();
    return events;
}

void Animations::restart(Entity entity) {
    const auto playing = playing_.find(key_of(entity));
    // No animation has this name, so the next update sees a change.
    if (playing != playing_.end()) playing->second.source = "\n";
}

float Animations::time(Entity entity) const {
    const auto playing = playing_.find(key_of(entity));
    const Mesh* mesh = world_.get<Mesh>(entity);
    if (playing == playing_.end() || mesh == nullptr) return 0.0f;
    const auto clip = clips_.find(name_of(*mesh) + "|" + playing->second.source);
    if (clip == clips_.end() || clip->second.animation == nullptr) return 0.0f;
    return std::max(playing->second.phase, 0.0f) * clip->second.animation->length;
}

std::optional<glm::vec3> Animations::bone_position(Entity entity, const std::string& bone) const {
    const auto playing = playing_.find(key_of(entity));
    if (playing == playing_.end()) return std::nullopt;
    const int index = playing->second.skeleton->find(bone);
    if (index < 0) return std::nullopt;
    return glm::vec3(world_.world_matrix(entity) *
                     playing->second.bones[static_cast<size_t>(index)][3]);
}

std::vector<std::string> Animations::bones(Entity entity) const {
    const auto playing = playing_.find(key_of(entity));
    return playing != playing_.end() ? playing->second.skeleton->names()
                                     : std::vector<std::string>();
}

}  // namespace kiln
