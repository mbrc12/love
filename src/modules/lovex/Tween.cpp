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

#include "Tween.h"

// STD
#include <cmath>

namespace love
{
namespace lovex
{

namespace
{

double linear(double t) { return t; }

double quadIn(double t) { return t * t; }
double quadOut(double t) { return 1.0 - (1.0 - t) * (1.0 - t); }
double quadInOut(double t)
{
	return t < 0.5 ? 2.0 * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 2.0) / 2.0;
}

double cubicIn(double t) { return t * t * t; }
double cubicOut(double t) { double u = 1.0 - t; return 1.0 - u * u * u; }
double cubicInOut(double t)
{
	return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
}

double quartIn(double t) { return t * t * t * t; }
double quartOut(double t) { double u = 1.0 - t; double u2 = u * u; return 1.0 - u2 * u2; }
double quartInOut(double t)
{
	return t < 0.5 ? 8.0 * t * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 4.0) / 2.0;
}

double quintIn(double t) { return t * t * t * t * t; }
double quintOut(double t) { double u = 1.0 - t; double u2 = u * u; return 1.0 - u2 * u2 * u; }
double quintInOut(double t)
{
	return t < 0.5 ? 16.0 * t * t * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 5.0) / 2.0;
}

double sineIn(double t) { return 1.0 - std::cos(t * 3.14159265358979323846 / 2.0); }
double sineOut(double t) { return std::sin(t * 3.14159265358979323846 / 2.0); }
double sineInOut(double t)
{
	return -(std::cos(3.14159265358979323846 * t) - 1.0) / 2.0;
}

double expoIn(double t)
{
	return t == 0.0 ? 0.0 : std::pow(2.0, 10.0 * (t - 1.0));
}
double expoOut(double t)
{
	return t == 1.0 ? 1.0 : 1.0 - std::pow(2.0, -10.0 * t);
}
double expoInOut(double t)
{
	if (t == 0.0)
		return 0.0;
	if (t == 1.0)
		return 1.0;
	return t < 0.5 ? std::pow(2.0, 20.0 * t - 10.0) / 2.0
	               : (2.0 - std::pow(2.0, -20.0 * t + 10.0)) / 2.0;
}

double circIn(double t) { return 1.0 - std::sqrt(1.0 - std::pow(t, 2.0)); }
double circOut(double t) { return std::sqrt(1.0 - std::pow(t - 1.0, 2.0)); }
double circInOut(double t)
{
	if (t < 0.5)
		return (1.0 - std::sqrt(1.0 - std::pow(2.0 * t, 2.0))) / 2.0;
	return (std::sqrt(1.0 - std::pow(-2.0 * t + 2.0, 2.0)) + 1.0) / 2.0;
}

constexpr double BACK_C1 = 1.70158;
constexpr double BACK_C2 = BACK_C1 * 1.525;
constexpr double BACK_C3 = BACK_C1 + 1.0;

double backIn(double t) { return BACK_C3 * t * t * t - BACK_C1 * t * t; }
double backOut(double t)
{
	return 1.0 + BACK_C3 * std::pow(t - 1.0, 3.0) + BACK_C1 * std::pow(t - 1.0, 2.0);
}
double backInOut(double t)
{
	if (t < 0.5)
		return (std::pow(2.0 * t, 2.0) * ((BACK_C2 + 1.0) * 2.0 * t - BACK_C2)) / 2.0;
	return (std::pow(2.0 * t - 2.0, 2.0) * ((BACK_C2 + 1.0) * (t * 2.0 - 2.0) + BACK_C2) + 2.0) / 2.0;
}

constexpr double ELASTIC_C4 = (2.0 * 3.14159265358979323846) / 3.0;
constexpr double ELASTIC_C5 = (2.0 * 3.14159265358979323846) / 4.5;

double elasticIn(double t)
{
	if (t == 0.0 || t == 1.0)
		return t;
	return -std::pow(2.0, 10.0 * t - 10.0) * std::sin((t * 10.0 - 10.75) * ELASTIC_C4);
}
double elasticOut(double t)
{
	if (t == 0.0 || t == 1.0)
		return t;
	return std::pow(2.0, -10.0 * t) * std::sin((t * 10.0 - 0.75) * ELASTIC_C5) + 1.0;
}
double elasticInOut(double t)
{
	if (t == 0.0 || t == 1.0)
		return t;
	if (t < 0.5)
		return -(std::pow(2.0, 20.0 * t - 10.0) * std::sin((20.0 * t - 11.125) * ELASTIC_C5)) / 2.0;
	return (std::pow(2.0, -20.0 * t + 10.0) * std::sin((20.0 * t - 11.125) * ELASTIC_C5)) / 2.0 + 1.0;
}

double bounceOut(double t)
{
	constexpr double n1 = 7.5625;
	constexpr double d1 = 2.75;
	if (t < 1.0 / d1)
		return n1 * t * t;
	if (t < 2.0 / d1)
	{
		double u = t - 1.5 / d1;
		return n1 * u * u + 0.75;
	}
	if (t < 2.5 / d1)
	{
		double u = t - 2.25 / d1;
		return n1 * u * u + 0.9375;
	}
	double u = t - 2.625 / d1;
	return n1 * u * u + 0.984375;
}
double bounceIn(double t) { return 1.0 - bounceOut(1.0 - t); }
double bounceInOut(double t)
{
	if (t < 0.5)
		return (1.0 - bounceOut(1.0 - 2.0 * t)) / 2.0;
	return (1.0 + bounceOut(2.0 * t - 1.0)) / 2.0;
}

template <double (*Fn)(double)>
int tweenFunction(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TNUMBER)
		return luaL_error(L, "tween value must be a finite number");
	double t = lua_tonumber(L, 1);
	if (!std::isfinite(t))
		return luaL_error(L, "tween value must be a finite number");
	lua_pushnumber(L, Fn(t));
	return 1;
}

const luaL_Reg functions[] = {
	{"linear", tweenFunction<linear>},
	{"quadIn", tweenFunction<quadIn>},
	{"quadOut", tweenFunction<quadOut>},
	{"quadInOut", tweenFunction<quadInOut>},
	{"cubicIn", tweenFunction<cubicIn>},
	{"cubicOut", tweenFunction<cubicOut>},
	{"cubicInOut", tweenFunction<cubicInOut>},
	{"quartIn", tweenFunction<quartIn>},
	{"quartOut", tweenFunction<quartOut>},
	{"quartInOut", tweenFunction<quartInOut>},
	{"quintIn", tweenFunction<quintIn>},
	{"quintOut", tweenFunction<quintOut>},
	{"quintInOut", tweenFunction<quintInOut>},
	{"sineIn", tweenFunction<sineIn>},
	{"sineOut", tweenFunction<sineOut>},
	{"sineInOut", tweenFunction<sineInOut>},
	{"expoIn", tweenFunction<expoIn>},
	{"expoOut", tweenFunction<expoOut>},
	{"expoInOut", tweenFunction<expoInOut>},
	{"circIn", tweenFunction<circIn>},
	{"circOut", tweenFunction<circOut>},
	{"circInOut", tweenFunction<circInOut>},
	{"backIn", tweenFunction<backIn>},
	{"backOut", tweenFunction<backOut>},
	{"backInOut", tweenFunction<backInOut>},
	{"elasticIn", tweenFunction<elasticIn>},
	{"elasticOut", tweenFunction<elasticOut>},
	{"elasticInOut", tweenFunction<elasticInOut>},
	{"bounceIn", tweenFunction<bounceIn>},
	{"bounceOut", tweenFunction<bounceOut>},
	{"bounceInOut", tweenFunction<bounceInOut>},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_tween(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, functions, 0);
	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "tween");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
