/**
 * Copyright (c) 2006-2026 LOVE Development Team
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 **/

#include "Draw.h"
#include "Screen.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "common/runtime.h"
#include "math/Transform.h"

// STD
#include <string>

namespace love
{
namespace lovex
{

namespace
{

std::string luaErrorString(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	if (lua_type(L, idx) == LUA_TSTRING)
	{
		size_t length = 0;
		const char *text = lua_tolstring(L, idx, &length);
		return std::string(text, length);
	}
	return std::string("Lua callback raised a non-string error");
}

void applyInputPointerTransform(lua_State *L, int inputIdx, const Matrix4 *matrix)
{
	int base = lua_gettop(L);
	lua_getfield(L, inputIdx, "setPointerTransform");
	int fnIdx = lua_gettop(L);
	if (!lua_isfunction(L, fnIdx))
	{
		lua_settop(L, base);
		throw love::Exception("updatePointerTransform input must be a table with setPointerTransform");
	}

	lua_pushvalue(L, fnIdx);
	if (matrix != nullptr)
	{
		math::Transform *transform = new math::Transform(*matrix);
		luax_pushtype(L, transform);
		transform->release();
	}
	else
		lua_pushnil(L);

	int status = lua_pcall(L, 1, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
}

int w_updatePointerTransform(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_istable(L, 1))
			throw love::Exception("updatePointerTransform input must be a table with setPointerTransform");
		int inputIdx = lua_absindex(L, 1);

		lua_getfield(L, inputIdx, "setPointerTransform");
		bool inputHasSetter = lua_isfunction(L, -1);
		lua_pop(L, 1);
		if (!inputHasSetter)
			throw love::Exception("updatePointerTransform input must be a table with setPointerTransform");

		bool hasManager = !lua_isnoneornil(L, 2);
		bool hasDraw = false;
		Matrix4 managerMatrix;
		Matrix4 drawMatrix;

		if (hasManager)
			getLovexRenderScreenManagerPointerTransform(L, 2, managerMatrix);
		if (!lua_isnoneornil(L, 3))
			hasDraw = getLovexRenderDrawPointerTransform(L, 3, drawMatrix);

		bool hasResult = false;
		Matrix4 result;
		if (hasManager)
		{
			result = managerMatrix;
			hasResult = true;
		}
		if (hasDraw)
		{
			if (hasResult)
				result = drawMatrix * result;
			else
				result = drawMatrix;
			hasResult = true;
		}

		applyInputPointerTransform(L, inputIdx, hasResult ? &result : nullptr);

		if (hasResult)
		{
			math::Transform *transform = new math::Transform(result);
			luax_pushtype(L, transform);
			transform->release();
		}
		else
			lua_pushnil(L);
		resultCount = 1;
	});
	return resultCount;
}

} // namespace

extern "C" int luaopen_lovex_render(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_newtable(L);
	int renderIndex = lua_gettop(L);

	lua_pushcfunction(L, w_updatePointerTransform);
	lua_setfield(L, renderIndex, "updatePointerTransform");

	initLovexRenderDraw(L, renderIndex);
	initLovexRenderScreenManager(L, renderIndex);

	lua_pushvalue(L, renderIndex);
	lua_setfield(L, lovexIndex, "render");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
