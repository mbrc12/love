#pragma once

// LOVE
#include "common/runtime.h"
#include "Tiled.h"

namespace love
{
namespace lovex
{

extern "C" int luaopen_lovex_tiled(lua_State *L);

TiledMap *luax_checktiledmap(lua_State *L, int idx);
TiledTileLayer *luax_checktiledtilelayer(lua_State *L, int idx);
TiledObjectLayer *luax_checktiledobjectlayer(lua_State *L, int idx);
TiledTileset *luax_checktiledtileset(lua_State *L, int idx);

} // lovex
} // love
