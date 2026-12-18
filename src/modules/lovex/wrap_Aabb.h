#pragma once

#include "common/runtime.h"
#include "Aabb.h"

namespace love
{
namespace lovex
{

extern "C" int luaopen_lovex_aabb(lua_State *L);

void pushAabb(lua_State *L, const Aabb &box);
const Aabb *checkAabb(lua_State *L, int idx);

} // lovex
} // love
