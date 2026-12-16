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

#include "Util.h"
#include "StateMachine.h"
#include "wrap_Math.h"

// LOVE
#include "math/Transform.h"

// STD
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <cstdio>
#include <string>
#include <string_view>

namespace love
{
namespace lovex
{

namespace
{

int checkTable(lua_State *L, int idx)
{
	luaL_checktype(L, idx, LUA_TTABLE);
	return lua_absindex(L, idx);
}

bool arrayEqual(lua_State *L, int array, int i, int valueIdx)
{
	lua_rawgeti(L, array, i);
	lua_pushvalue(L, valueIdx);
	bool equal = lua_compare(L, -2, -1, LUA_OPEQ) != 0;
	lua_pop(L, 2);
	return equal;
}

int w_copy(lua_State *L)
{
	int table = checkTable(L, 1);
	lua_newtable(L);
	int out = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		// key, value
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_rawset(L, out);
		lua_pop(L, 1);
	}
	return 1;
}

int w_merge(lua_State *L)
{
	int target = checkTable(L, 1);
	int source = checkTable(L, 2);
	lua_pushnil(L);
	while (lua_next(L, source) != 0)
	{
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_rawset(L, target);
		lua_pop(L, 1);
	}
	lua_pushvalue(L, 1);
	return 1;
}

int w_defaults(lua_State *L)
{
	int target = checkTable(L, 1);
	int source = checkTable(L, 2);
	lua_pushnil(L);
	while (lua_next(L, source) != 0)
	{
		lua_pushvalue(L, -2);
		lua_rawget(L, target);
		bool isNil = lua_isnil(L, -1);
		lua_pop(L, 1);
		if (isNil)
		{
			lua_pushvalue(L, -2);
			lua_pushvalue(L, -2);
			lua_rawset(L, target);
		}
		lua_pop(L, 1);
	}
	lua_pushvalue(L, 1);
	return 1;
}

int w_keys(lua_State *L)
{
	int table = checkTable(L, 1);
	lua_newtable(L);
	int out = lua_gettop(L);
	int n = 0;
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		lua_pushvalue(L, -2);
		lua_rawseti(L, out, ++n);
		lua_pop(L, 1);
	}
	return 1;
}

int w_values(lua_State *L)
{
	int table = checkTable(L, 1);
	lua_newtable(L);
	int out = lua_gettop(L);
	int n = 0;
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		lua_pushvalue(L, -1);
		lua_rawseti(L, out, ++n);
		lua_pop(L, 1);
	}
	return 1;
}

int w_size(lua_State *L)
{
	int table = checkTable(L, 1);
	lua_Integer count = 0;
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		count++;
		lua_pop(L, 1);
	}
	lua_pushinteger(L, count);
	return 1;
}

int w_contains(lua_State *L)
{
	int table = checkTable(L, 1);
	size_t n = lua_rawlen(L, table);
	for (size_t i = 1; i <= n; i++)
	{
		if (arrayEqual(L, table, (int) i, 2))
		{
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int w_index_of(lua_State *L)
{
	int table = checkTable(L, 1);
	size_t n = lua_rawlen(L, table);
	for (size_t i = 1; i <= n; i++)
	{
		if (arrayEqual(L, table, (int) i, 2))
		{
			lua_pushinteger(L, (lua_Integer) i);
			return 1;
		}
	}
	lua_pushnil(L);
	return 1;
}

int w_remove_value(lua_State *L)
{
	int table = checkTable(L, 1);
	size_t n = lua_rawlen(L, table);
	for (size_t i = 1; i <= n; i++)
	{
		if (!arrayEqual(L, table, (int) i, 2))
			continue;
		for (size_t j = i; j < n; j++)
		{
			lua_rawgeti(L, table, (int) (j + 1));
			lua_rawseti(L, table, (int) j);
		}
		lua_pushnil(L);
		lua_rawseti(L, table, (int) n);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushboolean(L, false);
	return 1;
}

int w_append_all(lua_State *L)
{
	int target = checkTable(L, 1);
	int source = checkTable(L, 2);
	size_t targetLen = lua_rawlen(L, target);
	size_t sourceLen = lua_rawlen(L, source);
	for (size_t i = 1; i <= sourceLen; i++)
	{
		lua_rawgeti(L, source, (int) i);
		lua_rawseti(L, target, (int) (targetLen + i));
	}
	lua_pushvalue(L, 1);
	return 1;
}

int w_split(lua_State *L)
{
	size_t length = 0;
	size_t sepLength = 0;
	const char *text = luaL_checklstring(L, 1, &length);
	const char *separator = luaL_checklstring(L, 2, &sepLength);
	if (sepLength == 0)
		return luaL_error(L, "separator must not be empty");

	lua_newtable(L);
	int out = lua_gettop(L);
	int n = 0;
	std::string_view input(text, length);
	std::string_view sep(separator, sepLength);
	size_t start = 0;
	while (true)
	{
		size_t pos = input.find(sep, start);
		if (pos == std::string_view::npos)
		{
			lua_pushlstring(L, input.data() + start, input.size() - start);
			lua_rawseti(L, out, ++n);
			break;
		}
		lua_pushlstring(L, input.data() + start, pos - start);
		lua_rawseti(L, out, ++n);
		start = pos + sep.size();
	}
	return 1;
}

int w_join(lua_State *L)
{
	int table = checkTable(L, 1);
	size_t sepLength = 0;
	const char *separator = luaL_checklstring(L, 2, &sepLength);
	size_t n = lua_rawlen(L, table);
	std::string result;
	if (n > 0 && n <= std::string().max_size() / 8)
		result.reserve(n * 8);
	for (size_t i = 1; i <= n; i++)
	{
		if (i > 1)
			result.append(separator, sepLength);
		lua_rawgeti(L, table, (int) i);
		size_t length = 0;
		const char *value = luaL_tolstring(L, -1, &length);
		result.append(value, length);
		lua_pop(L, 2);
	}
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int w_trim(lua_State *L)
{
	size_t length = 0;
	const char *text = luaL_checklstring(L, 1, &length);
	auto space = [](unsigned char c) {
		return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
	};
	size_t start = 0;
	size_t end = length;
	while (start < end && space((unsigned char) text[start]))
		start++;
	while (end > start && space((unsigned char) text[end - 1]))
		end--;
	lua_pushlstring(L, text + start, end - start);
	return 1;
}

int w_starts_with(lua_State *L)
{
	size_t length = 0;
	size_t prefixLength = 0;
	const char *text = luaL_checklstring(L, 1, &length);
	const char *prefix = luaL_checklstring(L, 2, &prefixLength);
	lua_pushboolean(L, prefixLength <= length && std::memcmp(text, prefix, prefixLength) == 0);
	return 1;
}

int w_ends_with(lua_State *L)
{
	size_t length = 0;
	size_t suffixLength = 0;
	const char *text = luaL_checklstring(L, 1, &length);
	const char *suffix = luaL_checklstring(L, 2, &suffixLength);
	lua_pushboolean(L, suffixLength <= length && std::memcmp(text + length - suffixLength, suffix, suffixLength) == 0);
	return 1;
}

int w_fit(lua_State *L)
{
	double contentWidth = luaL_checknumber(L, 1);
	double contentHeight = luaL_checknumber(L, 2);
	double containerWidth = luaL_checknumber(L, 3);
	double containerHeight = luaL_checknumber(L, 4);

	if (!(contentWidth > 0.0) || !(contentHeight > 0.0) ||
		!(containerWidth > 0.0) || !(containerHeight > 0.0) ||
		!std::isfinite(contentWidth) || !std::isfinite(contentHeight) ||
		!std::isfinite(containerWidth) || !std::isfinite(containerHeight))
		return luaL_error(L, "fit dimensions must be positive finite numbers");

	bool integerScale = false;
	if (!lua_isnoneornil(L, 5))
	{
		luaL_checktype(L, 5, LUA_TTABLE);
		lua_getfield(L, 5, "integer");
		if (!lua_isnil(L, -1))
			integerScale = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}

	double scale = std::min(containerWidth / contentWidth, containerHeight / contentHeight);
	if (integerScale)
	{
		scale = std::floor(scale);
		if (scale < 1.0)
			scale = 1.0;
	}

	double width = contentWidth * scale;
	double height = contentHeight * scale;
	double x = (containerWidth - width) / 2.0;
	double y = (containerHeight - height) / 2.0;

	lua_createtable(L, 0, 5);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, scale);
	lua_setfield(L, -2, "scale");
	lua_pushnumber(L, width);
	lua_setfield(L, -2, "width");
	lua_pushnumber(L, height);
	lua_setfield(L, -2, "height");
	return 1;
}

double readFitField(lua_State *L, int idx, const char *name, bool positive)
{
	idx = lua_absindex(L, idx);
	lua_getfield(L, idx, name);
	double value = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(value) || (positive && !(value > 0.0)))
		luaL_error(L, "fit.%s must be %s finite number", name, positive ? "a positive" : "a");
	return value;
}

int w_screenToCanvas(lua_State *L)
{
	double x = luaL_checknumber(L, 1);
	double y = luaL_checknumber(L, 2);
	double fitX = readFitField(L, 3, "x", false);
	double fitY = readFitField(L, 3, "y", false);
	double scale = readFitField(L, 3, "scale", true);
	pushVec2(L, Vec2((x - fitX) / scale, (y - fitY) / scale));
	return 1;
}

int w_canvasToScreen(lua_State *L)
{
	double x = luaL_checknumber(L, 1);
	double y = luaL_checknumber(L, 2);
	double fitX = readFitField(L, 3, "x", false);
	double fitY = readFitField(L, 3, "y", false);
	double scale = readFitField(L, 3, "scale", true);
	pushVec2(L, Vec2(x * scale + fitX, y * scale + fitY));
	return 1;
}

int w_screenToCanvasTransform(lua_State *L)
{
	double fitX = readFitField(L, 1, "x", false);
	double fitY = readFitField(L, 1, "y", false);
	double scale = readFitField(L, 1, "scale", true);

	math::Transform *transform = new math::Transform();
	transform->scale((float) (1.0 / scale), (float) (1.0 / scale));
	transform->translate((float) -fitX, (float) -fitY);
	luax_pushtype(L, transform);
	transform->release();
	return 1;
}


int hexDigit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

void pushColorTable(lua_State *L, double r, double g, double b, double a)
{
	lua_createtable(L, 4, 0);
	lua_pushnumber(L, r);
	lua_rawseti(L, -2, 1);
	lua_pushnumber(L, g);
	lua_rawseti(L, -2, 2);
	lua_pushnumber(L, b);
	lua_rawseti(L, -2, 3);
	lua_pushnumber(L, a);
	lua_rawseti(L, -2, 4);
}

double readColorComponent(lua_State *L, int idx, const char *name)
{
	double value = luaL_checknumber(L, idx);
	if (!std::isfinite(value))
		luaL_error(L, "color.%s must be a finite number", name);
	return value;
}

double srgbToLinearValue(double value)
{
	if (value <= 0.04045)
		return value / 12.92;
	return std::pow((value + 0.055) / 1.055, 2.4);
}

double linearToSrgbValue(double value)
{
	if (value <= 0.0031308)
		return value * 12.92;
	return 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}

int w_hexToColor(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING)
		return luaL_error(L, "hex color must be a string");
	size_t length = 0;
	const char *text = lua_tolstring(L, 1, &length);
	if (length > 0 && text[0] == '#')
	{
		text++;
		length--;
	}

	if (length != 3 && length != 4 && length != 6 && length != 8)
		return luaL_error(L, "hex color must have 3, 4, 6 or 8 hex digits");

	for (size_t i = 0; i < length; i++)
	{
		if (hexDigit(text[i]) < 0)
			return luaL_error(L, "hex color contains an invalid hex digit");
	}

	bool shorthand = length == 3 || length == 4;
	double values[4] = {0.0, 0.0, 0.0, 1.0};
	int components = length <= 4 ? 3 : 3;
	if (length == 4 || length == 8)
		components = 4;

	for (int i = 0; i < components; i++)
	{
		double component;
		if (shorthand)
			component = hexDigit(text[i]) * 17.0 / 255.0;
		else
			component = (hexDigit(text[i * 2]) * 16 + hexDigit(text[i * 2 + 1])) / 255.0;
		values[i] = component;
	}

	pushColorTable(L, values[0], values[1], values[2], values[3]);
	return 1;
}

int w_colorToHex(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	int idx = lua_absindex(L, 1);
	lua_rawgeti(L, idx, 1);
	double r = lua_isnil(L, -1) ? 0.0 : readColorComponent(L, -1, "red");
	lua_pop(L, 1);
	lua_rawgeti(L, idx, 2);
	double g = lua_isnil(L, -1) ? 0.0 : readColorComponent(L, -1, "green");
	lua_pop(L, 1);
	lua_rawgeti(L, idx, 3);
	double b = lua_isnil(L, -1) ? 0.0 : readColorComponent(L, -1, "blue");
	lua_pop(L, 1);
	lua_rawgeti(L, idx, 4);
	double a = lua_isnil(L, -1) ? 1.0 : readColorComponent(L, -1, "alpha");
	lua_pop(L, 1);

	auto byte = [](double value) -> int {
		double clamped = std::min(1.0, std::max(0.0, value));
		return (int) std::floor(clamped * 255.0 + 0.5);
	};

	int rb = byte(r);
	int gb = byte(g);
	int bb = byte(b);
	int ab = byte(a);
	char buffer[10];
	if (ab < 255)
		std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x%02x", rb, gb, bb, ab);
	else
		std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", rb, gb, bb);
	lua_pushstring(L, buffer);
	return 1;
}

int w_srgbToLinear(lua_State *L)
{
	if (lua_istable(L, 1))
	{
		int idx = lua_absindex(L, 1);
		lua_rawgeti(L, idx, 1);
		double r = readColorComponent(L, -1, "red");
		lua_pop(L, 1);
		lua_rawgeti(L, idx, 2);
		double g = readColorComponent(L, -1, "green");
		lua_pop(L, 1);
		lua_rawgeti(L, idx, 3);
		double b = readColorComponent(L, -1, "blue");
		lua_pop(L, 1);
		lua_rawgeti(L, idx, 4);
		double a = lua_isnil(L, -1) ? 1.0 : readColorComponent(L, -1, "alpha");
		lua_pop(L, 1);
		pushColorTable(L, srgbToLinearValue(r), srgbToLinearValue(g), srgbToLinearValue(b), a);
		return 1;
	}

	if (lua_type(L, 1) != LUA_TNUMBER)
		return luaL_error(L, "srgbToLinear value must be a finite number or color table");
	double value = lua_tonumber(L, 1);
	if (!std::isfinite(value))
		return luaL_error(L, "srgbToLinear value must be a finite number or color table");
	lua_pushnumber(L, srgbToLinearValue(value));
	return 1;
}

int w_linearToSrgb(lua_State *L)
{
	if (lua_istable(L, 1))
	{
		int idx = lua_absindex(L, 1);
		lua_rawgeti(L, idx, 1);
		double r = readColorComponent(L, -1, "red");
		lua_pop(L, 1);
		lua_rawgeti(L, idx, 2);
		double g = readColorComponent(L, -1, "green");
		lua_pop(L, 1);
		lua_rawgeti(L, idx, 3);
		double b = readColorComponent(L, -1, "blue");
		lua_pop(L, 1);
		lua_rawgeti(L, idx, 4);
		double a = lua_isnil(L, -1) ? 1.0 : readColorComponent(L, -1, "alpha");
		lua_pop(L, 1);
		pushColorTable(L, linearToSrgbValue(r), linearToSrgbValue(g), linearToSrgbValue(b), a);
		return 1;
	}

	if (lua_type(L, 1) != LUA_TNUMBER)
		return luaL_error(L, "linearToSrgb value must be a finite number or color table");
	double value = lua_tonumber(L, 1);
	if (!std::isfinite(value))
		return luaL_error(L, "linearToSrgb value must be a finite number or color table");
	lua_pushnumber(L, linearToSrgbValue(value));
	return 1;
}

static const luaL_Reg functions[] = {
	{"copy", w_copy},
	{"merge", w_merge},
	{"defaults", w_defaults},
	{"keys", w_keys},
	{"values", w_values},
	{"size", w_size},
	{"contains", w_contains},
	{"index_of", w_index_of},
	{"remove_value", w_remove_value},
	{"append_all", w_append_all},
	{"split", w_split},
	{"join", w_join},
	{"trim", w_trim},
	{"starts_with", w_starts_with},
	{"ends_with", w_ends_with},
	{"fit", w_fit},
	{"screenToCanvas", w_screenToCanvas},
	{"canvasToScreen", w_canvasToScreen},
	{"screenToCanvasTransform", w_screenToCanvasTransform},
	{"hexToColor", w_hexToColor},
	{"colorToHex", w_colorToHex},
	{"srgbToLinear", w_srgbToLinear},
	{"linearToSrgb", w_linearToSrgb},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_util(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, functions, 0);
	openStateMachine(L, moduleIndex);
	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "util");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
