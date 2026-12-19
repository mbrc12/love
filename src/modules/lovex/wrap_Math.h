#pragma once

#include "common/runtime.h"
#include "Vec.h"

namespace love
{
namespace lovex
{

extern "C" int luaopen_lovex_math(lua_State *L);

void pushVec2(lua_State *L, const Vec2 &v);
void pushVec3(lua_State *L, const Vec3 &v);
void pushVec4(lua_State *L, const Vec4 &v);

Vec2 *checkVec2(lua_State *L, int idx);
Vec3 *checkVec3(lua_State *L, int idx);
Vec4 *checkVec4(lua_State *L, int idx);

bool isVec2(lua_State *L, int idx);
bool isVec3(lua_State *L, int idx);

} // lovex
} // love
