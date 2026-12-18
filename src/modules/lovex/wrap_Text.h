#pragma once

struct lua_State;

namespace love
{
namespace lovex
{

extern "C" int luaopen_lovex_text(lua_State *L);

} // lovex
} // love
