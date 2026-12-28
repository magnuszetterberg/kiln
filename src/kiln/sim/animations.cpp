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

// Where a part of an animation begins, and how long it is.
std::pair<float, float> part_of(const Animation& animation, float from, float to) {
    const float end = to > 0.0f ? std::min(to, animation.length) : animation.length;
    // A part without any length is a single pose.
    return {std::min(from, end), std::max(end - from, 1e-3f)};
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

std::vector<float> mix_shapes(const std::vector<float>& a, const std::vector<float>& b,
                              float amount) {
    std::vector<float> mixed = a;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        mixed[i] = glm::mix(a[i], b[i], amount);
    }
    return mixed;
}

// The one bone that everything in some geometry follows, or -1.
int only_bone(const Geometry& geometry, const Skeleton& skeleton) {
    int found = -1;
    for (const VertexSkin& skin : geometry.skin) {
        for (int i = 0; i < 4; ++i) {
            if (skin.weights[i] <= 0.0f) continue;
            const int bone = static_cast<int>(skeleton.binds[skin.binds[i]].bone);
            if (found >= 0 && found != bone) return -1;
            found = bone;
        }
    }
    return found;
}

std::string name_of(const Mesh& mesh) {
    return mesh.source + "|" + mesh.rig;
}

}  // namespace

Animations::Animations(World& world, std::filesystem::path root)
    : world_(world), root_(std::move(root)) {}

// Fills in what extensions see of a model.
void Animations::describe(const Model& model, uint64_t id, Movable& made) {
    for (const Skeleton::Bone& bone : made.skeleton->bones) {
        made.bone_list.push_back({bone.name.c_str(), bone.parent, to_transform(bone.rest)});
    }
    std::map<std::string, uint32_t> places;
    for (const std::string& name : *made.shape_names) {
        const size_t place = made.shape_list.size();
        places.emplace(name, static_cast<uint32_t>(place));
        made.shape_list.push_back({name.c_str(), made.shape_rest[place]});
    }
    made.part_names = model.objects;
    made.part_shapes.resize(model.objects.size());
    for (uint32_t object = 0; object < model.objects.size(); ++object) {
        kiln_part part{};
        glm::vec3 low(INFINITY);
        glm::vec3 high(-INFINITY);
        std::set<uint32_t> shapes;
        std::set<int> bones;
        for (const Model::Part& one : model.parts) {
            if (one.object != object) continue;
            for (const Vertex& vertex : one.geometry->vertices) {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
            for (const std::string& name : one.geometry->shapes.names) shapes.insert(places[name]);
            bones.insert(only_bone(*one.geometry, *made.skeleton));
        }
        // Nothing of it can be seen.
        if (low.x > high.x) continue;
        std::vector<uint32_t>& list = made.part_shapes[object];
        list.assign(shapes.begin(), shapes.end());
        part.name = made.part_names[object].c_str();
        for (int i = 0; i < 3; ++i) {
            part.low[i] = low[i];
            part.high[i] = high[i];
        }
        part.bone = bones.size() == 1 ? *bones.begin() : -1;
        part.shapes = list.data();
        part.shape_count = static_cast<uint32_t>(list.size());
        made.part_list.push_back(part);
    }
    made.model = {id,
                  made.bone_list.data(),
                  static_cast<uint32_t>(made.bone_list.size()),
                  made.shape_list.data(),
                  static_cast<uint32_t>(made.shape_list.size()),
                  made.part_list.data(),
                  static_cast<uint32_t>(made.part_list.size())};
}

Result<Model> Animations::read_file(const Mesh& mesh) const {
    Model model;
    if (mesh.source.ends_with(kTerrainSuffix)) return model;
    if (!is_builtin_mesh(mesh.source)) return load_model(root_ / mesh.source, false);
    model.parts.push_back({std::make_shared<Geometry>(make_builtin_mesh(mesh.source)), 0, 0});
    model.objects.push_back(mesh.source);
    return model;
}

// Null if it cannot be loaded, which is only reported the first time.
std::shared_ptr<const Animations::Movable> Animations::load(const Mesh& mesh) {
    const auto [entry, added] = models_.try_emplace(name_of(mesh));
    if (!added) return entry->second;
    auto loaded = std::make_shared<Movable>();
    Result<Model> file = read_file(mesh);
    if (!file.ok()) {
        problems_.push_back(file.error());
        return nullptr;
    }
    Model model = std::move(file.value());
    if (!mesh.rig.empty()) {
        const size_t before = problems_.size();
        const Rig rig = load_rig(root_ / mesh.rig, problems_);
        if (problems_.size() > before) return nullptr;
        // Only the renderer needs the weights.
        for (Model::Part& part : model.parts) {
            Geometry geometry = *part.geometry;
            geometry.skin.clear();
            part.geometry = std::make_shared<Geometry>(std::move(geometry));
        }
        model.skeleton = std::make_shared<Skeleton>(rig.skeleton);
    }
    loaded->skeleton = model.skeleton;
    loaded->animations = std::move(model.animations);
    std::vector<std::string> shape_names;
    for (const auto& [name, rest] : model.shapes()) {
        shape_names.push_back(name);
        loaded->shape_rest.push_back(rest);
    }
    loaded->shape_names = std::make_shared<std::vector<std::string>>(std::move(shape_names));
    // Shapes alone can be moved too.
    if (loaded->skeleton == nullptr && !loaded->shape_rest.empty()) {
        loaded->skeleton = std::make_shared<Skeleton>();
    }
    if (loaded->skeleton != nullptr) describe(model, models_.size(), *loaded);
    entry->second = std::move(loaded);
    return entry->second;
}

// Null if it cannot be animated.
std::shared_ptr<const Animations::Movable> Animations::movable(const Mesh& mesh, Errors& errors) {
    std::shared_ptr<const Movable> loaded = load(mesh);
    if (loaded == nullptr || loaded->skeleton != nullptr) return loaded;
    if (reported_.insert(name_of(mesh)).second) {
        errors.push_back({"the mesh \"" + mesh.source + "\" has no skeleton to animate",
                          "give the mesh component a rig, or use a mesh file with a skeleton"});
    }
    return nullptr;
}

// Null if it cannot be played. Problems are only reported the first time.
const Animations::Clip* Animations::clip(const Mesh& mesh, const std::string& source,
                                         const Skeleton& skeleton,
                                         const std::vector<std::string>& shapes, Errors& errors) {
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
        const std::shared_ptr<const Movable> from = movable(owner, errors);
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
    clip.shapes = places_of_shapes(*clip.animation, shapes);
    size_t place = 0;
    for (const auto& [shape, keys] : clip.animation->shapes) {
        if (clip.shapes[place++] >= 0 || !clip.animation->relative) continue;
        errors.push_back(
            {"the animation has the blend shape \"" + shape + "\", which the mesh lacks",
             suggest(shape, shapes), source});
    }
    return &clip;
}

void Animations::advance(Entity entity, const Animator& animator, const Mesh& mesh,
                         Playing& playing, float dt, std::vector<Event>& events, Errors& errors) {
    if (playing.source != animator.animation || playing.from != animator.from ||
        playing.to != animator.to) {
        // A mesh with shapes only has a pose without bones.
        const bool is_new = playing.pose.empty() && playing.shapes.empty();
        playing.before = std::exchange(playing.pose, {});
        playing.shapes_before = std::exchange(playing.shapes, {});
        playing.changed = is_new || animator.fade <= 0.0f ? 1.0f : 0.0f;
        playing.source = animator.animation;
        playing.from = animator.from;
        playing.to = animator.to;
        playing.phase = kNotStarted;
        playing.ended = false;
    }
    const Clip* first =
        clip(mesh, animator.animation, *playing.skeleton, *playing.shape_names, errors);
    const Clip* second =
        clip(mesh, animator.blend_animation, *playing.skeleton, *playing.shape_names, errors);
    if (first == nullptr) {
        playing.pose.clear();
        for (const Skeleton::Bone& bone : playing.skeleton->bones)
            playing.pose.push_back(bone.rest);
        playing.shapes = playing.shape_rest;
    } else {
        const Animation& animation = *first->animation;
        const float blend = second != nullptr ? animator.blend : 0.0f;
        // Both animations go through their steps together, so that feet stay on the ground.
        const auto [begin, part] = part_of(animation, playing.from, playing.to);
        const float length =
            second != nullptr ? glm::mix(part, second->animation->length, blend) : part;
        const bool loop = animation.loop && !animator.once;
        const float from = playing.phase;
        float to = std::max(from, 0.0f) + dt * animator.speed / length;
        if (playing.ended) to = from;
        // Adding up many small steps is not exact, and events belong to the tick that shows them.
        constexpr float kTolerance = 1e-4f;
        const auto pass = [&](float after, float until) {
            for (const auto& [time, name] : animation.events) {
                const float at = (time - begin) / part;
                if (at < -kTolerance || at > 1.0f + kTolerance) continue;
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
            sample(animation, *playing.skeleton, first->bones, begin + playing.phase * part);
        playing.shapes = sample_shapes(animation, first->shapes, playing.shape_rest,
                                       begin + playing.phase * part);
        if (blend > 0.0f) {
            playing.pose = mix_poses(playing.pose,
                                     sample(*second->animation, *playing.skeleton, second->bones,
                                            playing.phase * second->animation->length),
                                     blend);
            playing.shapes =
                mix_shapes(playing.shapes,
                           sample_shapes(*second->animation, second->shapes, playing.shape_rest,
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

void Animations::show(Entity entity, Playing& playing, const std::vector<BonePose>& pose) {
    const Skeleton& skeleton = *playing.skeleton;
    playing.bones.resize(skeleton.bones.size());
    for (size_t i = 0; i < skeleton.bones.size(); ++i) {
        const int parent = skeleton.bones[i].parent;
        const glm::mat4 local = pose[i].matrix();
        playing.bones[i] = parent < 0 ? local : playing.bones[static_cast<size_t>(parent)] * local;
    }
    auto moved = std::make_shared<std::vector<glm::mat4>>();
    for (const Skeleton::Bind& bind : skeleton.binds) {
        moved->push_back(playing.bones[bind.bone] * bind.inverse);
    }
    world_.set_pose(entity, std::move(moved));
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

Animations::Playing& Animations::start_playing(Entity entity, const Mesh& mesh,
                                               const Movable& with) {
    Playing& playing = playing_[key_of(entity)];
    if (playing.mesh == name_of(mesh)) return playing;
    const bool by_extension = playing.by_extension;
    playing = {};
    playing.by_extension = by_extension;
    playing.mesh = name_of(mesh);
    playing.skeleton = with.skeleton;
    playing.shape_names = with.shape_names;
    playing.shape_rest = with.shape_rest;
    world_.set_shapes(entity, nullptr);
    return playing;
}

std::vector<Animations::Event> Animations::update(float dt, Errors& errors) {
    std::vector<Event> events;
    std::vector<Entity> entities = world_.with<Animator>();
    for (auto it = playing_.begin(); it != playing_.end();) {
        const Entity entity{static_cast<uint32_t>(it->first >> 32),
                            static_cast<uint32_t>(it->first)};
        const bool animated = world_.get<Animator>(entity) != nullptr;
        const bool gone = !animated && !(it->second.by_extension && movable(entity) != nullptr);
        if (gone) {
            world_.set_pose(entity, nullptr);
            world_.set_shapes(entity, nullptr);
        } else if (!animated) {
            entities.push_back(entity);
        }
        it = gone ? playing_.erase(it) : std::next(it);
    }
    for (const Entity entity : entities) {
        const Mesh* mesh = world_.get<Mesh>(entity);
        if (mesh == nullptr) continue;
        const std::shared_ptr<const Movable> loaded = movable(*mesh, errors);
        if (loaded == nullptr) continue;
        Playing& playing = start_playing(entity, *mesh, *loaded);
        // Without an animator, everything stays at rest.
        const Animator* const animator = world_.get<Animator>(entity);
        advance(entity, animator != nullptr ? *animator : Animator(), *mesh, playing, dt, events,
                errors);
        playing.written_pose.clear();
        playing.written_shapes.clear();
        playing.is_written = false;
        show(entity, playing, playing.pose);
        if (playing.shapes.empty()) continue;
        world_.set_shapes(entity, std::make_shared<World::AnimatedShapes>(World::AnimatedShapes{
                                      playing.shape_names, playing.shapes, false}));
    }
    move_attachments();
    for (Error& problem : std::exchange(problems_, {})) errors.push_back(std::move(problem));
    return events;
}

const Animations::Movable* Animations::movable(Entity entity) {
    const Mesh* const mesh = world_.get<Mesh>(entity);
    if (mesh == nullptr) return nullptr;
    // The map keeps it.
    const Movable* const found = load(*mesh).get();
    return found != nullptr && found->skeleton != nullptr ? found : nullptr;
}

// The pose as it is now, with what extensions have changed.
std::vector<BonePose> Animations::pose_of(const Movable& movable, const Playing* playing) const {
    if (playing != nullptr && !playing->written_pose.empty()) return playing->written_pose;
    if (playing != nullptr && !playing->pose.empty()) return playing->pose;
    std::vector<BonePose> rest;
    for (const Skeleton::Bone& bone : movable.skeleton->bones) rest.push_back(bone.rest);
    return rest;
}

// The same for blend shapes, in the order of the model.
std::vector<float> Animations::shapes_of(const Movable& movable, const Mesh& mesh,
                                         const Playing* playing) const {
    if (playing != nullptr && !playing->written_shapes.empty()) return playing->written_shapes;
    const bool animated = playing != nullptr && !playing->shapes.empty();
    std::vector<float> weights = animated ? playing->shapes : movable.shape_rest;
    const std::vector<std::string>& names = *movable.shape_names;
    for (const auto& [name, weight] : mesh.blend_shapes) {
        const auto found = std::lower_bound(names.begin(), names.end(), name);
        if (found == names.end() || *found != name) continue;
        weights[static_cast<size_t>(found - names.begin())] = weight;
    }
    return weights;
}

const kiln_model* Animations::model(Entity entity) {
    const Movable* const found = movable(entity);
    return found != nullptr ? &found->model : nullptr;
}

void Animations::read(Entity entity, kiln_transform* bones, float* shapes) {
    const Mesh& mesh = *world_.get<Mesh>(entity);
    const Movable& with = *movable(entity);
    // The entity may have just got another mesh.
    const auto found = playing_.find(key_of(entity));
    const bool is_playing = found != playing_.end() && found->second.mesh == name_of(mesh);
    const Playing* const playing = is_playing ? &found->second : nullptr;
    if (bones != nullptr) {
        for (const BonePose& bone : pose_of(with, playing)) *bones++ = to_transform(bone);
    }
    if (shapes != nullptr) {
        const std::vector<float> weights = shapes_of(with, mesh, playing);
        std::copy(weights.begin(), weights.end(), shapes);
    }
}

void Animations::write(Entity entity, const kiln_transform* bones, const float* shapes) {
    const Movable& with = *movable(entity);
    Playing& playing = start_playing(entity, *world_.get<Mesh>(entity), with);
    playing.written_pose = pose_of(with, &playing);
    if (bones != nullptr) {
        for (BonePose& bone : playing.written_pose) bone = to_pose(*bones++);
    }
    if (shapes != nullptr) playing.written_shapes.assign(shapes, shapes + with.shape_rest.size());
    playing.by_extension = true;
    playing.is_written = true;
}

Result<kiln_clip> Animations::clip(Entity entity, const std::string& animation) {
    const Movable& with = *movable(entity);
    Errors errors;
    const Clip* const found =
        clip(*world_.get<Mesh>(entity), animation, *with.skeleton, *with.shape_names, errors);
    if (!errors.empty()) return errors.front();
    if (found == nullptr) {
        return Error{"there is no animation \"" + animation + "\"",
                     "use a file, \"#Name\", or \"meshes/other.glb#Name\", as in the animator"};
    }
    return kiln_clip{found->animation->length, found->animation->loop ? 1 : 0};
}

bool Animations::playing(Entity entity, kiln_playing& playing) {
    const Animator* const animator = world_.get<Animator>(entity);
    if (animator == nullptr || animator->animation.empty() || movable(entity) == nullptr) {
        return false;
    }
    playing = {animator->from, 0};
    const auto found = playing_.find(key_of(entity));
    if (found == playing_.end()) return true;
    // Something else may have been chosen just now.
    const Playing& now = found->second;
    if (now.source != animator->animation || now.from != animator->from || now.to != animator->to) {
        return true;
    }
    playing = {time(entity), now.ended ? 1 : 0};
    return true;
}

void Animations::read_at(Entity entity, const std::string& animation, double seconds,
                         kiln_transform* bones, float* shapes) {
    const Movable& with = *movable(entity);
    Errors errors;
    const Clip& found =
        *clip(*world_.get<Mesh>(entity), animation, *with.skeleton, *with.shape_names, errors);
    const double length = found.animation->length;
    double time = std::clamp(seconds, 0.0, length);
    if (found.animation->loop) time = seconds - std::floor(seconds / length) * length;
    if (bones != nullptr) {
        for (const BonePose& bone :
             sample(*found.animation, *with.skeleton, found.bones, static_cast<float>(time))) {
            *bones++ = to_transform(bone);
        }
    }
    if (shapes != nullptr) {
        const std::vector<float> weights = sample_shapes(*found.animation, found.shapes,
                                                         with.shape_rest, static_cast<float>(time));
        std::copy(weights.begin(), weights.end(), shapes);
    }
}

Result<std::vector<MeshSurface>> Animations::surfaces(Entity entity) {
    std::vector<MeshSurface> all;
    const Mesh* const mesh = world_.get<Mesh>(entity);
    if (mesh == nullptr) return all;
    Result<Model> file = read_file(*mesh);
    if (!file.ok()) return file.error();
    Model model = std::move(file.value());
    if (!mesh->rig.empty()) {
        Errors errors;
        const Rig rig = load_rig(root_ / mesh->rig, errors);
        if (!errors.empty()) return errors.front();
        apply_rig(model, rig);
    }
    // From a vertex in the file to where it is while the bones are at rest.
    std::vector<glm::mat4> places;
    std::vector<glm::mat4> to_rest;
    if (model.skeleton != nullptr) {
        for (const Skeleton::Bone& bone : model.skeleton->bones) {
            const glm::mat4 local = bone.rest.matrix();
            places.push_back(bone.parent < 0 ? local
                                             : places[static_cast<size_t>(bone.parent)] * local);
        }
        for (const Skeleton::Bind& bind : model.skeleton->binds) {
            to_rest.push_back(places[bind.bone] * bind.inverse);
        }
    }
    for (const Model::Part& part : model.parts) {
        const Geometry& geometry = *part.geometry;
        if (geometry.vertices.empty()) continue;
        MeshSurface& surface = all.emplace_back();
        surface.name = model.objects[part.object];
        surface.corners = geometry.indices;
        for (size_t i = 0; i < geometry.vertices.size(); ++i) {
            glm::vec3 point = geometry.vertices[i].position;
            if (!geometry.skin.empty()) {
                const VertexSkin& skin = geometry.skin[i];
                glm::mat4 matrix(0.0f);
                for (int j = 0; j < 4; ++j) {
                    matrix += skin.weights[j] * to_rest[skin.binds[j]];
                    surface.bones.push_back(model.skeleton->binds[skin.binds[j]].bone);
                    surface.weights.push_back(skin.weights[j]);
                }
                point = glm::vec3(matrix * glm::vec4(point, 1.0f));
            }
            surface.points.push_back(point);
        }
    }
    return all;
}

void Animations::apply_written() {
    bool any = false;
    for (auto& [key, playing] : playing_) {
        if (!std::exchange(playing.is_written, false)) continue;
        any = true;
        const Entity entity{static_cast<uint32_t>(key >> 32), static_cast<uint32_t>(key)};
        show(entity, playing, playing.written_pose);
        if (playing.written_shapes.empty()) continue;
        world_.set_shapes(entity, std::make_shared<World::AnimatedShapes>(World::AnimatedShapes{
                                      playing.shape_names, playing.written_shapes, true}));
    }
    if (any) move_attachments();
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
    const auto [begin, part] =
        part_of(*clip->second.animation, playing->second.from, playing->second.to);
    return begin + std::max(playing->second.phase, 0.0f) * part;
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
