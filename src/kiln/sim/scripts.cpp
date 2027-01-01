#include "kiln/sim/scripts.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <new>
#include <utility>

#include "kiln/core/text.h"
#include "kiln/scene/project.h"
#include "kiln/sim/lua_vec3.h"

namespace kiln {
namespace {

constexpr const char* kEntityType = "entity";
constexpr const char* kComponentType = "component";
constexpr const char* kEntityCache = "kiln.entities";
constexpr int kMaxInstructions = 50'000'000;
constexpr int kMaxDepth = 16;

struct Host {
    World* world = nullptr;
    Physics* physics = nullptr;
    Animations* animations = nullptr;
    ParticleSystem* particles = nullptr;
    Audio* audio = nullptr;
    const Input* input = nullptr;
    const Extensions* extensions = nullptr;
    RunningExtensions* running_extensions = nullptr;  // null without a game
    std::filesystem::path root;
    std::optional<SceneLoader> loader;
    std::string next_scene;
    bool quit = false;
    Json saved = Json::object();
    Messenger* messenger = nullptr;
    // Lua functions that wait for a message, by their number. True if they wait for only one.
    std::map<int, bool> waiting;
    bool saved_changed = false;
    std::map<uint64_t, int> environments;  // registry references, by packed entity
    std::vector<std::string> log;
    // Only set while a test runs.
    const std::function<void(Errors&)>* step = nullptr;
    Input* keys = nullptr;
};

struct ComponentRef {
    Entity entity;
    const ComponentType* type;
};

struct ScriptFunction {
    const char* name;
    const char* usage;
    const char* doc;
    lua_CFunction function;
};

uint64_t pack(Entity entity) {
    return uint64_t{entity.generation} << 32 | entity.index;
}

Host& host(lua_State* lua) {
    return **static_cast<Host**>(lua_getextraspace(lua));
}

void* allocate(void*, void* block, size_t, size_t size) {
    if (size == 0) {
        std::free(block);
        return nullptr;
    }
    return std::realloc(block, size);
}

// Lua is compiled as C++, so lua_error throws and destructors run.
// The error points at the running script: level 1 from a C function, and level 0 from a hook.
[[noreturn]] void fail(lua_State* lua, const std::string& message, int level = 1) {
    luaL_where(lua, level);
    lua_pushlstring(lua, message.data(), message.size());
    lua_concat(lua, 2);
    lua_error(lua);
    std::abort();
}

void push_entity(lua_State* lua, Entity entity) {
    // The same entity is always the same Lua value, so it can be compared and used as a table key.
    luaL_getsubtable(lua, LUA_REGISTRYINDEX, kEntityCache);
    const lua_Integer key = static_cast<lua_Integer>(pack(entity));
    if (lua_rawgeti(lua, -1, key) == LUA_TNIL) {
        lua_pop(lua, 1);
        new (lua_newuserdatauv(lua, sizeof(Entity), 0)) Entity(entity);
        luaL_setmetatable(lua, kEntityType);
        lua_pushvalue(lua, -1);
        lua_rawseti(lua, -3, key);
    }
    lua_remove(lua, -2);
}

Entity check_entity(lua_State* lua, int index) {
    const Entity entity = *static_cast<Entity*>(luaL_checkudata(lua, index, kEntityType));
    if (!host(lua).world->alive(entity)) {
        fail(lua, "this entity was destroyed (check entity.alive first)");
    }
    return entity;
}

void push_json(lua_State* lua, const Json& value, bool vector) {
    if (vector) {
        push_vec3(lua, {value[0].get<float>(), value[1].get<float>(), value[2].get<float>()});
    } else if (value.is_boolean()) {
        lua_pushboolean(lua, value.get<bool>());
    } else if (value.is_number_integer()) {
        lua_pushinteger(lua, value.get<lua_Integer>());
    } else if (value.is_number()) {
        lua_pushnumber(lua, value.get<lua_Number>());
    } else if (value.is_string()) {
        const std::string& text = value.get_ref<const std::string&>();
        lua_pushlstring(lua, text.data(), text.size());
    } else {
        lua_createtable(lua, 0, 0);
        lua_Integer index = 0;
        for (const auto& item : value.items()) {
            push_json(lua, item.value(), false);
            if (value.is_array()) {
                lua_rawseti(lua, -2, ++index);
            } else {
                lua_setfield(lua, -2, item.key().c_str());
            }
        }
    }
}

Json to_json(lua_State* lua, int index, int depth = 0) {
    index = lua_absindex(lua, index);
    if (depth > kMaxDepth) fail(lua, "this table is nested too deeply");
    if (const glm::vec3* vector = to_vec3(lua, index))
        return ValueTraits<glm::vec3>::write(*vector);
    if (const void* entity = luaL_testudata(lua, index, kEntityType)) {
        const Entity found = *static_cast<const Entity*>(entity);
        return host(lua).world->alive(found) ? Json(host(lua).world->name(found)) : Json();
    }
    switch (lua_type(lua, index)) {
        case LUA_TBOOLEAN:
            return lua_toboolean(lua, index) != 0;
        case LUA_TNUMBER:
            if (lua_isinteger(lua, index)) return lua_tointeger(lua, index);
            return lua_tonumber(lua, index);
        case LUA_TSTRING:
            // It could be data from a network, and JSON cannot have that.
            return clean_utf8(lua_tostring(lua, index));
        case LUA_TTABLE:
            break;
        default:
            fail(lua,
                 std::string("cannot use a ") + luaL_typename(lua, index) + " as a value here");
    }
    if (lua_rawlen(lua, index) > 0) {
        Json array = Json::array();
        for (lua_Integer i = 1; lua_rawgeti(lua, index, i) != LUA_TNIL; ++i) {
            array.push_back(to_json(lua, -1, depth + 1));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        return array;
    }
    std::map<std::string, Json> sorted;
    for (lua_pushnil(lua); lua_next(lua, index) != 0; lua_pop(lua, 1)) {
        if (lua_type(lua, -2) != LUA_TSTRING) fail(lua, "table keys must be strings here");
        sorted[lua_tostring(lua, -2)] = to_json(lua, -1, depth + 1);
    }
    Json object = Json::object();
    for (auto& [key, value] : sorted) object[key] = std::move(value);
    return object;
}

void set_field(lua_State* lua, const ComponentType& type, void* component, const std::string& name,
               const Json& value) {
    const Field* field = type.layout.find(name);
    if (field == nullptr) {
        fail(lua, type.layout.name + " has no field \"" + name + "\" (" +
                      suggest(name, type.layout.field_names()) + ")");
    }
    const std::string problem = field->read(component, value);
    if (!problem.empty()) {
        fail(lua, type.layout.name + "." + name + " " + problem + ", got " + value.dump());
    }
}

const ComponentType& check_component(lua_State* lua, const std::string& name) {
    const World& world = *host(lua).world;
    const ComponentType* type = world.find_component_type(name);
    if (type == nullptr) {
        fail(lua, "there is no component \"" + name + "\" (" +
                      suggest(name, world.component_names()) + ")");
    }
    return *type;
}

void add_component(lua_State* lua, Entity entity, const std::string& name, const Json& fields) {
    const ComponentType& type = check_component(lua, name);
    if (!fields.is_object() && !(fields.is_array() && fields.empty())) {
        fail(lua, name + " needs a table of fields, for example {}");
    }
    void* component = host(lua).world->add(type, entity);
    for (const auto& item : fields.items())
        set_field(lua, type, component, item.key(), item.value());
}

// Values for extensions. Unlike JSON, they can hold entities and any data.

kiln_value to_value(lua_State* lua, int index, ValueStore& store, int depth = 0) {
    index = lua_absindex(lua, index);
    if (depth > kMaxDepth) fail(lua, "this table is nested too deeply");
    kiln_value value{};
    if (const glm::vec3* vector = to_vec3(lua, index)) {
        value.type = KILN_VECTOR;
        for (int i = 0; i < 3; ++i) value.as.vector[i] = (*vector)[i];
        return value;
    }
    if (const void* userdata = luaL_testudata(lua, index, kEntityType)) {
        const Entity entity = *static_cast<const Entity*>(userdata);
        value.type = KILN_ENTITY;
        value.as.entity = {entity.index, entity.generation};
        return value;
    }
    switch (lua_type(lua, index)) {
        case LUA_TNONE:
        case LUA_TNIL:
            return value;
        case LUA_TBOOLEAN:
            value.type = KILN_TRUTH;
            value.as.truth = lua_toboolean(lua, index);
            return value;
        case LUA_TNUMBER:
            value.type = KILN_NUMBER;
            value.as.number = lua_tonumber(lua, index);
            return value;
        case LUA_TSTRING: {
            size_t size = 0;
            const char* text = lua_tolstring(lua, index, &size);
            return store.text({text, size});
        }
        case LUA_TTABLE:
            break;
        default:
            fail(lua,
                 std::string("cannot pass a ") + luaL_typename(lua, index) + " to an extension");
    }
    if (const lua_Unsigned length = lua_rawlen(lua, index); length > 0) {
        kiln_value* items = store.items(length);
        for (lua_Unsigned i = 0; i < length; ++i) {
            lua_rawgeti(lua, index, static_cast<lua_Integer>(i) + 1);
            items[i] = to_value(lua, -1, store, depth + 1);
            lua_pop(lua, 1);
        }
        value.type = KILN_LIST;
        value.count = static_cast<uint32_t>(length);
        value.as.items = items;
        return value;
    }
    // Sorted, because the order in Lua could be another one in the next run.
    std::map<std::string, kiln_value> sorted;
    for (lua_pushnil(lua); lua_next(lua, index) != 0; lua_pop(lua, 1)) {
        if (lua_type(lua, -2) != LUA_TSTRING) fail(lua, "table keys must be strings here");
        sorted[lua_tostring(lua, -2)] = to_value(lua, -1, store, depth + 1);
    }
    kiln_entry* entries = store.entries(sorted.size());
    value.type = KILN_TABLE;
    value.count = static_cast<uint32_t>(sorted.size());
    value.as.entries = entries;
    for (const auto& [key, item] : sorted) *entries++ = {store.text(key).as.text, item};
    return value;
}

void push_value(lua_State* lua, const kiln_value& value) {
    luaL_checkstack(lua, 4, "a value of an extension is nested too deeply");
    switch (value.type) {
        case KILN_TRUTH:
            lua_pushboolean(lua, value.as.truth != 0 ? 1 : 0);
            break;
        case KILN_NUMBER:
            // Whole numbers look and work like those that scripts write themselves.
            if (constexpr double kExactIntegers = 9007199254740992.0;
                std::abs(value.as.number) <= kExactIntegers &&
                std::trunc(value.as.number) == value.as.number) {
                lua_pushinteger(lua, static_cast<lua_Integer>(value.as.number));
            } else {
                lua_pushnumber(lua, value.as.number);
            }
            break;
        case KILN_TEXT:
            lua_pushlstring(lua, value.as.text, value.count);
            break;
        case KILN_VECTOR:
            push_vec3(lua, {value.as.vector[0], value.as.vector[1], value.as.vector[2]});
            break;
        case KILN_ENTITY:
            push_entity(lua, {value.as.entity.index, value.as.entity.generation});
            break;
        case KILN_LIST:
            lua_createtable(lua, static_cast<int>(value.count), 0);
            for (uint32_t i = 0; i < value.count; ++i) {
                push_value(lua, value.as.items[i]);
                lua_rawseti(lua, -2, static_cast<lua_Integer>(i) + 1);
            }
            break;
        case KILN_TABLE:
            lua_createtable(lua, 0, static_cast<int>(value.count));
            for (uint32_t i = 0; i < value.count; ++i) {
                push_value(lua, value.as.entries[i].value);
                lua_setfield(lua, -2, value.as.entries[i].name);
            }
            break;
        default:
            lua_pushnil(lua);
    }
}

// The function of an extension that its upvalues stand for.
int call_extension(lua_State* lua) {
    const auto extension = static_cast<size_t>(lua_tointeger(lua, lua_upvalueindex(1)));
    const auto function = static_cast<size_t>(lua_tointeger(lua, lua_upvalueindex(2)));
    RunningExtensions* running = host(lua).running_extensions;
    if (running == nullptr) fail(lua, "extensions only work in a game");
    ValueStore store;
    std::vector<kiln_value> arguments;
    for (int i = 1; i <= lua_gettop(lua); ++i) arguments.push_back(to_value(lua, i, store));
    const Result<kiln_value> answer = running->call(extension, function, arguments);
    if (!answer.ok()) {
        const Error& error = answer.error();
        fail(lua, error.message + (error.hint.empty() ? "" : " (" + error.hint + ")"));
    }
    push_value(lua, answer.value());
    return 1;
}

// Entity methods.

int entity_destroy(lua_State* lua) {
    host(lua).world->destroy(check_entity(lua, 1));
    return 0;
}
int entity_add(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    const std::string name = luaL_checkstring(lua, 2);
    add_component(lua, entity, name, lua_isnoneornil(lua, 3) ? Json::object() : to_json(lua, 3));
    return 0;
}
int entity_remove(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    host(lua).world->remove(check_component(lua, luaL_checkstring(lua, 2)), entity);
    return 0;
}
int entity_velocity(lua_State* lua) {
    push_vec3(lua, host(lua).physics->velocity(check_entity(lua, 1)));
    return 1;
}
int entity_set_velocity(lua_State* lua) {
    host(lua).physics->set_velocity(check_entity(lua, 1), check_vec3(lua, 2));
    return 0;
}
int entity_push(lua_State* lua) {
    std::optional<glm::vec3> point;
    if (!lua_isnoneornil(lua, 3)) point = check_vec3(lua, 3);
    host(lua).physics->push(check_entity(lua, 1), check_vec3(lua, 2), point);
    return 0;
}
int entity_spin(lua_State* lua) {
    host(lua).physics->spin(check_entity(lua, 1), check_vec3(lua, 2));
    return 0;
}
int entity_angular_velocity(lua_State* lua) {
    push_vec3(lua, host(lua).physics->angular_velocity(check_entity(lua, 1)));
    return 1;
}
int entity_set_angular_velocity(lua_State* lua) {
    host(lua).physics->set_angular_velocity(check_entity(lua, 1), check_vec3(lua, 2));
    return 0;
}
int entity_vehicle_state(lua_State* lua) {
    const auto state = host(lua).physics->vehicle(check_entity(lua, 1));
    if (!state) {
        lua_pushnil(lua);
        return 1;
    }
    lua_createtable(lua, 0, 4);
    lua_pushnumber(lua, static_cast<lua_Number>(state->speed));
    lua_setfield(lua, -2, "speed");
    lua_pushnumber(lua, static_cast<lua_Number>(state->rpm));
    lua_setfield(lua, -2, "rpm");
    lua_pushinteger(lua, state->gear);
    lua_setfield(lua, -2, "gear");
    lua_createtable(lua, static_cast<int>(state->wheels.size()), 0);
    lua_Integer index = 0;
    for (const VehicleState::WheelState& wheel : state->wheels) {
        lua_createtable(lua, 0, 3);
        push_entity(lua, wheel.entity);
        lua_setfield(lua, -2, "entity");
        if (host(lua).world->alive(wheel.ground)) {
            push_entity(lua, wheel.ground);
            lua_setfield(lua, -2, "ground");
        }
        lua_pushnumber(lua, static_cast<lua_Number>(wheel.slip));
        lua_setfield(lua, -2, "slip");
        lua_rawseti(lua, -2, ++index);
    }
    lua_setfield(lua, -2, "wheels");
    return 1;
}
int entity_joint_state(lua_State* lua) {
    const auto state = host(lua).physics->joint(check_entity(lua, 1));
    if (!state) {
        lua_pushnil(lua);
        return 1;
    }
    lua_createtable(lua, 0, 2);
    lua_pushnumber(lua, static_cast<lua_Number>(state->position));
    lua_setfield(lua, -2, "position");
    lua_pushnumber(lua, static_cast<lua_Number>(state->speed));
    lua_setfield(lua, -2, "speed");
    return 1;
}
int entity_animate(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    Animator* animator = host(lua).world->get<Animator>(entity);
    if (animator == nullptr) fail(lua, "the entity has no animator component");
    animator->animation = luaL_checkstring(lua, 2);
    host(lua).animations->restart(entity);
    return 0;
}
int entity_emit(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    if (host(lua).world->get<Particles>(entity) == nullptr) {
        fail(lua, "the entity has no particles component");
    }
    host(lua).particles->emit(entity, static_cast<int>(luaL_checkinteger(lua, 2)));
    return 0;
}
int entity_animation_time(lua_State* lua) {
    lua_pushnumber(lua, static_cast<lua_Number>(host(lua).animations->time(check_entity(lua, 1))));
    return 1;
}
int entity_bone_position(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    const std::string bone = luaL_checkstring(lua, 2);
    const auto position = host(lua).animations->bone_position(entity, bone);
    if (!position) {
        const std::vector<std::string> bones = host(lua).animations->bones(entity);
        // Bones only move once the first tick has ended.
        if (bones.empty()) {
            push_vec3(lua, glm::vec3(host(lua).world->world_matrix(entity)[3]));
            return 1;
        }
        fail(lua, "there is no bone \"" + bone + "\" (" + suggest(bone, bones) + ")");
    }
    push_vec3(lua, *position);
    return 1;
}
int entity_to_world(lua_State* lua) {
    const glm::mat4 matrix = host(lua).world->world_matrix(check_entity(lua, 1));
    push_vec3(lua, glm::vec3(matrix * glm::vec4(check_vec3(lua, 2), 1.0f)));
    return 1;
}
int entity_to_local(lua_State* lua) {
    const glm::mat4 matrix = host(lua).world->world_matrix(check_entity(lua, 1));
    push_vec3(lua, glm::vec3(glm::inverse(matrix) * glm::vec4(check_vec3(lua, 2), 1.0f)));
    return 1;
}
// One axis of the entity in the world, with length 1.
int push_axis(lua_State* lua, int axis, float sign) {
    const glm::vec3 direction(host(lua).world->world_matrix(check_entity(lua, 1))[axis]);
    const float length = glm::length(direction);
    push_vec3(lua, length > 0.0f ? direction * (sign / length) : glm::vec3(0.0f));
    return 1;
}
int entity_right(lua_State* lua) {
    return push_axis(lua, 0, 1.0f);
}
int entity_up(lua_State* lua) {
    return push_axis(lua, 1, 1.0f);
}
int entity_forward(lua_State* lua) {
    return push_axis(lua, 2, -1.0f);
}
int entity_look_at(lua_State* lua) {
    World& world = *host(lua).world;
    const Entity entity = check_entity(lua, 1);
    const glm::vec3 target = check_vec3(lua, 2);
    const glm::vec3 up = lua_isnoneornil(lua, 3) ? glm::vec3(0, 1, 0) : check_vec3(lua, 3);
    const glm::vec3 direction = target - glm::vec3(world.world_matrix(entity)[3]);
    if (glm::length(direction) < 1e-6f) return 0;
    const glm::vec3 back = -glm::normalize(direction);
    glm::vec3 right = glm::cross(up, back);
    // Straight up or down, any direction will do for the sides.
    if (glm::length(right) < 1e-4f) right = glm::cross(glm::vec3(0, 0, 1), back);
    if (glm::length(right) < 1e-4f) right = glm::vec3(1, 0, 0);
    right = glm::normalize(right);
    glm::quat rotation = glm::quat_cast(glm::mat3(right, glm::cross(back, right), back));
    if (const Entity parent = world.parent(entity); world.alive(parent)) {
        glm::mat3 above(world.world_matrix(parent));
        for (int i = 0; i < 3; ++i) above[i] = glm::normalize(above[i]);
        rotation = glm::inverse(glm::quat_cast(above)) * rotation;
    }
    world.add<Transform>(entity).rotation = to_degrees(rotation);
    return 0;
}
int entity_child(lua_State* lua) {
    const World& world = *host(lua).world;
    const Entity entity = check_entity(lua, 1);
    const std::string name = world.name(entity) + "/" + luaL_checkstring(lua, 2);
    const Entity child = world.find(name);
    if (!world.alive(child)) {
        fail(lua, "there is no entity \"" + name + "\" (" + suggest(name, world.names()) + ")");
    }
    push_entity(lua, child);
    return 1;
}
int entity_call(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    const std::string name = luaL_checkstring(lua, 2);
    const auto found = host(lua).environments.find(pack(entity));
    if (found == host(lua).environments.end()) {
        fail(lua, "\"" + host(lua).world->name(entity) + "\" has no running script");
    }
    lua_rawgeti(lua, LUA_REGISTRYINDEX, found->second);
    if (lua_getfield(lua, -1, name.c_str()) != LUA_TFUNCTION) {
        fail(lua, "the script of \"" + host(lua).world->name(entity) + "\" has no function \"" +
                      name + "\"");
    }
    lua_replace(lua, 2);
    lua_pop(lua, 1);
    lua_call(lua, lua_gettop(lua) - 2, LUA_MULTRET);
    return lua_gettop(lua) - 1;
}

constexpr ScriptFunction kEntityMethods[] = {
    {"destroy", "entity:destroy()", "Remove the entity and its children", entity_destroy},
    {"add", "entity:add(component, {fields})",
     "Add a component, or change the given fields if it exists", entity_add},
    {"remove", "entity:remove(component)", "Remove a component", entity_remove},
    {"velocity", "entity:velocity() -> vec3", "Speed of a moving body in meters per second",
     entity_velocity},
    {"set_velocity", "entity:set_velocity(vec3)", "Set the speed of a moving body",
     entity_set_velocity},
    {"push", "entity:push(vec3, point)",
     "Apply an impulse in newton-seconds to a dynamic body, at its center of mass or at a point in "
     "the world",
     entity_push},
    {"spin", "entity:spin(vec3)", "Apply a turning impulse around the world axes to a dynamic body",
     entity_spin},
    {"angular_velocity", "entity:angular_velocity() -> vec3",
     "Turning speed of a moving body around the world axes, in radians per second",
     entity_angular_velocity},
    {"set_angular_velocity", "entity:set_angular_velocity(vec3)",
     "Set the turning speed of a moving body", entity_set_angular_velocity},
    {"vehicle_state",
     "entity:vehicle_state() -> {speed, rpm, gear, wheels = {{entity, ground, slip}}} or nil",
     "What a vehicle is doing. Speed is forward in meters per second, gear -1 is reverse, ground "
     "is "
     "what the wheel touches or nil, and slip is how fast the tire slides over it",
     entity_vehicle_state},
    {"joint_state", "entity:joint_state() -> {position, speed} or nil",
     "Where a hinge or slide is, in degrees or meters from where it started, and how fast it moves",
     entity_joint_state},
    {"animate", "entity:animate(animation)",
     "Play an animation from its beginning, even if it is already playing. Fades like setting "
     "animator.animation",
     entity_animate},
    {"emit", "entity:emit(count)",
     "Make this many particles at once, also while its particles are not emitting", entity_emit},
    {"animation_time", "entity:animation_time() -> number",
     "Seconds since its animation started or repeated", entity_animation_time},
    {"bone_position", "entity:bone_position(name) -> vec3",
     "Where a bone of its mesh was in the world at the end of the last tick", entity_bone_position},
    {"forward", "entity:forward() -> vec3", "The direction it faces in the world (its -Z)",
     entity_forward},
    {"right", "entity:right() -> vec3", "The direction to its right in the world", entity_right},
    {"up", "entity:up() -> vec3", "Its up direction in the world", entity_up},
    {"to_world", "entity:to_world(vec3) -> vec3",
     "Turn a position relative to it into one in the world", entity_to_world},
    {"to_local", "entity:to_local(vec3) -> vec3",
     "Turn a position in the world into one relative to it", entity_to_local},
    {"look_at", "entity:look_at(point, up)", "Turn it to face a point in the world. Up is optional",
     entity_look_at},
    {"child", "entity:child(name) -> entity",
     "An entity that came with this one from its prefab. The same as world.find(entity.name .. "
     "\"/\" "
     ".. name), but raises an error if there is none",
     entity_child},
    {"call", "entity:call(function_name, ...) -> results",
     "Call a function defined in another entity's script", entity_call},
};

int entity_index(lua_State* lua) {
    const Entity entity = *static_cast<Entity*>(luaL_checkudata(lua, 1, kEntityType));
    const std::string key = luaL_checkstring(lua, 2);
    World& world = *host(lua).world;
    if (key == "alive") {
        lua_pushboolean(lua, world.alive(entity));
        return 1;
    }
    check_entity(lua, 1);
    if (key == "name") {
        lua_pushstring(lua, world.name(entity).c_str());
        return 1;
    }
    if (key == "parent") {
        const Entity parent = world.parent(entity);
        if (!world.alive(parent)) return 0;
        push_entity(lua, parent);
        return 1;
    }
    if (key == "world_position") {
        push_vec3(lua, glm::vec3(world.world_matrix(entity)[3]));
        return 1;
    }
    std::vector<std::string> names = {"name", "parent", "alive", "world_position"};
    for (const ScriptFunction& method : kEntityMethods) {
        names.emplace_back(method.name);
        if (key == method.name) {
            lua_pushcfunction(lua, method.function);
            return 1;
        }
    }
    const ComponentType* type = world.find_component_type(key);
    if (type == nullptr) {
        const std::vector<std::string> components = world.component_names();
        names.insert(names.end(), components.begin(), components.end());
        fail(lua, "entities have no \"" + key + "\" (" + suggest(key, names) + ")");
    }
    if (world.get(*type, entity) == nullptr) return 0;
    new (lua_newuserdatauv(lua, sizeof(ComponentRef), 0)) ComponentRef{entity, type};
    luaL_setmetatable(lua, kComponentType);
    return 1;
}

int entity_new_index(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    const std::string key = luaL_checkstring(lua, 2);
    if (key != "parent") {
        fail(lua, "cannot assign entity." + key +
                      " (set a component's field instead, or use entity:add)");
    }
    const Entity parent = lua_isnil(lua, 3) ? Entity{} : check_entity(lua, 3);
    if (!host(lua).world->set_parent(entity, parent)) {
        fail(lua, "an entity cannot be below itself in the hierarchy");
    }
    return 0;
}

int entity_to_string(lua_State* lua) {
    const Entity entity = *static_cast<Entity*>(luaL_checkudata(lua, 1, kEntityType));
    const World& world = *host(lua).world;
    const std::string text =
        world.alive(entity) ? "entity \"" + world.name(entity) + "\"" : "destroyed entity";
    lua_pushstring(lua, text.c_str());
    return 1;
}

// Components.

void* check_component_ref(lua_State* lua, const ComponentRef*& ref) {
    ref = static_cast<ComponentRef*>(luaL_checkudata(lua, 1, kComponentType));
    void* component = host(lua).world->get(*ref->type, ref->entity);
    if (component == nullptr) fail(lua, "this " + ref->type->layout.name + " no longer exists");
    return component;
}

int component_index(lua_State* lua) {
    const ComponentRef* ref = nullptr;
    const void* component = check_component_ref(lua, ref);
    const std::string key = luaL_checkstring(lua, 2);
    const Field* field = ref->type->layout.find(key);
    if (field == nullptr) {
        fail(lua, ref->type->layout.name + " has no field \"" + key + "\" (" +
                      suggest(key, ref->type->layout.field_names()) + ")");
    }
    push_json(lua, field->write(component), field->type == ValueTraits<glm::vec3>::kName);
    return 1;
}

int component_new_index(lua_State* lua) {
    const ComponentRef* ref = nullptr;
    void* component = check_component_ref(lua, ref);
    set_field(lua, *ref->type, component, luaL_checkstring(lua, 2), to_json(lua, 3));
    return 0;
}

// Global functions.

int world_find(lua_State* lua) {
    const Entity entity = host(lua).world->find(luaL_checkstring(lua, 1));
    if (!host(lua).world->alive(entity)) {
        lua_pushnil(lua);
        return 1;
    }
    push_entity(lua, entity);
    return 1;
}
int world_spawn(lua_State* lua) {
    const std::string name = luaL_checkstring(lua, 1);
    Json components = lua_isnoneornil(lua, 2) ? Json::object() : to_json(lua, 2);
    World& world = *host(lua).world;
    Entity parent;
    if (components.is_object() && components.contains("parent")) {
        const Json wanted = components["parent"];
        components.erase("parent");
        if (wanted.is_string()) parent = world.find(wanted.get<std::string>());
        if (!world.alive(parent)) {
            fail(lua,
                 "there is no parent " + wanted.dump() + " (" +
                     suggest(wanted.is_string() ? wanted.get<std::string>() : "", world.names()) +
                     ")");
        }
    }
    if (components.is_object() && components.contains("prefab")) {
        const Json path = components["prefab"];
        if (!path.is_string()) fail(lua, "prefab must be the path of a file");
        if (world.alive(world.find(name))) {
            fail(lua, "the entity name \"" + name + "\" is already used");
        }
        components.erase("prefab");
        Errors errors;
        const Entity entity =
            host(lua).loader->spawn(world, name, path.get<std::string>(), components, errors);
        if (!errors.empty()) {
            const Error& error = errors.front();
            world.destroy(entity);
            const std::string where =
                error.file.empty() ? "" : error.file + ":" + std::to_string(error.line) + ": ";
            fail(lua, where + error.message + (error.hint.empty() ? "" : " (" + error.hint + ")"));
        }
        world.set_parent(entity, parent);
        push_entity(lua, entity);
        return 1;
    }
    const Result<Entity> entity = world.create(name);
    if (!entity.ok()) fail(lua, entity.error().message);
    for (const auto& item : components.items()) {
        add_component(lua, entity.value(), item.key(), item.value());
    }
    world.set_parent(entity.value(), parent);
    push_entity(lua, entity.value());
    return 1;
}
int world_load_scene(lua_State* lua) {
    const std::string path = luaL_checkstring(lua, 1);
    if (!path.ends_with(kSceneSuffix) || !std::filesystem::is_regular_file(host(lua).root / path)) {
        fail(lua, "there is no scene \"" + path + "\" (" +
                      suggest(path, files_with_suffix(host(lua).root, kSceneSuffix)) + ")");
    }
    host(lua).next_scene = path;
    return 0;
}
int world_cut(lua_State* lua) {
    host(lua).world->cut();
    return 0;
}
int world_quit(lua_State* lua) {
    host(lua).quit = true;
    return 0;
}
constexpr ScriptFunction kWorldFunctions[] = {
    {"find", "world.find(name) -> entity or nil", "Find an entity by name", world_find},
    {"spawn", "world.spawn(name, {component = {fields}}) -> entity",
     "Create an entity. The name must be unused. With prefab = \"file.prefab.json\" among the "
     "components, it starts as a copy of that file, and the others only list what is different. "
     "parent can be an entity or its name",
     world_spawn},
    {"load_scene", "world.load_scene(path)",
     "At the end of this tick, replace all entities by those of another scene. The shared table "
     "keeps its values",
     world_load_scene},
    {"cut", "world.cut()",
     "Cut to another view, as in films: call it in the tick in which you move the camera "
     "somewhere else or change a lot at once. Nothing glides over or shines through from before",
     world_cut},
    {"quit", "world.quit()", "End the game after this tick, and close its window", world_quit},
};

// A key or an axis that exists, or an action of the project.
std::string check_input_name(lua_State* lua) {
    const std::string name = luaL_checkstring(lua, 1);
    const Input& input = *host(lua).input;
    if (!input.is_name(name)) {
        fail(lua,
             "there is no key or action \"" + name + "\" (" + suggest(name, input.names()) + ")");
    }
    return name;
}
int input_typing(lua_State* lua) {
    lua_pushboolean(lua, host(lua).input->typing() ? 1 : 0);
    return 1;
}
int input_value(lua_State* lua) {
    lua_pushnumber(lua, static_cast<lua_Number>(host(lua).input->value(check_input_name(lua))));
    return 1;
}
int input_connected(lua_State* lua) {
    const lua_Integer pad = luaL_checkinteger(lua, 1);
    lua_pushboolean(lua, pad >= 1 && pad <= kMaxGamepads &&
                             host(lua).input->connected(static_cast<int>(pad) - 1));
    return 1;
}
int input_down(lua_State* lua) {
    lua_pushboolean(lua, host(lua).input->down(check_input_name(lua)));
    return 1;
}
int input_pressed(lua_State* lua) {
    lua_pushboolean(lua, host(lua).input->pressed(check_input_name(lua)));
    return 1;
}
int input_released(lua_State* lua) {
    lua_pushboolean(lua, host(lua).input->released(check_input_name(lua)));
    return 1;
}
int input_mouse(lua_State* lua) {
    const glm::vec2 mouse = host(lua).input->mouse();
    lua_pushnumber(lua, static_cast<lua_Number>(mouse.x));
    lua_pushnumber(lua, static_cast<lua_Number>(mouse.y));
    return 2;
}
int input_mouse_ray(lua_State* lua) {
    const World& world = *host(lua).world;
    const Entity camera = main_camera(world);
    if (!world.alive(camera)) return 0;
    const glm::vec2 screen = host(lua).input->screen();
    // From the middle, with up as positive, and 1 at the top.
    const glm::vec2 at =
        (host(lua).input->mouse() - screen * 0.5f) / (screen.y * 0.5f) * glm::vec2(1, -1);
    const float reach = std::tan(glm::radians(world.get<Camera>(camera)->fov) * 0.5f);
    const glm::mat4 view = world.world_matrix(camera);
    push_vec3(lua, glm::vec3(view[3]));
    push_vec3(lua, glm::normalize(glm::mat3(view) * glm::vec3(at * reach, -1.0f)));
    return 2;
}
constexpr ScriptFunction kInputFunctions[] = {
    {"mouse", "input.mouse() -> x, y", "Mouse position in screen pixels from the top left corner",
     input_mouse},
    {"mouse_ray", "input.mouse_ray() -> origin, direction",
     "The line from the camera through the mouse, for physics.raycast. Finds what the player "
     "points at. nil without a camera",
     input_mouse_ray},
    {"down", "input.down(name) -> bool", "Whether a key, button, or action is held", input_down},
    {"pressed", "input.pressed(name) -> bool", "Whether it went down this tick", input_pressed},
    {"released", "input.released(name) -> bool", "Whether it went up this tick", input_released},
    {"value", "input.value(name) -> number",
     "Position of an axis or action from -1 to 1. Right and up are positive, and triggers go from "
     "0 "
     "to 1. Keys are 0 or 1",
     input_value},
    {"typing", "input.typing() -> bool",
     "Whether the player is writing into a text_input, so letters should not move anything",
     input_typing},
    {"connected", "input.connected(number) -> bool", "Whether gamepad 1 to 4 is plugged in",
     input_connected},
};

int physics_raycast(lua_State* lua) {
    const float distance = static_cast<float>(luaL_optnumber(lua, 3, 1000.0));
    const Entity ignored = lua_isnoneornil(lua, 4) ? Entity{} : check_entity(lua, 4);
    const auto hit =
        host(lua).physics->raycast(check_vec3(lua, 1), check_vec3(lua, 2), distance, ignored);
    if (!hit || !host(lua).world->alive(hit->entity)) {
        lua_pushnil(lua);
        return 1;
    }
    lua_createtable(lua, 0, 3);
    push_entity(lua, hit->entity);
    lua_setfield(lua, -2, "entity");
    push_vec3(lua, hit->point);
    lua_setfield(lua, -2, "point");
    push_vec3(lua, hit->normal);
    lua_setfield(lua, -2, "normal");
    lua_pushnumber(lua, static_cast<lua_Number>(hit->distance));
    lua_setfield(lua, -2, "distance");
    return 1;
}
int physics_overlap(lua_State* lua) {
    const float radius = static_cast<float>(luaL_checknumber(lua, 2));
    lua_newtable(lua);
    lua_Integer index = 0;
    for (const Entity entity : host(lua).physics->overlap(check_vec3(lua, 1), radius)) {
        if (!host(lua).world->alive(entity)) continue;
        push_entity(lua, entity);
        lua_rawseti(lua, -2, ++index);
    }
    return 1;
}
int water_height(lua_State* lua) {
    const auto surface = host(lua).physics->water(check_vec3(lua, 1));
    if (surface) {
        lua_pushnumber(lua, static_cast<lua_Number>(surface->height));
    } else {
        lua_pushnil(lua);
    }
    return 1;
}
int water_normal(lua_State* lua) {
    const auto surface = host(lua).physics->water(check_vec3(lua, 1));
    if (surface) {
        push_vec3(lua, surface->normal);
    } else {
        lua_pushnil(lua);
    }
    return 1;
}
constexpr ScriptFunction kWaterFunctions[] = {
    {"height", "water.height(position) -> number or nil",
     "Height of the water above or below a place, with its waves. Nil where there is no water",
     water_height},
    {"normal", "water.normal(position) -> vec3 or nil",
     "Direction away from the surface of the water above or below a place", water_normal},
};
constexpr ScriptFunction kPhysicsFunctions[] = {
    {"raycast",
     "physics.raycast(origin, direction, max_distance, ignored_entity) -> {entity, point, normal, "
     "distance} or nil",
     "Find the nearest collider along a ray", physics_raycast},
    {"overlap", "physics.overlap(center, radius) -> {entities}",
     "All entities whose collider touches a sphere", physics_overlap},
};

int ros_active(lua_State* lua) {
    lua_pushboolean(lua, host(lua).messenger != nullptr);
    return 1;
}
void check_sent(lua_State* lua, const std::optional<Error>& error) {
    if (error) fail(lua, error->message + (error->hint.empty() ? "" : " (" + error->hint + ")"));
}
// Keeps the function at this place on the stack, and returns its number.
int wait_for_message(lua_State* lua, int index, bool once) {
    luaL_checktype(lua, index, LUA_TFUNCTION);
    lua_pushvalue(lua, index);
    const int number = luaL_ref(lua, LUA_REGISTRYINDEX);
    host(lua).waiting[number] = once;
    return number;
}
int ros_publish(lua_State* lua) {
    const std::string topic = luaL_checkstring(lua, 1);
    const std::string type = luaL_checkstring(lua, 2);
    const Json message = lua_isnoneornil(lua, 3) ? Json::object() : to_json(lua, 3);
    if (Messenger* messenger = host(lua).messenger) {
        check_sent(lua, messenger->publish(topic, type, message));
    }
    return 0;
}
int ros_subscribe(lua_State* lua) {
    const std::string topic = luaL_checkstring(lua, 1);
    const std::string type = luaL_checkstring(lua, 2);
    luaL_checktype(lua, 3, LUA_TFUNCTION);
    if (Messenger* messenger = host(lua).messenger) {
        check_sent(lua, messenger->subscribe(topic, type, wait_for_message(lua, 3, false)));
    }
    return 0;
}
int ros_call(lua_State* lua) {
    const std::string service = luaL_checkstring(lua, 1);
    const std::string type = luaL_checkstring(lua, 2);
    const Json request = lua_isnoneornil(lua, 3) ? Json::object() : to_json(lua, 3);
    luaL_checktype(lua, 4, LUA_TFUNCTION);
    if (Messenger* messenger = host(lua).messenger) {
        check_sent(lua, messenger->call(service, type, request, wait_for_message(lua, 4, true)));
    }
    return 0;
}
constexpr ScriptFunction kRosFunctions[] = {
    {"active", "ros.active() -> bool",
     "Whether the game runs with --ros. Otherwise the other functions do nothing", ros_active},
    {"publish", "ros.publish(topic, type, {message})",
     "Send a message, for example ros.publish(\"speed\", \"std_msgs/msg/Float64\", {data = 3}). "
     "Fields that are left out keep their default",
     ros_publish},
    {"subscribe", "ros.subscribe(topic, type, function(message))",
     "Call a function with every message, until the scene changes", ros_subscribe},
    {"call", "ros.call(service, type, {request}, function(response))",
     "Ask another program for something. The function gets the answer in a later tick, or nil if "
     "nobody offers the service",
     ros_call},
};

int saved_get(lua_State* lua) {
    const Json& saved = host(lua).saved;
    const auto found = saved.find(luaL_checkstring(lua, 1));
    if (found == saved.end()) {
        lua_pushnil(lua);
    } else {
        push_json(lua, *found, false);
    }
    return 1;
}
int saved_set(lua_State* lua) {
    const std::string name = luaL_checkstring(lua, 1);
    luaL_checkany(lua, 2);
    if (lua_isnil(lua, 2)) {
        host(lua).saved.erase(name);
    } else {
        host(lua).saved[name] = to_json(lua, 2);
    }
    host(lua).saved_changed = true;
    return 0;
}
constexpr ScriptFunction kSavedFunctions[] = {
    {"get", "saved.get(name) -> value or nil",
     "Read what was saved under this name, also by an earlier run of the game", saved_get},
    {"set", "saved.set(name, value)",
     "Keep a number, string, boolean, or table for the next time the game runs. nil removes it. "
     "Without a window, such as in tests, nothing is kept after the run",
     saved_set},
};

Entity check_audio_source(lua_State* lua) {
    const Entity entity = check_entity(lua, 1);
    if (host(lua).world->get<AudioSource>(entity) == nullptr) {
        fail(lua, "\"" + host(lua).world->name(entity) + "\" has no audio_source component");
    }
    return entity;
}
// An optional number that must not be negative.
float check_amount(lua_State* lua, int index, const char* name) {
    const float value = static_cast<float>(luaL_optnumber(lua, index, 0.0));
    if (!(value >= 0.0f)) fail(lua, std::string(name) + " must not be negative");
    return value;
}
void check_audio(lua_State* lua, const std::optional<Error>& error) {
    if (error) fail(lua, error->message + " (" + error->hint + ")");
}
int audio_play(lua_State* lua) {
    const Entity entity = check_audio_source(lua);
    check_audio(
        lua, host(lua).audio->play(*host(lua).world, entity, check_amount(lua, 2, "fade_seconds")));
    return 0;
}
int audio_play_once(lua_State* lua) {
    const ComponentType& type = *find_component_type("audio_source");
    AudioSource settings;
    std::optional<glm::vec3> position;
    const Json options = lua_isnoneornil(lua, 2) ? Json::object() : to_json(lua, 2);
    const std::vector<std::string> names = {"volume",       "pitch",   "group",   "min_distance",
                                            "max_distance", "doppler", "position"};
    for (const auto& item : options.items()) {
        if (std::find(names.begin(), names.end(), item.key()) == names.end()) {
            fail(lua, "play_once has no option \"" + item.key() + "\" (" +
                          suggest(item.key(), names) + ")");
        }
        if (item.key() != "position") {
            set_field(lua, type, &settings, item.key(), item.value());
            continue;
        }
        const std::string problem =
            ValueTraits<glm::vec3>::read(item.value(), {}, position.emplace());
        if (!problem.empty()) fail(lua, "position " + problem);
    }
    settings.clip = luaL_checkstring(lua, 1);
    check_audio(lua, host(lua).audio->play_once(settings, position));
    return 0;
}
int audio_stop(lua_State* lua) {
    const Entity entity = check_audio_source(lua);
    host(lua).audio->stop(entity, check_amount(lua, 2, "fade_seconds"));
    return 0;
}
int audio_pause(lua_State* lua) {
    host(lua).audio->set_paused(check_audio_source(lua), true);
    return 0;
}
int audio_resume(lua_State* lua) {
    host(lua).audio->set_paused(check_audio_source(lua), false);
    return 0;
}
int audio_fade(lua_State* lua) {
    const Entity entity = check_audio_source(lua);
    luaL_checknumber(lua, 2);
    host(lua).audio->fade(entity, check_amount(lua, 2, "volume"), check_amount(lua, 3, "seconds"));
    return 0;
}
int audio_playing(lua_State* lua) {
    const bool playing = lua_type(lua, 1) == LUA_TSTRING
                             ? host(lua).audio->playing(std::string(lua_tostring(lua, 1)))
                             : host(lua).audio->playing(check_audio_source(lua));
    lua_pushboolean(lua, playing);
    return 1;
}
float& check_group(lua_State* lua) {
    const std::string name = luaL_checkstring(lua, 1);
    std::map<std::string, float>& groups = host(lua).audio->groups();
    const auto found = groups.find(name);
    if (found != groups.end()) return found->second;
    std::vector<std::string> names;
    for (const auto& [group, volume] : groups) names.push_back(group);
    fail(lua,
         "there is no audio group \"" + name + "\" (" +
             (names.empty() ? "add it to audio_groups in project.json" : suggest(name, names)) +
             ")");
}
int audio_group_volume(lua_State* lua) {
    lua_pushnumber(lua, static_cast<lua_Number>(check_group(lua)));
    return 1;
}
int audio_set_group_volume(lua_State* lua) {
    float& volume = check_group(lua);
    luaL_checknumber(lua, 2);
    volume = check_amount(lua, 2, "volume");
    return 0;
}
constexpr ScriptFunction kAudioFunctions[] = {
    {"play", "audio.play(entity, fade_seconds)",
     "Play the entity's audio_source from the start, at once or fading in", audio_play},
    {"play_once", "audio.play_once(clip, {volume, pitch, group, position})",
     "Play a sound file once, without an entity. With a position it comes from there, and "
     "min_distance, max_distance, and doppler can be set as in audio_source",
     audio_play_once},
    {"stop", "audio.stop(entity, fade_seconds)", "Stop at once, or fade out first", audio_stop},
    {"pause", "audio.pause(entity)", "Hold the sound where it is", audio_pause},
    {"resume", "audio.resume(entity)", "Continue a paused sound", audio_resume},
    {"fade", "audio.fade(entity, volume, seconds)",
     "Move the volume of the audio_source to a new value over time", audio_fade},
    {"playing", "audio.playing(entity or clip) -> bool",
     "Whether the entity's sound, or any sound with this file, is playing. False while paused",
     audio_playing},
    {"group_volume", "audio.group_volume(group) -> number", "Volume of an audio group",
     audio_group_volume},
    {"set_group_volume", "audio.set_group_volume(group, volume)",
     "Change the volume of all sounds in an audio group", audio_set_group_volume},
};

int write_log(lua_State* lua) {
    std::string line;
    for (int i = 1; i <= lua_gettop(lua); ++i) {
        size_t size = 0;
        const char* text = luaL_tolstring(lua, i, &size);
        line += (i > 1 ? " " : "") + std::string(text, size);
        lua_pop(lua, 1);
    }
    host(lua).log.push_back(clean_utf8(line));
    return 0;
}

// Functions for test files.

int test_step(lua_State* lua) {
    const lua_Integer count = luaL_optinteger(lua, 1, 1);
    for (lua_Integer i = 0; i < count; ++i) {
        Errors errors;
        (*host(lua).step)(errors);
        if (!errors.empty()) {
            const Error& error = errors.front();
            fail(lua, "the game failed at " + error.file + ":" + std::to_string(error.line) + ": " +
                          error.message);
        }
    }
    return 0;
}
std::string check_key(lua_State* lua) {
    const std::string key = luaL_checkstring(lua, 1);
    if (!is_key(key)) {
        fail(lua, "there is no key \"" + key + "\" (" + suggest(key, key_names()) + ")");
    }
    return key;
}
int test_set_axis(lua_State* lua) {
    const std::string axis = luaL_checkstring(lua, 1);
    if (!is_axis(axis)) {
        fail(lua, "there is no axis \"" + axis + "\" (" + suggest(axis, axis_names()) + ")");
    }
    host(lua).keys->set_axis(axis, static_cast<float>(luaL_checknumber(lua, 2)));
    return 0;
}
int test_press(lua_State* lua) {
    host(lua).keys->press(check_key(lua));
    return 0;
}
int test_release(lua_State* lua) {
    host(lua).keys->release(check_key(lua));
    return 0;
}
int test_tap(lua_State* lua) {
    const std::string key = check_key(lua);
    const lua_Integer count = luaL_optinteger(lua, 2, 1);
    lua_settop(lua, 0);
    for (lua_Integer i = 0; i < count; ++i) {
        host(lua).keys->press(key);
        test_step(lua);
        host(lua).keys->release(key);
        test_step(lua);
    }
    return 0;
}
int test_type_text(lua_State* lua) {
    host(lua).keys->type(luaL_checkstring(lua, 1));
    lua_settop(lua, 0);
    return test_step(lua);
}
int test_click(lua_State* lua) {
    host(lua).keys->click(luaL_checkstring(lua, 1));
    lua_settop(lua, 0);
    return test_step(lua);
}
int test_move_mouse(lua_State* lua) {
    host(lua).keys->move_mouse({luaL_checknumber(lua, 1), luaL_checknumber(lua, 2)});
    return 0;
}
int test_expect(lua_State* lua) {
    if (lua_toboolean(lua, 1) == 0) fail(lua, luaL_optstring(lua, 2, "expectation failed"));
    return 0;
}
constexpr ScriptFunction kTestFunctions[] = {
    {"step", "step(n)", "Advance the game by n ticks (default 1)", test_step},
    {"press", "press(key)", "Hold a key down", test_press},
    {"release", "release(key)", "Let go of a key", test_release},
    {"set_axis", "set_axis(name, value)", "Move a stick or trigger, for example pad1_left_x",
     test_set_axis},
    {"tap", "tap(key, n)", "Press and release a key n times (default 1), taking 2 ticks each",
     test_tap},
    {"click", "click(name)",
     "Click the visible UI button of this entity, and advance one tick. Selects a slider, and "
     "starts typing in a text_input",
     test_click},
    {"type_text", "type_text(text)", "Type into the text_input that was clicked, in one tick",
     test_type_text},
    {"move_mouse", "move_mouse(x, y)", "Move the mouse to this pixel", test_move_mouse},
    {"expect", "expect(condition, message)", "Fail the test if the condition is false or nil",
     test_expect},
};

template <size_t N>
void register_library(lua_State* lua, const char* name, const ScriptFunction (&functions)[N]) {
    lua_createtable(lua, 0, static_cast<int>(N));
    for (const ScriptFunction& function : functions) {
        lua_pushcfunction(lua, function.function);
        lua_setfield(lua, -2, function.name);
    }
    lua_setglobal(lua, name);
}

void register_type(lua_State* lua, const char* name, lua_CFunction index, lua_CFunction new_index) {
    luaL_newmetatable(lua, name);
    lua_pushcfunction(lua, index);
    lua_setfield(lua, -2, "__index");
    lua_pushcfunction(lua, new_index);
    lua_setfield(lua, -2, "__newindex");
    lua_pop(lua, 1);
}

int open_libraries(lua_State* lua) {
    luaL_openselectedlibs(lua, LUA_GLIBK | LUA_MATHLIBK | LUA_STRLIBK | LUA_TABLIBK | LUA_UTF8LIBK,
                          0);
    // Scripts must not reach files or load code that validation has not seen.
    for (const char* name : {"dofile", "loadfile", "load", "print", "collectgarbage"}) {
        lua_pushnil(lua);
        lua_setglobal(lua, name);
    }
    register_vec3(lua);
    register_type(lua, kEntityType, entity_index, entity_new_index);
    luaL_getmetatable(lua, kEntityType);
    lua_pushcfunction(lua, entity_to_string);
    lua_setfield(lua, -2, "__tostring");
    register_type(lua, kComponentType, component_index, component_new_index);
    luaL_getsubtable(lua, LUA_REGISTRYINDEX, kEntityCache);
    lua_createtable(lua, 0, 1);
    lua_pushstring(lua, "v");
    lua_setfield(lua, -2, "__mode");
    lua_setmetatable(lua, -2);

    register_library(lua, "world", kWorldFunctions);
    register_library(lua, "input", kInputFunctions);
    register_library(lua, "physics", kPhysicsFunctions);
    register_library(lua, "water", kWaterFunctions);
    register_library(lua, "audio", kAudioFunctions);
    register_library(lua, "ros", kRosFunctions);
    register_library(lua, "saved", kSavedFunctions);
    if (const Extensions* extensions = host(lua).extensions) {
        for (size_t i = 0; i < extensions->all().size(); ++i) {
            const Extension& extension = extensions->all()[i];
            lua_newtable(lua);
            for (size_t k = 0; k < extension.functions.size(); ++k) {
                lua_pushinteger(lua, static_cast<lua_Integer>(i));
                lua_pushinteger(lua, static_cast<lua_Integer>(k));
                lua_pushcclosure(lua, call_extension, 2);
                lua_setfield(lua, -2, extension.functions[k].name.c_str());
            }
            lua_setglobal(lua, extension.name.c_str());
        }
    }
    lua_pushcfunction(lua, write_log);
    lua_setglobal(lua, "log");
    lua_newtable(lua);
    lua_pushnumber(lua, 1.0);
    lua_setfield(lua, -2, "scale");
    lua_setglobal(lua, "time");
    lua_newtable(lua);
    lua_setglobal(lua, "shared");
    return 0;
}

// Calls its argument, and writes the result to the JSON value in its upvalue.
int evaluate_chunk(lua_State* lua) {
    lua_call(lua, 0, 1);
    Json& result = *static_cast<Json*>(lua_touserdata(lua, lua_upvalueindex(1)));
    if (!lua_isnil(lua, -1)) result = to_json(lua, -1);
    return 0;
}

void stop_long_script(lua_State* lua, lua_Debug*) {
    fail(lua, "the script ran for too long (is there an endless loop?)", 0);
}

// Turns "scripts/a.lua:12: message" into an Error with a file and line.
Error script_error(const std::string& text, const std::string& hint) {
    const size_t file_end = text.find(".lua:");
    if (file_end != std::string::npos) {
        const size_t digits = file_end + 5;
        const size_t line_end = text.find(':', digits);
        if (line_end != std::string::npos && line_end + 2 <= text.size()) {
            const int line = std::atoi(text.substr(digits, line_end - digits).c_str());
            if (line > 0)
                return {text.substr(line_end + 2), hint, text.substr(0, file_end + 4), line};
        }
    }
    return {text, hint};
}

bool load_chunk(lua_State* lua, const std::filesystem::path& root, const std::string& path,
                Errors& errors) {
    const Result<std::string> source = read_file(root / path);
    if (!source.ok()) {
        errors.push_back(source.error());
        return false;
    }
    const std::string& text = source.value();
    // Mode "t" rejects precompiled bytecode, which could crash the interpreter.
    if (luaL_loadbufferx(lua, text.data(), text.size(), ("@" + path).c_str(), "t") != LUA_OK) {
        errors.push_back(script_error(lua_tostring(lua, -1), "fix the Lua syntax"));
        lua_pop(lua, 1);
        return false;
    }
    return true;
}

// A script's globals live in their own table and fall back to the shared ones.
void push_environment(lua_State* lua) {
    lua_newtable(lua);
    lua_createtable(lua, 0, 1);
    lua_pushglobaltable(lua);
    lua_setfield(lua, -2, "__index");
    lua_setmetatable(lua, -2);
}

template <size_t N>
void describe(Json& out, const ScriptFunction (&functions)[N]) {
    for (const ScriptFunction& function : functions) out[function.usage] = function.doc;
}

}  // namespace

struct Scripts::Impl {
    struct Instance {
        Entity entity;
        std::string source;
        bool failed = false;
    };

    // The name is a copy, because a script can move the names of all entities in memory when it
    // creates some, and can destroy its own.
    bool protected_call(int arguments, std::string entity, Errors& errors);
    void call(Entity entity, const char* function, int arguments, Errors& errors);
    void start(Entity entity, const std::string& source, Errors& errors);
    void stop_removed();

    Host host;
    std::filesystem::path root;
    lua_State* lua = nullptr;
    std::map<uint64_t, Instance> instances;
    int console = LUA_NOREF;  // the environment of evaluate()
};

bool Scripts::Impl::protected_call(int arguments, std::string entity, Errors& errors) {
    lua_sethook(lua, stop_long_script, LUA_MASKCOUNT, kMaxInstructions);
    const int status = lua_pcall(lua, arguments, 0, 0);
    if (status == LUA_OK) return true;
    const char* text = lua_tostring(lua, -1);
    errors.push_back(script_error(text != nullptr ? text : "the script raised an error",
                                  "while running the script of \"" + entity + "\""));
    lua_pop(lua, 1);
    return false;
}

// Expects the arguments on the stack. Does nothing if the script does not define the function.
void Scripts::Impl::call(Entity entity, const char* function, int arguments, Errors& errors) {
    const uint64_t key = pack(entity);
    const auto environment = host.environments.find(key);
    if (environment == host.environments.end() || instances[key].failed) {
        lua_pop(lua, arguments);
        return;
    }
    lua_rawgeti(lua, LUA_REGISTRYINDEX, environment->second);
    lua_pushstring(lua, function);
    const int type = lua_rawget(lua, -2);
    lua_remove(lua, -2);
    if (type != LUA_TFUNCTION) {
        lua_pop(lua, arguments + 1);
        return;
    }
    lua_insert(lua, -1 - arguments);
    // A failing script would fail again every tick, so it is reported once and stopped.
    if (!protected_call(arguments, host.world->name(entity), errors)) instances[key].failed = true;
}

void Scripts::Impl::start(Entity entity, const std::string& source, Errors& errors) {
    const uint64_t key = pack(entity);
    Instance& instance = instances[key];
    instance = {entity, source, true};
    if (!load_chunk(lua, root, source, errors)) return;

    push_environment(lua);
    push_entity(lua, entity);
    lua_setfield(lua, -2, "entity");
    lua_pushvalue(lua, -1);
    host.environments[key] = luaL_ref(lua, LUA_REGISTRYINDEX);
    lua_setupvalue(lua, -2, 1);
    instance.failed = !protected_call(0, host.world->name(entity), errors);
    call(entity, "start", 0, errors);
}

void Scripts::Impl::stop_removed() {
    for (auto it = instances.begin(); it != instances.end();) {
        const Script* script = host.world->get<Script>(it->second.entity);
        if (script != nullptr && script->source == it->second.source) {
            ++it;
            continue;
        }
        const auto environment = host.environments.find(it->first);
        if (environment != host.environments.end()) {
            luaL_unref(lua, LUA_REGISTRYINDEX, environment->second);
            host.environments.erase(environment);
        }
        it = instances.erase(it);
    }
}

Scripts::Scripts(World& world, Physics& physics, Animations& animations, ParticleSystem& particles,
                 Audio& audio, const Input& input, RunningExtensions& extensions,
                 std::filesystem::path root, uint32_t seed)
    : impl_(std::make_unique<Impl>()) {
    impl_->host.world = &world;
    impl_->host.physics = &physics;
    impl_->host.animations = &animations;
    impl_->host.particles = &particles;
    impl_->host.audio = &audio;
    impl_->host.input = &input;
    impl_->host.extensions = extensions.extensions();
    impl_->host.running_extensions = &extensions;
    impl_->host.root = root;
    impl_->host.loader.emplace(root);
    impl_->root = std::move(root);
    // A fixed hash seed keeps table order the same on every run.
    impl_->lua = lua_newstate(allocate, nullptr, 1);
    if (impl_->lua == nullptr) throw std::bad_alloc();
    *static_cast<Host**>(lua_getextraspace(impl_->lua)) = &impl_->host;
    lua_pushcfunction(impl_->lua, open_libraries);
    if (lua_pcall(impl_->lua, 0, 0, 0) != LUA_OK) throw std::bad_alloc();

    lua_getglobal(impl_->lua, "math");
    lua_getfield(impl_->lua, -1, "randomseed");
    lua_pushinteger(impl_->lua, static_cast<lua_Integer>(seed));
    lua_call(impl_->lua, 1, 0);
    lua_pop(impl_->lua, 1);
}

Scripts::~Scripts() {
    lua_close(impl_->lua);
}

float Scripts::time_scale() const {
    lua_getglobal(impl_->lua, "time");
    lua_getfield(impl_->lua, -1, "scale");
    const float scale = static_cast<float>(lua_tonumber(impl_->lua, -1));
    lua_pop(impl_->lua, 2);
    // Physics gets unreliable with longer steps. Also false for a scale that is not a number.
    return scale > 0.0f ? std::min(scale, 2.0f) : 0.0f;
}

void Scripts::update(const Moment& moment, Errors& errors) {
    lua_State* lua = impl_->lua;
    World& world = *impl_->host.world;
    lua_getglobal(lua, "time");
    lua_pushinteger(lua, static_cast<lua_Integer>(moment.tick));
    lua_setfield(lua, -2, "tick");
    lua_pushnumber(lua, static_cast<lua_Number>(moment.tick_length));
    lua_setfield(lua, -2, "dt");
    lua_pushnumber(lua, moment.seconds);
    lua_setfield(lua, -2, "seconds");
    lua_pop(lua, 1);

    impl_->stop_removed();
    std::vector<Entity> scripted;
    for (const Entity entity : world.entities()) {
        if (world.get<Script>(entity) != nullptr) scripted.push_back(entity);
    }
    // Every script starts before any of them updates, so they can rely on each other.
    for (const Entity entity : scripted) {
        const Script* script = world.get<Script>(entity);
        if (script != nullptr && !impl_->instances.contains(pack(entity))) {
            impl_->start(entity, std::string(script->source), errors);
        }
    }
    for (const Entity entity : scripted) {
        if (!world.alive(entity)) continue;
        lua_pushnumber(lua, static_cast<lua_Number>(moment.dt));
        impl_->call(entity, "update", 1, errors);
    }
}

void Scripts::collide(const Contact& contact, Errors& errors) {
    const Entity a = contact.a;
    const Entity b = contact.b;
    for (const auto& [self, other] : {std::pair(a, b), std::pair(b, a)}) {
        // An earlier collision handler may have destroyed either one.
        if (!impl_->host.world->alive(a) || !impl_->host.world->alive(b)) return;
        push_entity(impl_->lua, other);
        push_vec3(impl_->lua, contact.point);
        lua_pushnumber(impl_->lua, static_cast<lua_Number>(contact.speed));
        impl_->call(self, "on_collision", 3, errors);
    }
}

void Scripts::send(const ExtensionEvents& events, Errors& errors) {
    if (events.events.empty()) return;
    const std::vector<Entity> entities = impl_->host.world->entities();
    const auto call = [&](Entity entity, const ExtensionEvent& event) {
        if (!impl_->host.environments.contains(pack(entity))) return;
        push_value(impl_->lua, event.value);
        impl_->call(entity, event.function.c_str(), 1, errors);
    };
    for (const ExtensionEvent& event : events.events) {
        if (!event.everyone) {
            call(event.entity, event);
            continue;
        }
        for (const Entity entity : entities) call(entity, event);
    }
}

void Scripts::set_messenger(Messenger* messenger) {
    impl_->host.messenger = messenger;
}

void Scripts::receive(int number, const Json& message, Errors& errors) {
    const auto found = impl_->host.waiting.find(number);
    if (found == impl_->host.waiting.end()) return;
    lua_State* lua = impl_->lua;
    lua_rawgeti(lua, LUA_REGISTRYINDEX, number);
    if (found->second) {
        luaL_unref(lua, LUA_REGISTRYINDEX, number);
        impl_->host.waiting.erase(found);
    }
    if (message.is_null()) {
        lua_pushnil(lua);
    } else {
        push_json(lua, message, false);
    }
    impl_->protected_call(1, "a ros function", errors);
}

void Scripts::forget_messages() {
    for (const auto& [number, once] : impl_->host.waiting) {
        luaL_unref(impl_->lua, LUA_REGISTRYINDEX, number);
    }
    impl_->host.waiting.clear();
    if (impl_->host.messenger != nullptr) impl_->host.messenger->forget();
}

void Scripts::set_saved(Json saved) {
    impl_->host.saved = std::move(saved);
}

std::optional<Json> Scripts::take_saved() {
    if (!std::exchange(impl_->host.saved_changed, false)) return std::nullopt;
    return impl_->host.saved;
}

bool Scripts::quit() const {
    return impl_->host.quit;
}

std::string Scripts::take_scene_request() {
    return std::exchange(impl_->host.next_scene, {});
}

void Scripts::animate(const Animations::Event& event, Errors& errors) {
    if (!impl_->host.world->alive(event.entity)) return;
    const bool end = event.name.empty();
    const std::string& text = end ? event.source : event.name;
    lua_pushlstring(impl_->lua, text.data(), text.size());
    impl_->call(event.entity, end ? "on_animation_end" : "on_animation_event", 1, errors);
}

void Scripts::notify(Entity element, const char* function, Errors& errors) {
    lua_State* lua = impl_->lua;
    const World& world = *impl_->host.world;
    for (Entity entity = element; world.alive(entity); entity = world.parent(entity)) {
        const auto environment = impl_->host.environments.find(pack(entity));
        if (environment == impl_->host.environments.end()) continue;
        lua_rawgeti(lua, LUA_REGISTRYINDEX, environment->second);
        lua_pushstring(lua, function);
        const bool handles = lua_rawget(lua, -2) == LUA_TFUNCTION;
        lua_pop(lua, 2);
        if (!handles) continue;
        push_entity(lua, element);
        impl_->call(entity, function, 1, errors);
        return;
    }
}

bool Scripts::reload(const std::string& path, Errors& errors) {
    lua_State* lua = impl_->lua;
    bool used = false;
    for (auto it = impl_->instances.begin(); it != impl_->instances.end();) {
        Impl::Instance& instance = it->second;
        const auto environment = impl_->host.environments.find(it->first);
        if (instance.source != path || !impl_->host.world->alive(instance.entity)) {
            ++it;
            continue;
        }
        used = true;
        if (!load_chunk(lua, impl_->root, path, errors)) return true;
        if (environment == impl_->host.environments.end()) {
            // It never ran, because of a mistake that may be gone now. The next tick starts it.
            lua_pop(lua, 1);
            it = impl_->instances.erase(it);
            continue;
        }
        lua_rawgeti(lua, LUA_REGISTRYINDEX, environment->second);
        lua_setupvalue(lua, -2, 1);
        instance.failed =
            !impl_->protected_call(0, impl_->host.world->name(instance.entity), errors);
        ++it;
    }
    return used;
}

Json Scripts::evaluate(const std::string& code, Errors& errors) {
    lua_State* lua = impl_->lua;
    if (impl_->console == LUA_NOREF) {
        push_environment(lua);
        impl_->console = luaL_ref(lua, LUA_REGISTRYINDEX);
    }
    const auto load = [&](const std::string& text) {
        return luaL_loadbufferx(lua, text.data(), text.size(), "=command", "t") == LUA_OK;
    };
    // An expression, or else a statement.
    if (!load("return " + code)) {
        lua_pop(lua, 1);
        if (!load(code)) {
            errors.push_back({lua_tostring(lua, -1), "fix the Lua syntax"});
            lua_pop(lua, 1);
            return {};
        }
    }
    lua_rawgeti(lua, LUA_REGISTRYINDEX, impl_->console);
    lua_setupvalue(lua, -2, 1);
    // Turning the result into JSON can fail too, so it happens inside the protected call.
    Json result;
    lua_pushlightuserdata(lua, &result);
    lua_pushcclosure(lua, evaluate_chunk, 1);
    lua_insert(lua, -2);
    // The reader knows which command this was.
    if (!impl_->protected_call(1, "", errors)) errors.back().hint.clear();
    return result;
}

void Scripts::run_test(const std::string& path, const std::string& function,
                       const std::function<void(Errors&)>& step, Input& keys, Errors& errors) {
    lua_State* lua = impl_->lua;
    if (!load_chunk(lua, impl_->root, path, errors)) return;
    impl_->host.step = &step;
    impl_->host.keys = &keys;
    push_environment(lua);
    for (const ScriptFunction& available : kTestFunctions) {
        lua_pushcfunction(lua, available.function);
        lua_setfield(lua, -2, available.name);
    }
    lua_pushvalue(lua, -1);
    lua_insert(lua, 1);
    lua_setupvalue(lua, -2, 1);
    if (impl_->protected_call(0, function, errors)) {
        lua_getfield(lua, 1, function.c_str());
        impl_->protected_call(0, function, errors);
    }
    lua_settop(lua, 0);
    impl_->host.step = nullptr;
    impl_->host.keys = nullptr;
}

std::vector<std::string> Scripts::take_log() {
    return std::exchange(impl_->host.log, {});
}

void check_script(const std::filesystem::path& root, const std::string& path, Errors& errors) {
    lua_State* lua = lua_newstate(allocate, nullptr, 1);
    if (lua == nullptr) throw std::bad_alloc();
    load_chunk(lua, root, path, errors);
    lua_close(lua);
}

std::vector<std::string> find_tests(const std::filesystem::path& root, const std::string& path,
                                    Errors& errors,
                                    const std::shared_ptr<const Extensions>& extensions) {
    std::vector<std::string> names;
    lua_State* lua = lua_newstate(allocate, nullptr, 1);
    if (lua == nullptr) throw std::bad_alloc();
    // The file only defines functions, so it runs here without a game.
    Host none;
    none.extensions = extensions.get();
    *static_cast<Host**>(lua_getextraspace(lua)) = &none;
    lua_pushcfunction(lua, open_libraries);
    if (lua_pcall(lua, 0, 0, 0) == LUA_OK && load_chunk(lua, root, path, errors)) {
        push_environment(lua);
        lua_pushvalue(lua, -1);
        lua_insert(lua, 1);
        lua_setupvalue(lua, -2, 1);
        lua_sethook(lua, stop_long_script, LUA_MASKCOUNT, kMaxInstructions);
        if (lua_pcall(lua, 0, 0, 0) != LUA_OK) {
            errors.push_back(script_error(lua_tostring(lua, -1),
                                          "outside of test functions, only define values"));
        } else {
            for (lua_pushnil(lua); lua_next(lua, 1) != 0; lua_pop(lua, 1)) {
                if (lua_type(lua, -2) != LUA_TSTRING || !lua_isfunction(lua, -1)) continue;
                const std::string name = lua_tostring(lua, -2);
                if (name.starts_with("test_")) names.push_back(name);
            }
        }
    }
    lua_close(lua);
    std::sort(names.begin(), names.end());
    return names;
}

Json scripting_schema() {
    Json functions = Json::object();
    functions["log(...)"] = "Print values";
    functions["vec3(x, y, z) -> vec3"] =
        "Create a vector. Has x, y, z, the operators + - * / ==, and the methods length(), "
        "normalized(), dot(v), and cross(v). Cannot be changed after creation";
    describe(functions, kWorldFunctions);
    describe(functions, kInputFunctions);
    describe(functions, kPhysicsFunctions);
    describe(functions, kWaterFunctions);
    describe(functions, kAudioFunctions);
    describe(functions, kRosFunctions);
    describe(functions, kSavedFunctions);
    describe(functions, kEntityMethods);
    Json test_functions = Json::object();
    describe(test_functions, kTestFunctions);
    return {
        {"doc",
         "Lua 5.5. A script is attached with the script component, and its global variables belong "
         "to that entity"},
        {"callbacks",
         {{"start()", "Called once, before the first update"},
          {"update(dt)", "Called every tick, before physics. dt is in seconds"},
          {"on_collision(other, point, speed)",
           "Called when this entity's collider starts touching another. Speed is how hard they hit "
           "each other, in meters per second"},
          {"on_animation_event(name)",
           "Called when this entity's animation passes one of its events"},
          {"on_animation_end(animation)",
           "Called when this entity's animation reached its end, and does not repeat"},
          {"on_click(button)",
           "Called when this entity's button is clicked, or a button below it whose "
           "own script does not handle clicks"},
          {"on_change(element)",
           "Called when the player has changed a slider, toggle, or text_input. Found like "
           "on_click"},
          {"on_submit(element)", "Called when the player presses enter in a text_input"},
          {"on_select(element)",
           "Called when the mouse, keys, or a gamepad reach an element that can be clicked"}}},
        {"values",
         {{"entity", "The entity this script belongs to"},
          {"entity.<component>.<field>",
           "Read or assign any component field, for example entity.transform.position. "
           "entity.<component> is nil if the entity does not have it"},
          {"entity.name, entity.parent, entity.alive, entity.world_position",
           "Only parent can be assigned"},
          {"time.tick, time.dt, time.seconds", "Current tick, tick length, and simulated time"},
          {"time.scale",
           "How fast the game runs, from the next tick on. 0.1 is slow motion, 0 stands still, and "
           "2 "
           "is the most. Changes the dt that update gets, but not time.dt. Sounds go on as usual"},
          {"shared", "A table that all scripts can use to share data"}}},
        {"functions", std::move(functions)},
        {"tests",
         {{"doc",
           "`kiln test` runs every function named test_* in files ending in .test.lua. Each one "
           "gets "
           "a freshly loaded main scene and can use everything scripts can, plus these functions"},
          {"functions", std::move(test_functions)}}},
        {"libraries", "math, string, table, and utf8 from standard Lua. math.random is seeded"},
        {"keys", key_names()},
        {"axes", axis_names()}};
}

}  // namespace kiln
