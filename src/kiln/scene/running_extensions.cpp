#include "kiln/scene/running_extensions.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <glm/gtc/type_ptr.hpp>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <utility>

#include "kiln/assets/animation.h"
#include "kiln/core/text.h"

struct kiln_inbox {
    struct Message {
        uint32_t kind = 0;
        std::string data;
    };
    static constexpr size_t kMaxBytes = size_t{64} << 20;

    std::mutex mutex;
    std::vector<Message> messages;
    size_t bytes = 0;
};

struct MeshStorage {
    std::vector<kiln::MeshSurface> surfaces;
    std::vector<kiln_surface> shown;
};

// One extension in one game.
struct kiln_context {
    const kiln::Extension* extension = nullptr;
    kiln::World* world = nullptr;
    kiln::Poses* poses = nullptr;
    kiln::Sounds* sounds = nullptr;
    kiln::Bodies* bodies = nullptr;
    kiln::ExtensionEvents* events = nullptr;
    std::vector<std::string>* log = nullptr;
    kiln_time time{};
    void* state = nullptr;
    bool failed = false;

    kiln_inbox inbox;

    // Only during a call.
    std::atomic<bool> active = false;
    std::atomic<std::thread::id> thread;
    std::atomic<bool> misused = false;
    kiln::ValueStore values;
    std::vector<std::unique_ptr<MeshStorage>> meshes;
    kiln::Errors errors;
    kiln_value answer{};
};

namespace kiln {
namespace {

// Using a context at another time or on another thread could break the game in ways that nobody can
// explain later, so it does nothing, and is reported.
bool usable(kiln_context* context) {
    if (context == nullptr) return false;
    if (context->active && context->thread == std::this_thread::get_id()) return true;
    context->misused = true;
    return false;
}

void add_error(kiln_context& context, std::string message, std::string hint = {}) {
    context.errors.push_back({std::move(message), std::move(hint)});
}

std::string text_of(const char* text) {
    return text != nullptr ? clean_utf8(text) : std::string();
}

template <typename Numbers>
bool finite(const Numbers& numbers) {
    return std::all_of(std::begin(numbers), std::end(numbers),
                       [](float number) { return std::isfinite(number); });
}
// Whether a quaternion can be a rotation. It does not need to be normalized.
bool is_turn(std::span<const float, 4> rotation) {
    float length = 0.0f;
    for (const float number : rotation) length += number * number;
    return std::isfinite(length) && length > 0.0f;
}

Entity entity_of(kiln_entity entity) {
    return {entity.index, entity.generation};
}
kiln_entity handle_of(Entity entity) {
    return {entity.index, entity.generation};
}

void context_time(kiln_context* context, kiln_time* time) {
    if (usable(context) && time != nullptr) *time = context->time;
}

int32_t context_setting(kiln_context* context, const char* name, kiln_value* value) {
    if (!usable(context) || value == nullptr) return 0;
    const StructType& settings = context->extension->settings;
    const Field* field = settings.find(text_of(name));
    if (field == nullptr) {
        add_error(*context, "there is no setting \"" + text_of(name) + "\"",
                  suggest(text_of(name), settings.field_names()));
        return 0;
    }
    *value = context->values.from_json(field->write(&context->extension->setting_values),
                                       field->type == ValueTraits<glm::vec3>::kName);
    return 1;
}

kiln_inbox* context_inbox(kiln_context* context) {
    return usable(context) ? &context->inbox : nullptr;
}

void context_log(kiln_context* context, const char* text) {
    if (usable(context)) context->log->push_back(context->extension->name + ": " + text_of(text));
}

void context_fail(kiln_context* context, const char* message, const char* hint) {
    if (!usable(context)) return;
    const std::string text = text_of(message);
    add_error(*context, text.empty() ? "it failed without a message" : text, text_of(hint));
}

void context_answer(kiln_context* context, const kiln_value* value) {
    if (!usable(context) || value == nullptr) return;
    const std::string problem = context->values.copy(*value, context->answer);
    if (!problem.empty()) add_error(*context, "the answer " + problem, "change the extension");
}

void context_send(kiln_context* context, const kiln_entity* entity, const char* event,
                  const kiln_value* value) {
    if (!usable(context)) return;
    const std::string name = text_of(event);
    std::vector<std::string> names;
    for (const Extension::Event& known : context->extension->events) names.push_back(known.name);
    if (std::find(names.begin(), names.end(), name) == names.end()) {
        add_error(*context, "there is no event \"" + name + "\"", suggest(name, names));
        return;
    }
    ExtensionEvent sent{"on_" + name, entity == nullptr, {}, {}};
    if (entity != nullptr) sent.entity = entity_of(*entity);
    if (value != nullptr) {
        const std::string problem = context->events->values.copy(*value, sent.value);
        if (!problem.empty()) {
            add_error(*context, "the event " + name + " " + problem, "change the extension");
            return;
        }
    }
    context->events->events.push_back(std::move(sent));
}

int32_t context_find(kiln_context* context, const char* name, kiln_entity* entity) {
    if (!usable(context) || entity == nullptr) return 0;
    const Entity found = context->world->find(text_of(name));
    *entity = handle_of(found);
    return context->world->alive(found) ? 1 : 0;
}

const char* context_name(kiln_context* context, kiln_entity entity) {
    if (!usable(context) || !context->world->alive(entity_of(entity))) return nullptr;
    return context->values.text(context->world->name(entity_of(entity))).as.text;
}

const ComponentType* find_type(kiln_context& context, const char* component) {
    const std::string name = text_of(component);
    const ComponentType* type = context.world->find_component_type(name);
    if (type == nullptr) {
        add_error(context, "there is no component \"" + name + "\"",
                  suggest(name, context.world->component_names()));
    }
    return type;
}

const Field* find_field(kiln_context& context, const ComponentType& type, const char* field) {
    const std::string name = text_of(field);
    const Field* found = type.layout.find(name);
    if (found == nullptr) {
        add_error(context, type.layout.name + " has no field \"" + name + "\"",
                  suggest(name, type.layout.field_names()));
    }
    return found;
}

void context_entities_with(kiln_context* context, const char* component,
                           const kiln_entity** entities, uint32_t* count) {
    if (entities == nullptr || count == nullptr) return;
    *entities = nullptr;
    *count = 0;
    if (!usable(context)) return;
    const ComponentType* type = find_type(*context, component);
    if (type == nullptr) return;
    std::vector<kiln_entity>& list = context->values.entities();
    for (const Entity entity : context->world->with(*type)) list.push_back(handle_of(entity));
    *entities = list.data();
    *count = static_cast<uint32_t>(list.size());
}

int32_t context_read(kiln_context* context, kiln_entity entity, const char* component,
                     const char* name, kiln_value* value) {
    if (!usable(context) || value == nullptr) return 0;
    *value = {};
    const ComponentType* type = find_type(*context, component);
    const Field* field = type != nullptr ? find_field(*context, *type, name) : nullptr;
    if (field == nullptr) return 0;
    const void* data = context->world->get(*type, entity_of(entity));
    if (data == nullptr) return 0;
    *value =
        context->values.from_json(field->write(data), field->type == ValueTraits<glm::vec3>::kName);
    return 1;
}

int32_t context_write(kiln_context* context, kiln_entity entity, const char* component,
                      const char* name, const kiln_value* value) {
    if (!usable(context) || value == nullptr) return 0;
    const ComponentType* type = find_type(*context, component);
    const Field* field = type != nullptr ? find_field(*context, *type, name) : nullptr;
    if (field == nullptr) return 0;
    void* data = context->world->get(*type, entity_of(entity));
    if (data == nullptr) return 0;
    kiln_value copy{};
    Json json;
    std::string problem = context->values.copy(*value, copy);
    if (problem.empty()) problem = value_to_json(copy, json);
    if (problem.empty()) problem = field->read(data, json);
    if (problem.empty()) return 1;
    add_error(*context, type->layout.name + "." + field->name + " " + problem, field->doc);
    return 0;
}

int32_t context_world_transform(kiln_context* context, kiln_entity entity, kiln_transform* world) {
    if (!usable(context) || world == nullptr) return 0;
    if (!context->world->alive(entity_of(entity))) return 0;
    *world = to_transform(to_pose(context->world->world_matrix(entity_of(entity))));
    return 1;
}

int32_t pose_model(kiln_context* context, kiln_entity entity, kiln_model* model) {
    if (!usable(context) || model == nullptr) return 0;
    const kiln_model* found = context->poses->model(entity_of(entity));
    if (found == nullptr) return 0;
    *model = *found;
    return 1;
}

// Whether these are as many bones and shapes as the entity has.
bool fits(kiln_context& context, kiln_entity entity, bool bones, uint32_t bone_count, bool shapes,
          uint32_t shape_count) {
    const kiln_model* model = context.poses->model(entity_of(entity));
    if (model == nullptr) return false;
    const auto check = [&](bool given, uint32_t count, uint32_t expected, const char* what) {
        if (!given || count == expected) return true;
        add_error(context,
                  "\"" + context.world->name(entity_of(entity)) + "\" has " +
                      std::to_string(expected) + " " + what + ", and not " + std::to_string(count),
                  "ask for the model again in every tick, because an entity can get another mesh");
        return false;
    };
    return check(bones, bone_count, model->bone_count, "bones") &&
           check(shapes, shape_count, model->shape_count, "blend shapes");
}

int32_t pose_read(kiln_context* context, kiln_entity entity, kiln_transform* bones,
                  uint32_t bone_count, float* shapes, uint32_t shape_count) {
    if (!usable(context)) return 0;
    if (!fits(*context, entity, bones != nullptr, bone_count, shapes != nullptr, shape_count)) {
        return 0;
    }
    context->poses->read(entity_of(entity), bones, shapes);
    return 1;
}

int32_t pose_write(kiln_context* context, kiln_entity entity, const kiln_transform* bones,
                   uint32_t bone_count, const float* shapes, uint32_t shape_count) {
    if (!usable(context)) return 0;
    if (!fits(*context, entity, bones != nullptr, bone_count, shapes != nullptr, shape_count)) {
        return 0;
    }
    const kiln_model& model = *context->poses->model(entity_of(entity));
    for (uint32_t i = 0; bones != nullptr && i < bone_count; ++i) {
        const kiln_transform& bone = bones[i];
        if (finite(bone.position) && is_turn(bone.rotation) && finite(bone.scale)) continue;
        add_error(*context,
                  "the bone \"" + std::string(model.bones[i].name) + "\" has no valid place",
                  "all numbers must be finite, and the rotation cannot be 0");
        return 0;
    }
    for (uint32_t i = 0; shapes != nullptr && i < shape_count; ++i) {
        if (std::isfinite(shapes[i])) continue;
        add_error(*context, "the weight of the blend shape \"" + std::string(model.shapes[i].name) +
                                "\" is not a number");
        return 0;
    }
    context->poses->write(entity_of(entity), bones, shapes);
    return 1;
}

int32_t animation_clip(kiln_context* context, kiln_entity entity, const char* animation,
                       kiln_clip* clip) {
    if (!usable(context) || clip == nullptr) return 0;
    if (context->poses->model(entity_of(entity)) == nullptr) return 0;
    const Result<kiln_clip> found = context->poses->clip(entity_of(entity), text_of(animation));
    if (!found.ok()) {
        context->errors.push_back(found.error());
        return 0;
    }
    *clip = found.value();
    return 1;
}

int32_t animation_sample(kiln_context* context, kiln_entity entity, const char* animation,
                         double seconds, kiln_transform* bones, uint32_t bone_count, float* shapes,
                         uint32_t shape_count) {
    kiln_clip clip;
    if (animation_clip(context, entity, animation, &clip) == 0) return 0;
    if (!fits(*context, entity, bones != nullptr, bone_count, shapes != nullptr, shape_count)) {
        return 0;
    }
    if (!std::isfinite(seconds)) {
        add_error(*context, "the time in an animation is not a number");
        return 0;
    }
    context->poses->read_at(entity_of(entity), text_of(animation), seconds, bones, shapes);
    return 1;
}

int32_t animation_playing(kiln_context* context, kiln_entity entity, kiln_playing* playing) {
    if (!usable(context) || playing == nullptr) return 0;
    return context->poses->playing(entity_of(entity), *playing) ? 1 : 0;
}

void mesh_surfaces(kiln_context* context, kiln_entity entity, const kiln_surface** surfaces,
                   uint32_t* count) {
    if (surfaces == nullptr || count == nullptr) return;
    *surfaces = nullptr;
    *count = 0;
    if (!usable(context)) return;
    Result<std::vector<MeshSurface>> found = context->poses->surfaces(entity_of(entity));
    if (!found.ok()) {
        context->errors.push_back(found.error());
        return;
    }
    // Another mesh may still be in use in the same call.
    MeshStorage& kept = *context->meshes.emplace_back(std::make_unique<MeshStorage>());
    kept.surfaces = std::move(found.value());
    for (const MeshSurface& one : kept.surfaces) {
        const bool moves = !one.bones.empty();
        kept.shown.push_back({one.name.c_str(), glm::value_ptr(one.points.front()),
                              static_cast<uint32_t>(one.points.size()), one.corners.data(),
                              static_cast<uint32_t>(one.corners.size()),
                              moves ? one.bones.data() : nullptr,
                              moves ? one.weights.data() : nullptr});
    }
    *surfaces = kept.shown.data();
    *count = static_cast<uint32_t>(kept.shown.size());
}

int32_t audio_playing(kiln_context* context, kiln_entity entity, kiln_sound* sound) {
    if (!usable(context) || sound == nullptr) return 0;
    if (!context->sounds->playing(entity_of(entity), *sound)) return 0;
    sound->clip = context->values.text(sound->clip).as.text;
    return 1;
}

int32_t audio_samples(kiln_context* context, uint64_t sound, int64_t first, float* samples,
                      uint32_t count) {
    if (!usable(context) || (samples == nullptr && count > 0)) return 0;
    // Far away from any sound, where numbers would no longer fit.
    constexpr int64_t kFar = int64_t{1} << 60;
    if (first > kFar || first < -kFar) first = -kFar;
    return context->sounds->samples(sound, first, samples, count) ? 1 : 0;
}

uint64_t audio_stream(kiln_context* context, kiln_entity entity, uint32_t rate, uint32_t channels) {
    if (!usable(context)) return 0;
    if (rate < Sounds::kMinRate || rate > Sounds::kMaxRate || channels < 1 || channels > 2) {
        add_error(*context,
                  "a sound with " + std::to_string(channels) + " channels and " +
                      std::to_string(rate) + " samples per second cannot be played",
                  "use 1 or 2 channels, and " + std::to_string(Sounds::kMinRate) + " to " +
                      std::to_string(Sounds::kMaxRate) + " samples per second");
        return 0;
    }
    const Result<uint64_t> started =
        context->sounds->stream(*context->world, entity_of(entity), rate, channels);
    if (started.ok()) return started.value();
    add_error(*context, started.error().message, started.error().hint);
    return 0;
}

int32_t audio_feed(kiln_context* context, uint64_t sound, const float* samples, uint32_t count) {
    if (!usable(context) || (samples == nullptr && count > 0)) return 0;
    return context->sounds->feed(sound, samples, count) ? 1 : 0;
}

int32_t audio_finish(kiln_context* context, uint64_t sound) {
    return usable(context) && context->sounds->finish(sound) ? 1 : 0;
}

// Reports numbers that would break the simulation for everything else in the game.
bool accept(kiln_context& context, bool good, const char* what, const char* hint) {
    if (!good) add_error(context, what, hint);
    return good;
}
constexpr const char* kFinite = "all numbers must be finite, and a rotation cannot be 0";

bool check(kiln_context& context, const kiln_solid& solid) {
    const auto positive = [](std::initializer_list<float> numbers) {
        return finite(numbers) &&
               std::all_of(numbers.begin(), numbers.end(), [](float n) { return n > 0.0f; });
    };
    bool good = false;
    switch (solid.shape) {
        case KILN_BOX:
            good = positive({solid.size[0], solid.size[1], solid.size[2]});
            break;
        case KILN_BALL:
            good = positive({solid.radius});
            break;
        case KILN_CAPSULE:
            good = positive({solid.radius, solid.height});
            break;
        case KILN_HULL:
            good = solid.points != nullptr && solid.point_count >= 4 &&
                   finite(std::span(solid.points, size_t{solid.point_count} * 3));
            break;
        default:
            break;
    }
    return accept(context, good, "a solid has no valid shape",
                  "use a kiln_solid_shape, with a size above 0, or with at least 4 points");
}
bool check(kiln_context& context, const kiln_motion& motion) {
    return accept(context,
                  finite(motion.position) && is_turn(motion.rotation) && finite(motion.velocity) &&
                      finite(motion.spin),
                  "the motion of a body is not valid", kFinite);
}
bool check(kiln_context& context, const kiln_handling& handling) {
    const float numbers[] = {handling.friction, handling.bounce, handling.damping,
                             handling.spin_damping};
    return accept(context,
                  std::isfinite(handling.gravity) && finite(numbers) &&
                      std::all_of(std::begin(numbers), std::end(numbers),
                                  [](float number) { return number >= 0.0f; }),
                  "the handling of a body is not valid",
                  "friction, bounce, and damping must be 0 or more, and all must be finite");
}
bool check(kiln_context& context, const kiln_drive& drive) {
    return accept(
        context,
        finite(drive.low) && finite(drive.high) && finite(drive.speed) && finite(drive.strength),
        "the drive of a joint is not valid", "all numbers must be finite");
}
bool check(kiln_context& context, const kiln_push& push) {
    return accept(context, finite(push.impulse) && finite(push.spin), "a push is not valid",
                  "all numbers must be finite");
}

glm::vec3 vector_of(const float* numbers) {
    return {numbers[0], numbers[1], numbers[2]};
}
glm::quat turn_of(const float* numbers) {
    return glm::normalize(glm::quat(numbers[3], numbers[0], numbers[1], numbers[2]));
}

uint64_t physics_body(kiln_context* context, kiln_entity entity) {
    return usable(context) ? context->bodies->body(entity_of(entity)) : 0;
}

uint64_t answer_number(kiln_context& context, const Result<uint64_t>& result) {
    if (result.ok()) return result.value();
    add_error(context, result.error().message, result.error().hint);
    return 0;
}

uint64_t physics_add_body(kiln_context* context, const kiln_body* body) {
    if (!usable(context) || body == nullptr) return 0;
    const auto above_zero = [](const float* numbers) {
        return numbers == nullptr || (numbers[0] > 0.0f && numbers[1] > 0.0f && numbers[2] > 0.0f);
    };
    const bool good = std::isfinite(body->mass) && body->mass >= 0.0f &&
                      (body->center == nullptr || finite(std::span(body->center, 3))) &&
                      (body->inertia == nullptr || finite(std::span(body->inertia, 3))) &&
                      above_zero(body->inertia);
    if (!check(*context, body->solid) || !check(*context, body->motion) ||
        !check(*context, body->handling) ||
        !accept(*context, good, "the mass of a body is not valid",
                "the mass must be 0 or more, inertia above 0, and all must be finite")) {
        return 0;
    }
    return answer_number(*context, context->bodies->add_body(*body));
}

int32_t physics_remove_body(kiln_context* context, uint64_t body) {
    return usable(context) && context->bodies->remove_body(body) ? 1 : 0;
}

int32_t physics_handle(kiln_context* context, uint64_t body, const kiln_handling* handling) {
    if (!usable(context) || handling == nullptr || !check(*context, *handling)) return 0;
    return context->bodies->handle(body, *handling) ? 1 : 0;
}

int32_t physics_facts(kiln_context* context, uint64_t body, kiln_body_facts* facts) {
    return usable(context) && facts != nullptr && context->bodies->facts(body, *facts) ? 1 : 0;
}

uint32_t physics_read(kiln_context* context, const uint64_t* bodies, kiln_motion* motions,
                      uint32_t count) {
    if (!usable(context) || bodies == nullptr || motions == nullptr) return 0;
    uint32_t there = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (context->bodies->read(bodies[i], motions[i])) ++there;
    }
    return there;
}

// Does something with each of many bodies or joints, or with none if any of it is not valid.
template <typename Item, typename Act>
uint32_t for_many(kiln_context* context, const uint64_t* numbers, const Item* items, uint32_t count,
                  Act&& act) {
    if (!usable(context) || numbers == nullptr || items == nullptr) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (!check(*context, items[i])) return 0;
    }
    uint32_t there = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (act(numbers[i], items[i])) ++there;
    }
    return there;
}

uint32_t physics_write(kiln_context* context, const uint64_t* bodies, const kiln_motion* motions,
                       uint32_t count) {
    return for_many(context, bodies, motions, count, [&](uint64_t body, const kiln_motion& motion) {
        return context->bodies->write(body, motion);
    });
}

uint32_t physics_push(kiln_context* context, const uint64_t* bodies, const kiln_push* pushes,
                      uint32_t count) {
    return for_many(context, bodies, pushes, count, [&](uint64_t body, const kiln_push& push) {
        return context->bodies->push(body, push);
    });
}

uint64_t physics_add_joint(kiln_context* context, const kiln_joint* joint) {
    if (!usable(context) || joint == nullptr || !check(*context, joint->drive)) return 0;
    if (!accept(*context,
                finite(joint->a_position) && is_turn(joint->a_rotation) &&
                    finite(joint->b_position) && is_turn(joint->b_rotation),
                "a joint has no valid place", kFinite)) {
        return 0;
    }
    return answer_number(*context, context->bodies->add_joint(*joint));
}

int32_t physics_remove_joint(kiln_context* context, uint64_t joint) {
    return usable(context) && context->bodies->remove_joint(joint) ? 1 : 0;
}

uint32_t physics_drive(kiln_context* context, const uint64_t* joints, const kiln_drive* drives,
                       uint32_t count) {
    return for_many(context, joints, drives, count, [&](uint64_t joint, const kiln_drive& drive) {
        return context->bodies->drive(joint, drive);
    });
}

int32_t physics_ignore(kiln_context* context, uint64_t a, uint64_t b, int32_t ignored) {
    return usable(context) && context->bodies->ignore(a, b, ignored != 0) ? 1 : 0;
}

void physics_contacts(kiln_context* context, uint64_t body, const kiln_contact** contacts,
                      uint32_t* count) {
    if (contacts == nullptr || count == nullptr) return;
    *contacts = nullptr;
    *count = 0;
    if (!usable(context)) return;
    const std::vector<kiln_contact>& found = context->bodies->contacts(body);
    *contacts = found.data();
    *count = static_cast<uint32_t>(found.size());
}

// Whether a filter can be read.
bool check(kiln_context& context, const kiln_filter* filter) {
    return accept(
        context, filter == nullptr || filter->ignored != nullptr || filter->ignored_count == 0,
        "a filter ignores entities, but has none", "set ignored, or an ignored_count of 0");
}

int32_t physics_ray(kiln_context* context, const float from[3], const float to[3],
                    const kiln_filter* filter, kiln_hit* hit) {
    if (!usable(context) || from == nullptr || to == nullptr || hit == nullptr) return 0;
    if (!check(*context, filter) ||
        !accept(*context, finite(std::span(from, 3)) && finite(std::span(to, 3)),
                "a ray is not valid", "all numbers must be finite")) {
        return 0;
    }
    return context->bodies->ray(vector_of(from), vector_of(to), filter, *hit) ? 1 : 0;
}

bool check_place(kiln_context& context, const kiln_solid& solid, const float* position,
                 const float* rotation, const kiln_filter* filter) {
    return check(context, solid) && check(context, filter) &&
           accept(context,
                  finite(std::span(position, 3)) && is_turn(std::span<const float, 4>(rotation, 4)),
                  "a solid has no valid place", kFinite);
}

int32_t physics_sweep(kiln_context* context, const kiln_solid* solid, const float position[3],
                      const float rotation[4], const float motion[3], const kiln_filter* filter,
                      kiln_hit* hit) {
    if (!usable(context) || solid == nullptr || position == nullptr || rotation == nullptr ||
        motion == nullptr || hit == nullptr ||
        !check_place(*context, *solid, position, rotation, filter) ||
        !accept(*context, finite(std::span(motion, 3)), "a sweep is not valid",
                "all numbers must be finite")) {
        return 0;
    }
    const Result<bool> result = context->bodies->sweep(
        *solid, vector_of(position), turn_of(rotation), vector_of(motion), filter, *hit);
    if (result.ok()) return result.value() ? 1 : 0;
    add_error(*context, result.error().message, result.error().hint);
    return 0;
}

int32_t physics_walk(kiln_context* context, const kiln_walk* walk, const kiln_filter* filter,
                     kiln_walked* walked) {
    if (!usable(context) || walk == nullptr || walked == nullptr) return 0;
    const float sizes[] = {walk->radius, walk->height, walk->steepest, walk->step};
    if (!accept(*context,
                finite(walk->position) && finite(walk->velocity) && finite(sizes) &&
                    walk->radius >= 0.05f && walk->height >= 2.0f * walk->radius &&
                    walk->step >= 0.0f,
                "a walk is not valid",
                "all numbers must be finite, the radius at least 0.05, and the height at least "
                "twice the radius")) {
        return 0;
    }
    *walked = context->bodies->walk(*walk, static_cast<float>(context->time.dt), filter);
    return 1;
}

void physics_overlap(kiln_context* context, const kiln_solid* solid, const float position[3],
                     const float rotation[4], const kiln_filter* filter, const kiln_hit** hits,
                     uint32_t* count) {
    if (hits == nullptr || count == nullptr) return;
    *hits = nullptr;
    *count = 0;
    if (!usable(context) || solid == nullptr || position == nullptr || rotation == nullptr ||
        !check_place(*context, *solid, position, rotation, filter)) {
        return;
    }
    Result<std::vector<kiln_hit>> result =
        context->bodies->overlap(*solid, vector_of(position), turn_of(rotation), filter);
    if (!result.ok()) {
        add_error(*context, result.error().message, result.error().hint);
        return;
    }
    std::vector<kiln_hit>& kept = context->values.hits();
    kept = std::move(result.value());
    *hits = kept.data();
    *count = static_cast<uint32_t>(kept.size());
}

int32_t inbox_post(kiln_inbox* inbox, uint32_t kind, const void* data, size_t size) {
    if (inbox == nullptr || (data == nullptr && size > 0)) return 0;
    kiln_inbox::Message message{kind, {}};
    if (size > kiln_inbox::kMaxBytes) return 0;
    if (size > 0) message.data.assign(static_cast<const char*>(data), size);
    // Empty messages need memory too.
    const size_t bytes = size + sizeof(message);
    const std::lock_guard lock(inbox->mutex);
    if (inbox->bytes + bytes > kiln_inbox::kMaxBytes) return 0;
    inbox->bytes += bytes;
    inbox->messages.push_back(std::move(message));
    return 1;
}

std::vector<kiln_inbox::Message> take_messages(kiln_inbox& inbox) {
    const std::lock_guard lock(inbox.mutex);
    inbox.bytes = 0;
    return std::exchange(inbox.messages, {});
}

// Reports what a call outside of a Lua function did wrong. It would go wrong again every tick, so
// the extension is not called any more.
void stop_after(kiln_context& context, Errors problems, Errors& errors) {
    for (Error& problem : problems) {
        context.failed = true;
        problem.message =
            "in the extension \"" + context.extension->name + "\", " + problem.message;
        errors.push_back(std::move(problem));
    }
}

constexpr const char* kMisuse =
    "a kiln_context was used on another thread, or outside of a call from Kiln";
constexpr const char* kMisuseHint = "use post() there, and receive() to do the work";

}  // namespace

void add_running_calls(kiln_core& core) {
    core.time = context_time;
    core.setting = context_setting;
    core.inbox = context_inbox;
    core.log = context_log;
    core.fail = context_fail;
    core.answer = context_answer;
    core.send = context_send;
    core.find = context_find;
    core.name = context_name;
    core.entities_with = context_entities_with;
    core.read = context_read;
    core.write = context_write;
    core.world_transform = context_world_transform;
    core.post = inbox_post;
}

const kiln_pose& pose_calls() {
    static const kiln_pose calls = {pose_model, pose_read, pose_write};
    return calls;
}

const kiln_animation& animation_calls() {
    static const kiln_animation calls = {animation_clip, animation_sample, animation_playing};
    return calls;
}

const kiln_mesh& mesh_calls() {
    static const kiln_mesh calls = {mesh_surfaces};
    return calls;
}

const kiln_audio& audio_calls() {
    static const kiln_audio calls = {audio_playing, audio_samples, audio_stream, audio_feed,
                                     audio_finish};
    return calls;
}

const kiln_physics& physics_calls() {
    static const kiln_physics calls = {physics_body,         physics_add_body, physics_remove_body,
                                       physics_handle,       physics_facts,    physics_read,
                                       physics_write,        physics_push,     physics_add_joint,
                                       physics_remove_joint, physics_drive,    physics_ignore,
                                       physics_contacts,     physics_ray,      physics_sweep,
                                       physics_walk,         physics_overlap};
    return calls;
}

RunningExtensions::RunningExtensions(std::shared_ptr<const Extensions> extensions, World& world,
                                     uint32_t seed)
    : extensions_(std::move(extensions)) {
    if (extensions_ == nullptr) return;
    for (const Extension& extension : extensions_->all()) {
        kiln_context& context = *contexts_.emplace_back(std::make_unique<kiln_context>());
        context.extension = &extension;
        context.world = &world;
        context.events = &events_;
        context.log = &log_;
        context.time.seed = seed;
    }
}

void RunningExtensions::connect(Poses& poses, Sounds& sounds, Bodies& bodies) {
    for (const auto& context : contexts_) {
        context->poses = &poses;
        context->sounds = &sounds;
        context->bodies = &bodies;
        if (context->extension->uses_physics) bodies.watch_contacts();
    }
}

RunningExtensions::~RunningExtensions() {
    if (!started_) return;
    for (auto context = contexts_.rbegin(); context != contexts_.rend(); ++context) {
        const kiln_description& calls = (*context)->extension->calls;
        if (calls.stop != nullptr) calls.stop((*context)->state);
    }
}

// Lets an extension use its context during one call, and collects its errors.
template <typename Call>
void RunningExtensions::enter(kiln_context& context, Errors& errors, Call&& call) {
    context.values.clear();
    context.meshes.clear();
    context.answer = {};
    context.thread = std::this_thread::get_id();
    context.active = true;
    call();
    context.active = false;
    if (context.misused.exchange(false)) add_error(context, kMisuse, kMisuseHint);
    for (Error& error : std::exchange(context.errors, {})) errors.push_back(std::move(error));
}

void RunningExtensions::run_steps(int32_t place, Errors& errors) {
    for (const auto& context : contexts_) {
        for (const Extension::Step& step : context->extension->steps) {
            if (step.place != place || context->failed) continue;
            Errors problems;
            enter(*context, problems, [&] { step.run(context->state, context.get()); });
            stop_after(*context, std::move(problems), errors);
        }
    }
}

void RunningExtensions::begin_tick(uint64_t tick, double seconds, double dt, Errors& errors) {
    const bool first = !std::exchange(started_, true);
    const bool new_scene = std::exchange(new_scene_, false);
    for (const auto& context : contexts_) {
        context->time.tick = tick;
        context->time.seconds = seconds;
        context->time.dt = dt;
    }
    const auto run = [&](kiln_context& context, auto&& call) {
        if (context.failed) return;
        Errors problems;
        enter(context, problems, call);
        stop_after(context, std::move(problems), errors);
    };
    for (const auto& context : contexts_) {
        const kiln_description& calls = context->extension->calls;
        if (first && calls.start != nullptr) {
            run(*context, [&] { context->state = calls.start(context.get()); });
        }
    }
    for (const auto& context : contexts_) {
        const kiln_description& calls = context->extension->calls;
        if (new_scene && calls.scene != nullptr) {
            run(*context, [&] { calls.scene(context->state, context.get()); });
        }
        for (const kiln_inbox::Message& message : take_messages(context->inbox)) {
            if (calls.receive == nullptr) continue;
            run(*context, [&] {
                calls.receive(context->state, context.get(), message.kind, message.data.data(),
                              message.data.size());
            });
        }
    }
    run_steps(KILN_START_OF_TICK, errors);
}

Result<kiln_value> RunningExtensions::call(size_t extension, size_t function,
                                           const std::vector<kiln_value>& given) {
    kiln_context& context = *contexts_[extension];
    const Extension::Function& found = context.extension->functions[function];
    if (!started_) return Error{found.name + " only works once the game has started"};
    if (context.failed) {
        return Error{"the extension \"" + context.extension->name +
                     "\" has stopped after an error"};
    }
    Errors errors;
    enter(context, errors, [&] {
        found.run(context.state, &context, given.data(), static_cast<uint32_t>(given.size()));
    });
    if (!errors.empty()) return errors.front();
    return context.answer;
}

ExtensionEvents RunningExtensions::take_events() {
    return std::exchange(events_, {});
}

std::vector<std::string> RunningExtensions::take_log() {
    return std::exchange(log_, {});
}

}  // namespace kiln
