#pragma once

#include <glm/glm.hpp>

struct lua_State;

namespace kiln {

// Lua's vec3 type: immutable, with arithmetic operators and a few methods.
void register_vec3(lua_State* lua);
void push_vec3(lua_State* lua, glm::vec3 value);
// nullptr if the value at this index is not a vec3.
const glm::vec3* to_vec3(lua_State* lua, int index);
// Raises a Lua error if the value is not a vec3.
glm::vec3 check_vec3(lua_State* lua, int index);

}  // namespace kiln
