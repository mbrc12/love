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

#include "wrap_Random.h"
#include "Random.h"
#include "wrap_Math.h"

// LOVE
#include "common/Exception.h"

// SDL
#include <SDL3/SDL.h>

// STD
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>

namespace love
{
namespace lovex
{

namespace
{

const char *const RNG_MT = "lovex.random.RNG";
constexpr uint32_t RNG_MAGIC = 0x524e4700u;

struct RNGUser
{
	RNG *rng = nullptr;
	uint32_t magic = RNG_MAGIC;
};

void pushRNG(lua_State *L, RNG *rng)
{
	RNGUser *user = static_cast<RNGUser *>(lua_newuserdatauv(L, sizeof(RNGUser), 0));
	user->rng = rng;
	user->magic = RNG_MAGIC;
	luaL_setmetatable(L, RNG_MT);
}

RNG *checkRNG(lua_State *L, int idx)
{
	RNGUser *user = static_cast<RNGUser *>(luaL_checkudata(L, idx, RNG_MT));
	if (user->rng == nullptr || user->magic != RNG_MAGIC)
		luaL_error(L, "invalid lovex.random.RNG");
	return user->rng;
}

int rngGc(lua_State *L)
{
	RNGUser *user = static_cast<RNGUser *>(luaL_checkudata(L, 1, RNG_MT));
	delete user->rng;
	user->rng = nullptr;
	return 0;
}

uint64_t entropySeed()
{
	std::random_device device;
	uint64_t value = ((uint64_t) device() << 32) ^ (uint64_t) device();
	value ^= (uint64_t) SDL_GetPerformanceCounter();
	value ^= (uint64_t) std::chrono::high_resolution_clock::now().time_since_epoch().count();
	return value;
}

int rngConstruct(lua_State *L)
{
	const char *flavorName = luaL_checkstring(L, 2);
	RNG::Flavor flavor;
	if (!parseRNGFlavor(flavorName, flavor))
		return luaL_error(L, "unknown random flavor '%s'", flavorName);

	bool hasSeed = !lua_isnoneornil(L, 3);
	uint64_t seed = hasSeed ? (uint64_t) luaL_checkinteger(L, 3) : 0;

	RNG *rng = nullptr;
	try
	{
		if (hasSeed)
			rng = new RNG(flavor, seed);
		else
			rng = new RNG(flavor);
	}
	catch (const std::exception &e)
	{
		return luaL_error(L, "%s", e.what());
	}
	pushRNG(L, rng);
	return 1;
}

int rngRandom(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	int top = lua_gettop(L);
	if (top == 1)
	{
		lua_pushnumber(L, rng->random());
	}
	else if (top == 3)
	{
		double min = luaL_checknumber(L, 2);
		double max = luaL_checknumber(L, 3);
		if (min > max)
			return luaL_error(L, "random min must be <= max");
		if (min == max)
			lua_pushnumber(L, min);
		else
			lua_pushnumber(L, min + (max - min) * rng->random());
	}
	else
		return luaL_error(L, "random expects no arguments or (min, max)");
	return 1;
}

int rngInteger(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	lua_Integer min = luaL_checkinteger(L, 2);
	lua_Integer max = luaL_checkinteger(L, 3);
	if (min > max)
		return luaL_error(L, "integer min must be <= max");
	lua_pushinteger(L, (lua_Integer) rng->integer((int64_t) min, (int64_t) max));
	return 1;
}

int rngBool(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	double chance = (double) luaL_optnumber(L, 2, 0.5);
	if (chance < 0.0 || chance > 1.0)
		return luaL_error(L, "chance must be between 0 and 1");
	if (chance <= 0.0)
		lua_pushboolean(L, false);
	else if (chance >= 1.0)
		lua_pushboolean(L, true);
	else
		lua_pushboolean(L, rng->random() < chance);
	return 1;
}

int rngSign(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	lua_pushinteger(L, rng->random() < 0.5 ? -1 : 1);
	return 1;
}

void swapArray(lua_State *L, int table, int i, int j)
{
	if (i == j)
		return;
	lua_rawgeti(L, table, i);
	lua_rawgeti(L, table, j);
	lua_rawseti(L, table, i);
	lua_rawseti(L, table, j);
}

void shuffleTable(lua_State *L, int table, RNG *rng)
{
	size_t n = lua_rawlen(L, table);
	for (size_t i = n; i > 1; i--)
	{
		int64_t j = rng->integer(1, (int64_t) i);
		swapArray(L, table, (int) i, (int) j);
	}
}

int rngChoice(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	int array = lua_absindex(L, 2);
	size_t n = lua_rawlen(L, array);
	if (n == 0)
	{
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}

	int chosen = 0;
	if (lua_isnoneornil(L, 3))
	{
		chosen = (int) rng->integer(1, (int64_t) n);
	}
	else
	{
		luaL_checktype(L, 3, LUA_TTABLE);
		int probs = lua_absindex(L, 3);
		if (lua_rawlen(L, probs) != n)
			return luaL_error(L, "probability array length must match the choice array");

		double total = 0.0;
		int lastPositive = 0;
		for (size_t i = 1; i <= n; i++)
		{
			lua_rawgeti(L, probs, (int) i);
			double weight = luaL_checknumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(weight) || weight < 0.0)
				return luaL_error(L, "probabilities must be finite and non-negative");
			total += weight;
			if (!std::isfinite(total))
				return luaL_error(L, "probability sum is not finite");
			if (weight > 0.0)
				lastPositive = (int) i;
		}
		if (total <= 0.0)
			return luaL_error(L, "at least one probability must be positive");

		double roll = rng->random() * total;
		double cumulative = 0.0;
		for (size_t i = 1; i <= n; i++)
		{
			lua_rawgeti(L, probs, (int) i);
			cumulative += luaL_checknumber(L, -1);
			lua_pop(L, 1);
			if (chosen == 0 && roll < cumulative)
				chosen = (int) i;
		}
		if (chosen == 0)
			chosen = lastPositive;
	}

	lua_rawgeti(L, array, chosen);
	lua_pushinteger(L, chosen);
	return 2;
}

int rngShuffle(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	int table = lua_absindex(L, 2);
	shuffleTable(L, table, rng);
	lua_pushvalue(L, 2);
	return 1;
}

int rngShuffled(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	int source = lua_absindex(L, 2);
	size_t n = lua_rawlen(L, source);
	lua_createtable(L, (int) n, 0);
	int copy = lua_gettop(L);
	for (size_t i = 1; i <= n; i++)
	{
		lua_rawgeti(L, source, (int) i);
		lua_rawseti(L, copy, (int) i);
	}
	shuffleTable(L, copy, rng);
	return 1;
}

int rngSeed(lua_State *L)
{
	RNG *rng = checkRNG(L, 1);
	rng->seed((uint64_t) luaL_checkinteger(L, 2));
	lua_pushvalue(L, 1);
	return 1;
}

int rngFlavor(lua_State *L)
{
	lua_pushstring(L, checkRNG(L, 1)->flavorName());
	return 1;
}

int rngDirection(lua_State *L)
{
	pushVec2(L, checkRNG(L, 1)->direction());
	return 1;
}

const luaL_Reg rngMethods[] = {
	{"random", rngRandom},
	{"integer", rngInteger},
	{"bool", rngBool},
	{"sign", rngSign},
	{"choice", rngChoice},
	{"shuffle", rngShuffle},
	{"shuffled", rngShuffled},
	{"direction", rngDirection},
	{"seed", rngSeed},
	{"flavor", rngFlavor},
	{0, 0}
};

void installRNGMetatable(lua_State *L)
{
	luaL_newmetatable(L, RNG_MT);
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "__index");
	luaL_setfuncs(L, rngMethods, 0);
	lua_pushcfunction(L, rngGc);
	lua_setfield(L, -2, "__gc");
	lua_pushliteral(L, "lovex.RNG");
	lua_setfield(L, -2, "__name");
	lua_pop(L, 1);
}

} // namespace

extern "C" int luaopen_lovex_random(lua_State *L)
{
	installRNGMetatable(L);

	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIndex = lua_gettop(L);

	lua_newtable(L);
	lua_newtable(L);
	lua_pushcfunction(L, rngConstruct);
	lua_setfield(L, -2, "__call");
	lua_setmetatable(L, -2);
	lua_setfield(L, moduleIndex, "RNG");

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "random");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
