#pragma once

#include "common/runtime.h"

#include <exception>

namespace love
{
namespace love3d
{

inline int protectedCall(lua_State *L)
{
	lua_CFunction fn = reinterpret_cast<lua_CFunction>(lua_touserdata(L, lua_upvalueindex(1)));
	try
	{
		return fn(L);
	}
	catch (const std::exception &e)
	{
		lua_pushstring(L, e.what());
	}
	catch (...)
	{
		lua_pushliteral(L, "unknown error");
	}
	return luaL_error(L, "%s", lua_tostring(L, -1));
}

inline void pushProtected(lua_State *L, lua_CFunction fn)
{
	lua_pushlightuserdata(L, reinterpret_cast<void *>(fn));
	lua_pushcclosure(L, protectedCall, 1);
}

inline void setProtectedFunctions(lua_State *L, const luaL_Reg *functions)
{
	for (; functions->name != nullptr; functions++)
	{
		pushProtected(L, functions->func);
		lua_setfield(L, -2, functions->name);
	}
}

} // love3d
} // love
