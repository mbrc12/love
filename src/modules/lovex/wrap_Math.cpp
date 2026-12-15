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

#include "wrap_Math.h"

// STD
#include <cstdio>
#include <cstring>

namespace love
{
namespace lovex
{

namespace
{

const char *const FIELD_NAMES[4] = {"x", "y", "z", "w"};

// Registry keys holding the metatables, so pushing a result avoids a string lookup.
char VEC_MARKERS[3];

constexpr uint32_t VEC_MAGIC = 0x56656300u;

template <size_t N>
struct VecUser
{
	Vec<N> value;
	uint32_t magic;
};

template <size_t N>
struct VecInfo;

template <>
struct VecInfo<2>
{
	static constexpr const char *metatable = "lovex.Vec2";
	static constexpr const char *name = "Vec2";
};

template <>
struct VecInfo<3>
{
	static constexpr const char *metatable = "lovex.Vec3";
	static constexpr const char *name = "Vec3";
};

template <>
struct VecInfo<4>
{
	static constexpr const char *metatable = "lovex.Vec4";
	static constexpr const char *name = "Vec4";
};

template <size_t N>
void pushRaw(lua_State *L, const Vec<N> &v)
{
	VecUser<N> *user = static_cast<VecUser<N> *>(lua_newuserdatauv(L, sizeof(VecUser<N>), 0));
	user->value = v;
	user->magic = VEC_MAGIC + (uint32_t) N;
	lua_rawgetp(L, LUA_REGISTRYINDEX, &VEC_MARKERS[N - 2]);
	lua_setmetatable(L, -2);
}

// The payload has a fixed size and a magic tag, so a wrong argument is rejected without a
// metatable lookup. Error paths fall back to the full check.
template <size_t N>
Vec<N> *tryCheck(lua_State *L, int idx)
{
	void *mem = lua_touserdata(L, idx);
	if (mem == nullptr || lua_rawlen(L, idx) != sizeof(VecUser<N>))
		return nullptr;
	VecUser<N> *user = static_cast<VecUser<N> *>(mem);
	if (user->magic != VEC_MAGIC + (uint32_t) N)
		return nullptr;
	return &user->value;
}

template <size_t N>
Vec<N> *check(lua_State *L, int idx)
{
	if (Vec<N> *v = tryCheck<N>(L, idx))
		return v;
	luaL_error(L, "bad argument #%d (%s expected)", idx, VecInfo<N>::name);
	return nullptr;
}

template <size_t N>
bool isVec(lua_State *L, int idx)
{
	return tryCheck<N>(L, idx) != nullptr;
}

template <size_t N>
bool indexField(lua_State *L, const Vec<N> *v)
{
	if (lua_type(L, 2) != LUA_TSTRING)
		return false;
	size_t len;
	const char *key = lua_tolstring(L, 2, &len);
	if (len != 1)
		return false;
	char c = key[0];
	if (c == 'x' && N >= 1) { lua_pushnumber(L, (*v)[0]); return true; }
	if (c == 'y' && N >= 2) { lua_pushnumber(L, (*v)[1]); return true; }
	if (c == 'z' && N >= 3) { lua_pushnumber(L, (*v)[2]); return true; }
	if (c == 'w' && N >= 4) { lua_pushnumber(L, (*v)[3]); return true; }
	return false;
}

template <size_t N>
int vecIndex(lua_State *L)
{
	// Field names are one character and method names are longer, so a method lookup does
	// not need to unpack the vector at all. The key is already on top of the stack, so the
	// method table lookup consumes it directly.
	size_t len = 0;
	const char *key = lua_tolstring(L, 2, &len);
	if (key != nullptr && len == 1 && indexField<N>(L, check<N>(L, 1)))
		return 1;
	lua_rawget(L, lua_upvalueindex(1));
	return 1;
}

template <size_t N>
int vecNewIndex(lua_State *L)
{
	Vec<N> *v = check<N>(L, 1);
	size_t len;
	const char *key = luaL_checklstring(L, 2, &len);
	size_t index = N;
	if (len == 1)
	{
		switch (key[0])
		{
			case 'x': index = 0; break;
			case 'y': if (N >= 2) index = 1; break;
			case 'z': if (N >= 3) index = 2; break;
			case 'w': if (N >= 4) index = 3; break;
			default: break;
		}
	}
	if (index == N)
		return luaL_error(L, "%s has no field '%s'", VecInfo<N>::name, key);
	(*v)[index] = luaL_checknumber(L, 3);
	return 0;
}

template <size_t N>
int vecConstruct(lua_State *L)
{
	Vec<N> v;
	for (size_t i = 0; i < N; i++)
		v[i] = luaL_optnumber(L, (int) i + 2, 0.0);
	pushRaw(L, v);
	return 1;
}

template <size_t N>
int vecAdd(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	pushRaw(L, (*a) + (*b));
	return 1;
}

template <size_t N>
int vecSub(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	pushRaw(L, (*a) - (*b));
	return 1;
}

template <size_t N>
int vecUnm(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	pushRaw(L, -(*a));
	return 1;
}

template <size_t N>
int vecMul(lua_State *L)
{
	bool leftNumber = lua_type(L, 1) == LUA_TNUMBER;
	bool rightNumber = lua_type(L, 2) == LUA_TNUMBER;

	if (leftNumber && isVec<N>(L, 2))
	{
		double s = lua_tonumber(L, 1);
		pushRaw(L, (*check<N>(L, 2)) * s);
		return 1;
	}
	if (!leftNumber && rightNumber && isVec<N>(L, 1))
	{
		double s = lua_tonumber(L, 2);
		pushRaw(L, (*check<N>(L, 1)) * s);
		return 1;
	}
	if (isVec<N>(L, 1) && isVec<N>(L, 2))
	{
		pushRaw(L, check<N>(L, 1)->mulComponents(*check<N>(L, 2)));
		return 1;
	}
	return luaL_error(L, "%s * expects a number or another %s", VecInfo<N>::name, VecInfo<N>::name);
}

template <size_t N>
int vecDiv(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	if (lua_type(L, 2) == LUA_TNUMBER)
	{
		pushRaw(L, (*a) / lua_tonumber(L, 2));
		return 1;
	}
	if (isVec<N>(L, 2))
	{
		pushRaw(L, a->divComponents(*check<N>(L, 2)));
		return 1;
	}
	return luaL_error(L, "%s / expects a number or another %s", VecInfo<N>::name, VecInfo<N>::name);
}

template <size_t N>
int vecEq(lua_State *L)
{
	const Vec<N> *a = tryCheck<N>(L, 1);
	const Vec<N> *b = tryCheck<N>(L, 2);
	lua_pushboolean(L, a != nullptr && b != nullptr && a->equals(*b));
	return 1;
}

template <size_t N>
int vecCopy(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	pushRaw(L, *a);
	return 1;
}

template <size_t N>
int vecToString(lua_State *L)
{
	const Vec<N> *v = check<N>(L, 1);
	char buffer[160];
	int used = snprintf(buffer, sizeof(buffer), "%s(", VecInfo<N>::name);
	for (size_t i = 0; i < N; i++)
	{
		used += snprintf(buffer + used, sizeof(buffer) - (size_t) used, i == 0 ? "%.14g" : ", %.14g", (*v)[i]);
		if ((size_t) used >= sizeof(buffer))
			break;
	}
	snprintf(buffer + used, sizeof(buffer) - (size_t) used, ")");
	lua_pushlstring(L, buffer, strlen(buffer));
	return 1;
}

template <size_t N>
int vecLength(lua_State *L)
{
	lua_pushnumber(L, check<N>(L, 1)->length());
	return 1;
}

template <size_t N>
int vecLengthSquared(lua_State *L)
{
	lua_pushnumber(L, check<N>(L, 1)->lengthSquared());
	return 1;
}

template <size_t N>
int vecDot(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	lua_pushnumber(L, a->dot(*b));
	return 1;
}

template <size_t N>
int vecDistance(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	lua_pushnumber(L, a->distance(*b));
	return 1;
}

template <size_t N>
int vecDistanceSquared(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	lua_pushnumber(L, a->distanceSquared(*b));
	return 1;
}

template <size_t N>
int vecNormalized(lua_State *L)
{
	pushRaw(L, check<N>(L, 1)->normalized());
	return 1;
}

template <size_t N>
int vecLerp(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	double t = luaL_checknumber(L, 3);
	pushRaw(L, a->lerp(*b, t));
	return 1;
}

template <size_t N>
int vecUnpack(lua_State *L)
{
	const Vec<N> *a = check<N>(L, 1);
	for (size_t i = 0; i < N; i++)
		lua_pushnumber(L, (*a)[i]);
	return (int) N;
}

template <size_t N>
int vecSet(lua_State *L)
{
	Vec<N> *a = check<N>(L, 1);
	for (size_t i = 0; i < N; i++)
		(*a)[i] = luaL_checknumber(L, (int) i + 2);
	lua_pushvalue(L, 1);
	return 1;
}

template <size_t N>
int vecSelfAdd(lua_State *L)
{
	Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	(*a) += *b;
	lua_pushvalue(L, 1);
	return 1;
}

template <size_t N>
int vecSelfSub(lua_State *L)
{
	Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	(*a) -= *b;
	lua_pushvalue(L, 1);
	return 1;
}

template <size_t N>
int vecScale(lua_State *L)
{
	Vec<N> *a = check<N>(L, 1);
	(*a) *= luaL_checknumber(L, 2);
	lua_pushvalue(L, 1);
	return 1;
}

template <size_t N>
int vecAddScaled(lua_State *L)
{
	Vec<N> *a = check<N>(L, 1);
	const Vec<N> *b = check<N>(L, 2);
	a->addScaled(*b, luaL_checknumber(L, 3));
	lua_pushvalue(L, 1);
	return 1;
}

template <size_t N>
int vecSelfNormalize(lua_State *L)
{
	Vec<N> *a = check<N>(L, 1);
	*a = a->normalized();
	lua_pushvalue(L, 1);
	return 1;
}

template <size_t N>
int vecType(lua_State *L)
{
	check<N>(L, 1);
	lua_pushstring(L, VecInfo<N>::name);
	return 1;
}

int vecClampLength(lua_State *L)
{
	const Vec2 *v2 = nullptr;
	(void) v2;
	if (isVec2(L, 1))
	{
		Vec2 v = *checkVec2(L, 1);
		double maxLength = luaL_checknumber(L, 2);
		if (maxLength < 0.0)
			return luaL_error(L, "max length must be non-negative");
		pushVec2(L, v.clampLength(maxLength));
		return 1;
	}
	if (isVec<3>(L, 1))
	{
		Vec3 v = *checkVec3(L, 1);
		double maxLength = luaL_checknumber(L, 2);
		if (maxLength < 0.0)
			return luaL_error(L, "max length must be non-negative");
		pushVec3(L, v.clampLength(maxLength));
		return 1;
	}
	if (isVec<4>(L, 1))
	{
		Vec4 v = *checkVec4(L, 1);
		double maxLength = luaL_checknumber(L, 2);
		if (maxLength < 0.0)
			return luaL_error(L, "max length must be non-negative");
		pushVec4(L, v.clampLength(maxLength));
		return 1;
	}
	return luaL_error(L, "vec:clampLength expects a vector");
}

int vecProject(lua_State *L)
{
	if (isVec2(L, 1) && isVec2(L, 2))
	{
		pushVec2(L, checkVec2(L, 1)->project(*checkVec2(L, 2)));
		return 1;
	}
	if (isVec<3>(L, 1) && isVec<3>(L, 2))
	{
		pushVec3(L, checkVec3(L, 1)->project(*checkVec3(L, 2)));
		return 1;
	}
	if (isVec<4>(L, 1) && isVec<4>(L, 2))
	{
		pushVec4(L, checkVec4(L, 1)->project(*checkVec4(L, 2)));
		return 1;
	}
	return luaL_error(L, "vec:project expects two vectors of the same width");
}

int vecReflect(lua_State *L)
{
	if (isVec2(L, 1) && isVec2(L, 2))
	{
		pushVec2(L, checkVec2(L, 1)->reflect(*checkVec2(L, 2)));
		return 1;
	}
	if (isVec<3>(L, 1) && isVec<3>(L, 2))
	{
		pushVec3(L, checkVec3(L, 1)->reflect(*checkVec3(L, 2)));
		return 1;
	}
	if (isVec<4>(L, 1) && isVec<4>(L, 2))
	{
		pushVec4(L, checkVec4(L, 1)->reflect(*checkVec4(L, 2)));
		return 1;
	}
	return luaL_error(L, "vec:reflect expects two vectors of the same width");
}

int vec2Perp(lua_State *L)
{
	Vec2 v = *checkVec2(L, 1);
	pushVec2(L, v.perp());
	return 1;
}

int vec2Angle(lua_State *L)
{
	lua_pushnumber(L, checkVec2(L, 1)->angle());
	return 1;
}

int vec2Rotated(lua_State *L)
{
	Vec2 v = *checkVec2(L, 1);
	pushVec2(L, v.rotated(luaL_checknumber(L, 2)));
	return 1;
}

int vec2Rotate(lua_State *L)
{
	Vec2 *v = checkVec2(L, 1);
	v->rotate(luaL_checknumber(L, 2));
	lua_pushvalue(L, 1);
	return 1;
}

int vec2AngleTo(lua_State *L)
{
	lua_pushnumber(L, checkVec2(L, 1)->angleTo(*checkVec2(L, 2)));
	return 1;
}

int mathClamp(lua_State *L)
{
	double value = luaL_checknumber(L, 1);
	double min = luaL_checknumber(L, 2);
	double max = luaL_checknumber(L, 3);
	if (min > max)
		lua_pushnumber(L, (min + max) * 0.5);
	else
		lua_pushnumber(L, std::max(min, std::min(value, max)));
	return 1;
}

int mathLerp(lua_State *L)
{
	double a = luaL_checknumber(L, 1);
	double b = luaL_checknumber(L, 2);
	double t = luaL_checknumber(L, 3);
	lua_pushnumber(L, a + (b - a) * t);
	return 1;
}

int mathInverseLerp(lua_State *L)
{
	double a = luaL_checknumber(L, 1);
	double b = luaL_checknumber(L, 2);
	double value = luaL_checknumber(L, 3);
	if (a == b)
		lua_pushnil(L);
	else
		lua_pushnumber(L, (value - a) / (b - a));
	return 1;
}

int mathSmoothstep(lua_State *L)
{
	double a = luaL_checknumber(L, 1);
	double b = luaL_checknumber(L, 2);
	double value = luaL_checknumber(L, 3);
	double t;
	if (a == b)
		t = value < a ? 0.0 : 1.0;
	else
		t = std::max(0.0, std::min(1.0, (value - a) / (b - a)));
	lua_pushnumber(L, t * t * (3.0 - 2.0 * t));
	return 1;
}

int mathRemap(lua_State *L)
{
	double v = luaL_checknumber(L, 1);
	double inMin = luaL_checknumber(L, 2);
	double inMax = luaL_checknumber(L, 3);
	double outMin = luaL_checknumber(L, 4);
	double outMax = luaL_checknumber(L, 5);
	if (inMin == inMax)
		lua_pushnumber(L, outMin);
	else
		lua_pushnumber(L, outMin + (v - inMin) / (inMax - inMin) * (outMax - outMin));
	return 1;
}

int mathSign(lua_State *L)
{
	double v = luaL_checknumber(L, 1);
	lua_pushinteger(L, v > 0.0 ? 1 : (v < 0.0 ? -1 : 0));
	return 1;
}

int mathRound(lua_State *L)
{
	double value = luaL_checknumber(L, 1);
	int places = (int) luaL_optinteger(L, 2, 0);
	double mult = std::pow(10.0, (double) places);
	lua_pushnumber(L, std::floor(value * mult + 0.5) / mult);
	return 1;
}

int mathWrap(lua_State *L)
{
	double value = luaL_checknumber(L, 1);
	double min = luaL_checknumber(L, 2);
	double max = luaL_checknumber(L, 3);
	if (max < min)
		return luaL_error(L, "max must be greater than or equal to min");
	if (max == min)
	{
		lua_pushnumber(L, min);
		return 1;
	}
	double range = max - min;
	double result = std::fmod(value - min, range);
	if (result < 0.0)
		result += range;
	lua_pushnumber(L, result + min);
	return 1;
}

int mathPingpong(lua_State *L)
{
	double value = luaL_checknumber(L, 1);
	double length = luaL_checknumber(L, 2);
	if (length <= 0.0)
	{
		lua_pushnumber(L, 0.0);
		return 1;
	}
	double t = std::fmod(value, length * 2.0);
	if (t < 0.0)
		t += length * 2.0;
	if (t > length)
		t = length * 2.0 - t;
	lua_pushnumber(L, t);
	return 1;
}

int mathApproach(lua_State *L)
{
	double current = luaL_checknumber(L, 1);
	double target = luaL_checknumber(L, 2);
	double step = luaL_checknumber(L, 3);
	if (step < 0.0)
		return luaL_error(L, "step must be non-negative");
	if (current < target)
		lua_pushnumber(L, std::min(current + step, target));
	else
		lua_pushnumber(L, std::max(current - step, target));
	return 1;
}

int mathApproximately(lua_State *L)
{
	double a = luaL_checknumber(L, 1);
	double b = luaL_checknumber(L, 2);
	double epsilon = luaL_optnumber(L, 3, 1e-6);
	lua_pushboolean(L, std::fabs(a - b) <= std::fabs(epsilon));
	return 1;
}

int mathNormalizeAngle(lua_State *L)
{
	double value = luaL_checknumber(L, 1);
	double pi = 3.14159265358979323846;
	double result = std::fmod(value + pi, pi * 2.0);
	if (result < 0.0)
		result += pi * 2.0;
	result -= pi;
	lua_pushnumber(L, result);
	return 1;
}

int mathAngleDelta(lua_State *L)
{
	double from = luaL_checknumber(L, 1);
	double to = luaL_checknumber(L, 2);
	double pi = 3.14159265358979323846;
	double result = std::fmod(to - from + pi, pi * 2.0);
	if (result < 0.0)
		result += pi * 2.0;
	lua_pushnumber(L, result - pi);
	return 1;
}

int mathLerpAngle(lua_State *L)
{
	double a = luaL_checknumber(L, 1);
	double b = luaL_checknumber(L, 2);
	double t = luaL_checknumber(L, 3);
	double pi = 3.14159265358979323846;
	double delta = std::fmod(b - a + pi, pi * 2.0);
	if (delta < 0.0)
		delta += pi * 2.0;
	delta -= pi;
	lua_pushnumber(L, a + delta * t);
	return 1;
}

int mathDistance(lua_State *L)
{
	double x1 = luaL_checknumber(L, 1);
	double y1 = luaL_checknumber(L, 2);
	double x2 = luaL_checknumber(L, 3);
	double y2 = luaL_checknumber(L, 4);
	double dx = x2 - x1;
	double dy = y2 - y1;
	lua_pushnumber(L, std::sqrt(dx * dx + dy * dy));
	return 1;
}

int mathVec2FromAngle(lua_State *L)
{
	double angle = luaL_checknumber(L, 1);
	double radius = luaL_optnumber(L, 2, 1.0);
	pushVec2(L, Vec2(std::cos(angle) * radius, std::sin(angle) * radius));
	return 1;
}

int mathPolarVec2(lua_State *L)
{
	double angle = luaL_checknumber(L, 1);
	double radius = luaL_optnumber(L, 2, 1.0);
	pushRaw<2>(L, Vec2(std::cos(angle) * radius, std::sin(angle) * radius));
	return 1;
}

int vec2Cross(lua_State *L)
{
	const Vec2 *a = checkVec2(L, 1);
	const Vec2 *b = checkVec2(L, 2);
	lua_pushnumber(L, a->cross(*b));
	return 1;
}

int vec3Cross(lua_State *L)
{
	const Vec3 *a = checkVec3(L, 1);
	const Vec3 *b = checkVec3(L, 2);
	pushRaw(L, a->cross(*b));
	return 1;
}

template <size_t N>
const luaL_Reg *methodsFor();

template <>
const luaL_Reg *methodsFor<2>()
{
	static const luaL_Reg methods[] = {
		{"copy", vecCopy<2>},
		{"length", vecLength<2>},
		{"lengthSquared", vecLengthSquared<2>},
		{"dot", vecDot<2>},
		{"distance", vecDistance<2>},
		{"distanceSquared", vecDistanceSquared<2>},
		{"normalized", vecNormalized<2>},
		{"lerp", vecLerp<2>},
		{"unpack", vecUnpack<2>},
		{"cross", vec2Cross},
		{"perp", vec2Perp},
		{"angle", vec2Angle},
		{"rotated", vec2Rotated},
		{"rotate", vec2Rotate},
		{"angleTo", vec2AngleTo},
		{"clampLength", vecClampLength},
		{"project", vecProject},
		{"reflect", vecReflect},
		{"set", vecSet<2>},
		{"add", vecSelfAdd<2>},
		{"sub", vecSelfSub<2>},
		{"scale", vecScale<2>},
		{"addScaled", vecAddScaled<2>},
		{"normalize", vecSelfNormalize<2>},
		{"type", vecType<2>},
		{0, 0}
	};
	return methods;
}

template <>
const luaL_Reg *methodsFor<3>()
{
	static const luaL_Reg methods[] = {
		{"copy", vecCopy<3>},
		{"length", vecLength<3>},
		{"lengthSquared", vecLengthSquared<3>},
		{"dot", vecDot<3>},
		{"distance", vecDistance<3>},
		{"distanceSquared", vecDistanceSquared<3>},
		{"normalized", vecNormalized<3>},
		{"lerp", vecLerp<3>},
		{"unpack", vecUnpack<3>},
		{"cross", vec3Cross},
		{"clampLength", vecClampLength},
		{"project", vecProject},
		{"reflect", vecReflect},
		{"set", vecSet<3>},
		{"add", vecSelfAdd<3>},
		{"sub", vecSelfSub<3>},
		{"scale", vecScale<3>},
		{"addScaled", vecAddScaled<3>},
		{"normalize", vecSelfNormalize<3>},
		{"type", vecType<3>},
		{0, 0}
	};
	return methods;
}

template <>
const luaL_Reg *methodsFor<4>()
{
	static const luaL_Reg methods[] = {
		{"copy", vecCopy<4>},
		{"length", vecLength<4>},
		{"lengthSquared", vecLengthSquared<4>},
		{"dot", vecDot<4>},
		{"distance", vecDistance<4>},
		{"distanceSquared", vecDistanceSquared<4>},
		{"normalized", vecNormalized<4>},
		{"lerp", vecLerp<4>},
		{"unpack", vecUnpack<4>},
		{"clampLength", vecClampLength},
		{"project", vecProject},
		{"reflect", vecReflect},
		{"set", vecSet<4>},
		{"add", vecSelfAdd<4>},
		{"sub", vecSelfSub<4>},
		{"scale", vecScale<4>},
		{"addScaled", vecAddScaled<4>},
		{"normalize", vecSelfNormalize<4>},
		{"type", vecType<4>},
		{0, 0}
	};
	return methods;
}

template <size_t N>
void registerVec(lua_State *L, int moduleIndex)
{
	lua_newtable(L); // method table
	int methodsIndex = lua_gettop(L);
	luaL_setfuncs(L, methodsFor<N>(), 0);

	luaL_newmetatable(L, VecInfo<N>::metatable);

	lua_pushvalue(L, methodsIndex);
	lua_pushcclosure(L, vecIndex<N>, 1);
	lua_setfield(L, -2, "__index");

	lua_pushcfunction(L, vecNewIndex<N>);
	lua_setfield(L, -2, "__newindex");
	lua_pushcfunction(L, vecAdd<N>);
	lua_setfield(L, -2, "__add");
	lua_pushcfunction(L, vecSub<N>);
	lua_setfield(L, -2, "__sub");
	lua_pushcfunction(L, vecUnm<N>);
	lua_setfield(L, -2, "__unm");
	lua_pushcfunction(L, vecMul<N>);
	lua_setfield(L, -2, "__mul");
	lua_pushcfunction(L, vecDiv<N>);
	lua_setfield(L, -2, "__div");
	lua_pushcfunction(L, vecEq<N>);
	lua_setfield(L, -2, "__eq");
	lua_pushcfunction(L, vecToString<N>);
	lua_setfield(L, -2, "__tostring");
	lua_pushstring(L, VecInfo<N>::name);
	lua_setfield(L, -2, "__name");

	// Registry marker used when pushing a vector.
	lua_pushvalue(L, -1);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &VEC_MARKERS[N - 2]);
	lua_pop(L, 1);
	lua_remove(L, methodsIndex);

	lua_newtable(L);
	lua_newtable(L);
	lua_pushcfunction(L, vecConstruct<N>);
	lua_setfield(L, -2, "__call");
	lua_setmetatable(L, -2);
	// The same methods sit on the constructor table, so a hot loop can bind one C
	// function once and skip the per-call method lookup through __index.
	luaL_setfuncs(L, methodsFor<N>(), 0);
	lua_setfield(L, moduleIndex, VecInfo<N>::name);
}

} // namespace

void pushVec2(lua_State *L, const Vec2 &v) { pushRaw<2>(L, v); }
void pushVec3(lua_State *L, const Vec3 &v) { pushRaw<3>(L, v); }
void pushVec4(lua_State *L, const Vec4 &v) { pushRaw<4>(L, v); }
Vec2 *checkVec2(lua_State *L, int idx) { return check<2>(L, idx); }
Vec3 *checkVec3(lua_State *L, int idx) { return check<3>(L, idx); }
Vec4 *checkVec4(lua_State *L, int idx) { return check<4>(L, idx); }
bool isVec2(lua_State *L, int idx) { return isVec<2>(L, idx); }

extern "C" int luaopen_lovex_math(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIndex = lua_gettop(L);

	registerVec<2>(L, moduleIndex);
	registerVec<3>(L, moduleIndex);
	registerVec<4>(L, moduleIndex);

	lua_getfield(L, moduleIndex, "Vec2");
	lua_pushcfunction(L, mathVec2FromAngle);
	lua_setfield(L, -2, "fromAngle");
	lua_pop(L, 1);

	static const luaL_Reg mathFunctions[] = {
		{"polarVec2", mathPolarVec2},
		{"clamp", mathClamp},
		{"lerp", mathLerp},
		{"inverseLerp", mathInverseLerp},
		{"smoothstep", mathSmoothstep},
		{"remap", mathRemap},
		{"sign", mathSign},
		{"round", mathRound},
		{"wrap", mathWrap},
		{"pingpong", mathPingpong},
		{"approach", mathApproach},
		{"approximately", mathApproximately},
		{"normalizeAngle", mathNormalizeAngle},
		{"angleDelta", mathAngleDelta},
		{"lerpAngle", mathLerpAngle},
		{"distance", mathDistance},
		{0, 0}
	};
	luaL_setfuncs(L, mathFunctions, 0);

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "math");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
