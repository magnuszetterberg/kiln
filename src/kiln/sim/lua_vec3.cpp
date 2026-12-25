#include "kiln/sim/lua_vec3.h"

#include <lauxlib.h>
#include <lua.h>

#include <cstdio>
#include <iterator>
#include <new>
#include <string_view>

namespace kiln {
namespace {

constexpr const char* kTypeName = "vec3";

int create(lua_State* lua) {
    glm::vec3 value(0.0f);
    for (int i = 0; i < 3; ++i) value[i] = static_cast<float>(luaL_optnumber(lua, i + 1, 0.0));
    push_vec3(lua, value);
    return 1;
}

int length(lua_State* lua) {
    lua_pushnumber(lua, static_cast<lua_Number>(glm::length(check_vec3(lua, 1))));
    return 1;
}
int normalized(lua_State* lua) {
    const glm::vec3 value = check_vec3(lua, 1);
    const float size = glm::length(value);
    push_vec3(lua, size > 0.0f ? value / size : value);
    return 1;
}
int dot(lua_State* lua) {
    lua_pushnumber(lua, static_cast<lua_Number>(glm::dot(check_vec3(lua, 1), check_vec3(lua, 2))));
    return 1;
}
int cross(lua_State* lua) {
    push_vec3(lua, glm::cross(check_vec3(lua, 1), check_vec3(lua, 2)));
    return 1;
}
constexpr luaL_Reg kMethods[] = {
    {"length", length}, {"normalized", normalized}, {"dot", dot}, {"cross", cross}};

int index(lua_State* lua) {
    const glm::vec3 value = check_vec3(lua, 1);
    const std::string_view key = luaL_checkstring(lua, 2);
    if (key == "x" || key == "y" || key == "z") {
        lua_pushnumber(lua, static_cast<lua_Number>(value[key[0] - 'x']));
        return 1;
    }
    for (const luaL_Reg& method : kMethods) {
        if (key == method.name) {
            lua_pushcfunction(lua, method.func);
            return 1;
        }
    }
    return luaL_error(lua, "vec3 has no \"%s\" (it has x, y, z, length, normalized, dot, cross)",
                      key.data());
}

int new_index(lua_State* lua) {
    return luaL_error(lua,
                      "vec3 values cannot be changed; assign a whole new vec3 instead, for "
                      "example: entity.transform.position = vec3(1, 2, 3)");
}

int add(lua_State* lua) {
    push_vec3(lua, check_vec3(lua, 1) + check_vec3(lua, 2));
    return 1;
}
int subtract(lua_State* lua) {
    push_vec3(lua, check_vec3(lua, 1) - check_vec3(lua, 2));
    return 1;
}
int negate(lua_State* lua) {
    push_vec3(lua, -check_vec3(lua, 1));
    return 1;
}
int multiply(lua_State* lua) {
    const bool number_first = lua_isnumber(lua, 1) != 0;
    const float factor = static_cast<float>(luaL_checknumber(lua, number_first ? 1 : 2));
    push_vec3(lua, check_vec3(lua, number_first ? 2 : 1) * factor);
    return 1;
}
int divide(lua_State* lua) {
    push_vec3(lua, check_vec3(lua, 1) / static_cast<float>(luaL_checknumber(lua, 2)));
    return 1;
}
int equal(lua_State* lua) {
    const glm::vec3* a = to_vec3(lua, 1);
    const glm::vec3* b = to_vec3(lua, 2);
    lua_pushboolean(lua, a != nullptr && b != nullptr && *a == *b);
    return 1;
}
int to_string(lua_State* lua) {
    const glm::vec3 value = check_vec3(lua, 1);
    char text[96];
    std::snprintf(text, sizeof(text), "vec3(%g, %g, %g)", static_cast<double>(value.x),
                  static_cast<double>(value.y), static_cast<double>(value.z));
    lua_pushstring(lua, text);
    return 1;
}

}  // namespace

void register_vec3(lua_State* lua) {
    constexpr luaL_Reg kMeta[] = {
        {"__index", index},  {"__newindex", new_index}, {"__add", add},
        {"__sub", subtract}, {"__unm", negate},         {"__mul", multiply},
        {"__div", divide},   {"__eq", equal},           {"__tostring", to_string},
        {nullptr, nullptr}};
    luaL_newmetatable(lua, kTypeName);
    luaL_setfuncs(lua, kMeta, 0);
    lua_pop(lua, 1);
    lua_pushcfunction(lua, create);
    lua_setglobal(lua, "vec3");
}

void push_vec3(lua_State* lua, glm::vec3 value) {
    new (lua_newuserdatauv(lua, sizeof(glm::vec3), 0)) glm::vec3(value);
    luaL_setmetatable(lua, kTypeName);
}

const glm::vec3* to_vec3(lua_State* lua, int index) {
    return static_cast<const glm::vec3*>(luaL_testudata(lua, index, kTypeName));
}

glm::vec3 check_vec3(lua_State* lua, int index) {
    return *static_cast<const glm::vec3*>(luaL_checkudata(lua, index, kTypeName));
}

}  // namespace kiln
