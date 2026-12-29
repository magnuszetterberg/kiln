#include "kiln/assets/animation.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <map>

#include "kiln/core/json.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

struct RigBone {
    std::string parent;
    glm::vec3 position{0.0f};
    glm::vec3 tail{0.0f};
    float radius = 0.1f;
};

struct AnimationSettings {
    float length = 1.0f;
    bool loop = true;
    bool smooth = true;
};

// What a pose does to one bone.
struct BoneChange {
    glm::vec3 rotation{0.0f};
    glm::vec3 position{0.0f};
};

template <typename T>
T mix_values(const T& a, const T& b, float amount) {
    return glm::mix(a, b, amount);
}
float mix_values(float a, float b, float amount) {
    return glm::mix(a, b, amount);
}
glm::quat mix_values(const glm::quat& a, const glm::quat& b, float amount) {
    return glm::slerp(a, b, amount);
}

template <typename T>
T value_at(const Animation::Keys<T>& keys, float time) {
    const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                                       [](float t, const auto& key) { return t < key.first; });
    if (next == keys.begin()) return keys.front().second;
    if (next == keys.end()) return keys.back().second;
    const auto before = next - 1;
    return mix_values(before->second, next->second,
                      (time - before->first) / (next->first - before->first));
}

// A curve through the keys that never goes past them, so a fist does not swing back before it hits
// (Fritsch and Carlson's monotone cubic interpolation).
float curve_at(const std::vector<float>& times, const std::vector<float>& values, bool loop,
               bool smooth, float time) {
    const size_t count = times.size();
    if (count == 1 || time <= times.front()) return values.front();
    if (time >= times.back()) return values.back();
    const size_t next =
        static_cast<size_t>(std::upper_bound(times.begin(), times.end(), time) - times.begin());
    const size_t i = next - 1;
    const float width = times[next] - times[i];
    const float t = (time - times[i]) / width;
    if (!smooth) return glm::mix(values[i], values[next], t);

    const auto slope = [&](size_t from) {
        return (values[from + 1] - values[from]) / (times[from + 1] - times[from]);
    };
    // How steep the curve is at a key: flat at its ends and turning points.
    const auto tangent = [&](size_t key) {
        const bool edge = key == 0 || key == count - 1;
        if (edge && (!loop || count < 3)) return 0.0f;
        const float left = slope(edge ? count - 2 : key - 1);
        const float right = slope(edge ? 0 : key);
        if (left * right <= 0.0f) return 0.0f;
        return 2.0f * left * right / (left + right);
    };
    const float t2 = t * t;
    const float t3 = t2 * t;
    return (2.0f * t3 - 3.0f * t2 + 1.0f) * values[i] + (t3 - 2.0f * t2 + t) * width * tangent(i) +
           (3.0f * t2 - 2.0f * t3) * values[next] + (t3 - t2) * width * tangent(next);
}

// Keys of one bone while its curves are read, by time.
using Changes = std::map<float, glm::vec3>;

glm::vec3 curve_at(const Changes& changes, bool loop, bool smooth, float time) {
    std::vector<float> times;
    for (const auto& [key, value] : changes) times.push_back(key);
    glm::vec3 result;
    for (int axis = 0; axis < 3; ++axis) {
        std::vector<float> values;
        for (const auto& [key, value] : changes) values.push_back(value[axis]);
        result[axis] = curve_at(times, values, loop, smooth, time);
    }
    return result;
}

bool read_time(const std::string& text, float length, float& time) {
    const char* end = text.data() + text.size();
    const auto [stop, problem] = decimal_from_chars(text.data(), end, time);
    return problem == std::errc() && stop == end && time >= 0.0f && time <= length + 1e-4f;
}

// Reads the fields that have a type, and leaves the others to the caller.
Json without(const Json& json, const std::vector<std::string>& names) {
    Json rest = json;
    for (const std::string& name : names) rest.erase(name);
    return rest;
}

}  // namespace

glm::mat4 BonePose::matrix() const {
    return glm::scale(glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation), scale);
}

BonePose to_pose(const glm::mat4& matrix) {
    BonePose pose;
    pose.position = glm::vec3(matrix[3]);
    glm::mat3 axes(matrix);
    for (int i = 0; i < 3; ++i) {
        pose.scale[i] = glm::length(axes[i]);
        if (pose.scale[i] > 0.0f) axes[i] /= pose.scale[i];
    }
    if (glm::determinant(axes) < 0.0f) {
        pose.scale.x = -pose.scale.x;
        axes[0] = -axes[0];
    }
    pose.rotation = glm::normalize(glm::quat_cast(axes));
    return pose;
}

kiln_transform to_transform(const BonePose& pose) {
    const glm::quat& turn = pose.rotation;
    return {{pose.position.x, pose.position.y, pose.position.z},
            {turn.x, turn.y, turn.z, turn.w},
            {pose.scale.x, pose.scale.y, pose.scale.z}};
}

BonePose to_pose(const kiln_transform& place) {
    const auto& [x, y, z, w] = place.rotation;
    return {glm::make_vec3(place.position), glm::normalize(glm::quat(w, x, y, z)),
            glm::make_vec3(place.scale)};
}

int Skeleton::find(const std::string& name) const {
    for (size_t i = 0; i < bones.size(); ++i) {
        if (bones[i].name == name) return static_cast<int>(i);
    }
    return -1;
}

std::vector<std::string> Skeleton::names() const {
    std::vector<std::string> names;
    for (const Bone& bone : bones) names.push_back(bone.name);
    return names;
}

std::vector<int> bones_of_tracks(const Animation& animation, const Skeleton& skeleton) {
    std::vector<int> bones;
    for (const Animation::Track& track : animation.tracks) {
        bones.push_back(skeleton.find(track.bone));
    }
    return bones;
}

std::vector<BonePose> sample(const Animation& animation, const Skeleton& skeleton,
                             const std::vector<int>& bones, float time) {
    std::vector<BonePose> pose;
    pose.reserve(skeleton.bones.size());
    for (const Skeleton::Bone& bone : skeleton.bones) pose.push_back(bone.rest);
    for (size_t i = 0; i < animation.tracks.size(); ++i) {
        if (bones[i] < 0) continue;
        const Animation::Track& track = animation.tracks[i];
        BonePose& bone = pose[static_cast<size_t>(bones[i])];
        if (!track.positions.empty()) {
            const glm::vec3 position = value_at(track.positions, time);
            bone.position = animation.relative ? bone.position + position : position;
        }
        if (!track.rotations.empty()) {
            const glm::quat rotation = value_at(track.rotations, time);
            bone.rotation = animation.relative ? bone.rotation * rotation : rotation;
        }
        if (!track.scales.empty()) bone.scale = value_at(track.scales, time);
    }
    return pose;
}

std::vector<int> places_of_shapes(const Animation& animation,
                                  const std::vector<std::string>& names) {
    std::vector<int> places;
    for (const auto& [name, keys] : animation.shapes) {
        const auto found = std::lower_bound(names.begin(), names.end(), name);
        const bool exists = found != names.end() && *found == name;
        places.push_back(exists ? static_cast<int>(found - names.begin()) : -1);
    }
    return places;
}

std::vector<float> sample_shapes(const Animation& animation, const std::vector<int>& places,
                                 const std::vector<float>& rest, float time) {
    std::vector<float> weights = rest;
    size_t i = 0;
    for (const auto& [name, keys] : animation.shapes) {
        const int place = places[i++];
        if (place >= 0 && !keys.empty()) {
            weights[static_cast<size_t>(place)] = value_at(keys, time);
        }
    }
    return weights;
}

const StructType& rig_bone_type() {
    static const StructType type =
        StructBuilder<RigBone>("rig", "One entry of \"bones\" in a .rig.json file, by bone name")
            .field(&RigBone::parent, "parent", "Bone that it hangs on. Empty for the first bone")
            .field(&RigBone::position, "position",
                   "Its joint, around which it turns, in the space of the mesh", {.required = true})
            .field(&RigBone::tail, "tail",
                   "Its other end. Without it, the joint of its first child")
            .field(&RigBone::radius, "radius",
                   "About half the thickness of the mesh there. Each vertex follows the bones that "
                   "are nearest, counted in radii",
                   {.min = 0.001f})
            .build();
    return type;
}

const StructType& animation_type() {
    static const StructType type =
        StructBuilder<AnimationSettings>(
            "animation",
            "Movement of bones and blend shapes, stored in a .animation.json file. \"poses\" has, "
            "by time in "
            "seconds, the bones that reach a certain rotation at that time: {\"0.2\": {\"arm\": "
            "[0, 0, 90]}}. \"blend_shapes\" has weights by time in the same way: {\"0.2\": "
            "{\"smile\": 1}}. \"events\" has names by time, which are passed to "
            "on_animation_event")
            .field(&AnimationSettings::length, "length", "Seconds", {.min = 0.01f})
            .field(&AnimationSettings::loop, "loop",
                   "Whether it starts again at its end. Give the last pose the same values as the "
                   "first")
            .field(&AnimationSettings::smooth, "smooth",
                   "Speeds up and slows down between poses. False moves at an even speed")
            .build();
    return type;
}

const StructType& bone_change_type() {
    static const StructType type =
        StructBuilder<BoneChange>("bone",
                                  "One bone in a pose of an animation. An array of three numbers "
                                  "is short for only a rotation")
            .field(&BoneChange::rotation, "rotation",
                   "Degrees around X, Y, and Z, compared to how the mesh was made")
            .field(&BoneChange::position, "position", "Meters away from where the mesh was made")
            .build();
    return type;
}

Rig load_rig(const std::filesystem::path& path, Errors& errors) {
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return {};
    }
    const JsonDocument& document = loaded.value();
    const Json& root = document.root;
    if (!root.is_object() || !root.contains("bones") || !root["bones"].is_object() ||
        root["bones"].empty() || root.size() != 1) {
        errors.push_back(
            document.error(root, "a rig needs only a \"bones\" object",
                           "write {\"bones\": {\"hips\": {\"position\": [0, 1, 0]}}}"));
        return {};
    }
    const size_t problems = errors.size();
    const Json& entries = root["bones"];
    std::map<std::string, RigBone> bones;
    std::vector<std::string> names;
    for (const auto& item : entries.items()) {
        read_struct(rig_bone_type(), &bones[item.key()], item.value(), document, errors);
        names.push_back(item.key());
    }
    if (errors.size() > problems) return {};

    Rig rig;
    // Bones may be listed in any order, but here parents come first.
    std::vector<std::string> waiting = names;
    while (!waiting.empty()) {
        std::vector<std::string> later;
        for (const std::string& name : waiting) {
            const RigBone& bone = bones[name];
            const int parent = bone.parent.empty() ? -1 : rig.skeleton.find(bone.parent);
            if (!bone.parent.empty() && parent < 0) {
                later.push_back(name);
                continue;
            }
            const glm::vec3 origin = parent < 0 ? glm::vec3(0.0f) : bones[bone.parent].position;
            const uint32_t index = static_cast<uint32_t>(rig.skeleton.bones.size());
            rig.skeleton.bones.push_back({name, parent, {bone.position - origin}});
            rig.skeleton.binds.push_back({index, glm::translate(glm::mat4(1.0f), -bone.position)});
            rig.lines.push_back({bone.position, bone.tail, bone.radius});
        }
        if (later.size() == waiting.size()) {
            const std::string& name = later.front();
            errors.push_back(document.error(
                entries[name], "bone \"" + name + "\" has no parent \"" + bones[name].parent + "\"",
                bones.contains(bones[name].parent) ? "the parents form a loop"
                                                   : suggest(bones[name].parent, names)));
            return {};
        }
        waiting = std::move(later);
    }
    for (size_t i = 0; i < rig.lines.size(); ++i) {
        const std::string& name = rig.skeleton.bones[i].name;
        if (entries[name].contains("tail")) continue;
        rig.lines[i].to = rig.lines[i].from;
        for (const std::string& child : names) {
            if (bones[child].parent != name) continue;
            rig.lines[i].to = bones[child].position;
            break;
        }
    }
    return rig;
}

Animation load_animation(const std::filesystem::path& path, Errors& errors) {
    Animation animation;
    animation.name = path.filename().string();
    animation.relative = true;
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return animation;
    }
    const JsonDocument& document = loaded.value();
    const Json& root = document.root;
    if (!root.is_object()) {
        errors.push_back(document.error(root, "an animation must be an object",
                                        "write {\"length\": 1, \"poses\": {\"0\": {}}}"));
        return animation;
    }
    AnimationSettings settings;
    read_struct(animation_type(), &settings, without(root, {"poses", "blend_shapes", "events"}),
                document, errors);
    animation.length = settings.length;
    animation.loop = settings.loop;

    const auto each_time = [&](const char* name, const auto& read) {
        if (!root.contains(name)) return;
        const Json& entries = root[name];
        if (!entries.is_object()) {
            errors.push_back(document.error(entries, std::string(name) + " must be an object",
                                            "its keys are times in seconds, such as \"0.25\""));
            return;
        }
        for (const auto& item : entries.items()) {
            float time = 0.0f;
            if (read_time(item.key(), settings.length, time)) {
                read(std::min(time, settings.length), item.value());
            } else {
                errors.push_back(document.error(
                    item.value(), "\"" + item.key() + "\" is not a time in this animation",
                    "use seconds from 0 to its length, such as \"0.25\""));
            }
        }
    };
    each_time("events", [&](float time, const Json& value) {
        if (value.is_string()) {
            animation.events.emplace_back(time, value.get<std::string>());
        } else {
            errors.push_back(document.error(value, "an event must be a name"));
        }
    });
    std::sort(animation.events.begin(), animation.events.end());

    std::map<std::string, std::pair<Changes, Changes>> bones;  // rotations and positions
    each_time("poses", [&](float time, const Json& value) {
        if (!value.is_object()) {
            errors.push_back(document.error(value, "a pose must be an object",
                                            "write {\"bone\": [x, y, z]}, in degrees"));
            return;
        }
        for (const auto& item : value.items()) {
            const Json& change = item.value();
            BoneChange bone;
            const Json named = change.is_array() ? Json{{"rotation", change}} : change;
            const size_t before = errors.size();
            read_struct(bone_change_type(), &bone, named, document, errors);
            if (errors.size() > before) {
                // The short form has no position of its own in the file.
                errors.back().line = document.line_of(change);
                continue;
            }
            auto& [rotations, positions] = bones[item.key()];
            if (named.contains("rotation")) rotations[time] = bone.rotation;
            if (named.contains("position")) positions[time] = bone.position;
        }
    });

    std::map<std::string, std::map<float, float>> shapes;
    each_time("blend_shapes", [&](float time, const Json& value) {
        if (!value.is_object()) {
            errors.push_back(document.error(value, "blend_shapes need weights by name",
                                            "write {\"0.2\": {\"smile\": 1}}"));
            return;
        }
        for (const auto& item : value.items()) {
            if (item.value().is_number()) {
                shapes[item.key()][time] = item.value().get<float>();
            } else {
                errors.push_back(document.error(item.value(),
                                                "the weight of a blend shape must be a number",
                                                "0 leaves it out, and 1 shows all of it"));
            }
        }
    });

    // The curves become evenly spaced keys, so that playing them is the same as for other files.
    const int steps = std::max(1, static_cast<int>(std::ceil(settings.length * 60.0f)));
    for (const auto& [name, changes] : bones) {
        Animation::Track& track = animation.tracks.emplace_back();
        track.bone = name;
        for (int i = 0; i <= steps; ++i) {
            const float time = settings.length * static_cast<float>(i) / static_cast<float>(steps);
            if (!changes.first.empty()) {
                const glm::vec3 angles =
                    curve_at(changes.first, settings.loop, settings.smooth, time);
                track.rotations.emplace_back(time, glm::quat(glm::radians(angles)));
            }
            if (!changes.second.empty()) {
                track.positions.emplace_back(
                    time, curve_at(changes.second, settings.loop, settings.smooth, time));
            }
        }
    }
    for (const auto& [name, changes] : shapes) {
        std::vector<float> times;
        std::vector<float> weights;
        for (const auto& [time, weight] : changes) {
            times.push_back(time);
            weights.push_back(weight);
        }
        for (int i = 0; i <= steps; ++i) {
            const float time = settings.length * static_cast<float>(i) / static_cast<float>(steps);
            animation.shapes[name].emplace_back(
                time, curve_at(times, weights, settings.loop, settings.smooth, time));
        }
    }
    return animation;
}

}  // namespace kiln
