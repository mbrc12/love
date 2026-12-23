#include "wrap_Aabb.h"
#include "wrap_Math.h"
#include "AabbWorld.h"

// LOVE
#include "common/Color.h"
#include "common/Module.h"
#include "graphics/Graphics.h"
#include "math/Transform.h"

// STD
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace love
{
namespace lovex
{

namespace
{

const char *const AABB_MT = "lovex.AABB";

constexpr uint32_t AABB_MAGIC = 0x41626278u; // "Abbx"
char AABB_MARKER;

struct AabbUser
{
	Aabb box;
	uint32_t magic;
};

void pushRawAabb(lua_State *L, const Aabb &box)
{
	AabbUser *user = static_cast<AabbUser *>(lua_newuserdatauv(L, sizeof(AabbUser), 0));
	user->box = box;
	user->magic = AABB_MAGIC;
	lua_rawgetp(L, LUA_REGISTRYINDEX, &AABB_MARKER);
	lua_setmetatable(L, -2);
}

Aabb *checkRawAabb(lua_State *L, int idx)
{
	void *mem = lua_touserdata(L, idx);
	if (mem != nullptr && lua_rawlen(L, idx) == sizeof(AabbUser))
	{
		AabbUser *user = static_cast<AabbUser *>(mem);
		if (user->magic == AABB_MAGIC)
			return &user->box;
	}
	luaL_error(L, "bad argument #%d (AABB expected)", idx);
	return nullptr;
}

bool isAabb(lua_State *L, int idx)
{
	void *mem = lua_touserdata(L, idx);
	if (mem == nullptr || lua_rawlen(L, idx) != sizeof(AabbUser))
		return false;
	return static_cast<AabbUser *>(mem)->magic == AABB_MAGIC;
}

Aabb *checkAabbPtr(lua_State *L, int idx)
{
	return checkRawAabb(L, idx);
}

uint32_t readMask(lua_State *L, int idx)
{
	lua_Integer value = luaL_checkinteger(L, idx);
	return (uint32_t) value;
}

// --- settings helpers -----------------------------------------------------------------------

int readIntField(lua_State *L, int tableIdx, const char *name, int fallback)
{
	lua_getfield(L, tableIdx, name);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return fallback;
	}
	if (lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 1);
		luaL_error(L, "%s must be a positive integer", name);
		return fallback;
	}
	lua_Number value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!(value >= 1.0) || std::floor((double) value) != (double) value || value > 1e9)
		luaL_error(L, "%s must be a positive integer", name);
	return (int) value;
}

Broadphase readBroadphase(lua_State *L, int idx)
{
	if (lua_type(L, idx) == LUA_TSTRING)
	{
		const char *mode = lua_tostring(L, idx);
		if (strcmp(mode, "grid") == 0)
			return Broadphase::Grid;
		if (strcmp(mode, "bvh") == 0)
			return Broadphase::Bvh;
	}

	luaL_error(L, "mode must be 'grid' or 'bvh'");
	return Broadphase::Grid;
}

void readWorldSettings(lua_State *L, int settingsIdx, Broadphase &broadphase, int &cellSize, int &largeBodyMinCells, int &longPathMinCells)
{
	cellSize = 64;
	largeBodyMinCells = 64;
	longPathMinCells = 256;
	broadphase = Broadphase::Grid;

	if (settingsIdx == 0)
		return;

	if (lua_type(L, settingsIdx) == LUA_TSTRING)
	{
		broadphase = readBroadphase(L, settingsIdx);
		return;
	}

	if (!lua_istable(L, settingsIdx))
		return;

	lua_getfield(L, settingsIdx, "mode");
	if (!lua_isnil(L, -1))
		broadphase = readBroadphase(L, -1);
	lua_pop(L, 1);

	cellSize = readIntField(L, settingsIdx, "cellSize", cellSize);
	largeBodyMinCells = readIntField(L, settingsIdx, "largeBodyMinCells", largeBodyMinCells);
	longPathMinCells = readIntField(L, settingsIdx, "longPathMinCells", longPathMinCells);
}

// --- AABB userdata --------------------------------------------------------------------------

int aabbIndex(lua_State *L)
{
	size_t len = 0;
	const char *key = lua_tolstring(L, 2, &len);
	if (key != nullptr && len == 1)
	{
		Aabb *box = checkRawAabb(L, 1);
		switch (key[0])
		{
			case 'x': lua_pushnumber(L, box->x); return 1;
			case 'y': lua_pushnumber(L, box->y); return 1;
			case 'w': lua_pushnumber(L, box->w); return 1;
			case 'h': lua_pushnumber(L, box->h); return 1;
			default: break;
		}
	}
	lua_rawget(L, lua_upvalueindex(1));
	return 1;
}

int aabbNewIndex(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	size_t len;
	const char *key = luaL_checklstring(L, 2, &len);
	double value = luaL_checknumber(L, 3);
	if (len == 1 && key[0] == 'x') box->x = value;
	else if (len == 1 && key[0] == 'y') box->y = value;
	else if (len == 1 && key[0] == 'w') box->w = value < 0.0 ? 0.0 : value;
	else if (len == 1 && key[0] == 'h') box->h = value < 0.0 ? 0.0 : value;
	else return luaL_error(L, "AABB has no field '%s'", key);
	return 0;
}

int aabbConstruct(lua_State *L)
{
	if (isVec2(L, 2) && isVec2(L, 3))
	{
		const Vec2 *pos = checkVec2(L, 2);
		const Vec2 *size = checkVec2(L, 3);
		pushRawAabb(L, Aabb(pos->x, pos->y, size->x, size->y));
		return 1;
	}
	double x = luaL_optnumber(L, 2, 0.0);
	double y = luaL_optnumber(L, 3, 0.0);
	double w = luaL_optnumber(L, 4, 0.0);
	double h = luaL_optnumber(L, 5, 0.0);
	pushRawAabb(L, Aabb(x, y, w, h));
	return 1;
}

int aabbSet(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	double x = luaL_checknumber(L, 2);
	double y = luaL_checknumber(L, 3);
	double w = luaL_checknumber(L, 4);
	double h = luaL_checknumber(L, 5);
	*box = Aabb(x, y, w, h);
	lua_pushvalue(L, 1);
	return 1;
}

int aabbSetCenter(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	const Vec2 *center = checkVec2(L, 2);
	box->x = center->x - box->w * 0.5;
	box->y = center->y - box->h * 0.5;
	lua_pushvalue(L, 1);
	return 1;
}

int aabbSetSize(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	const Vec2 *size = checkVec2(L, 2);
	box->w = size->x < 0.0 ? 0.0 : size->x;
	box->h = size->y < 0.0 ? 0.0 : size->y;
	lua_pushvalue(L, 1);
	return 1;
}

int aabbMove(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	const Vec2 *delta = checkVec2(L, 2);
	box->x += delta->x;
	box->y += delta->y;
	lua_pushvalue(L, 1);
	return 1;
}

int aabbIncludePoint(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	const Vec2 *point = checkVec2(L, 2);
	box->includePoint(point->x, point->y);
	lua_pushvalue(L, 1);
	return 1;
}

int aabbMerge(lua_State *L)
{
	Aabb *box = checkRawAabb(L, 1);
	const Aabb *other = checkRawAabb(L, 2);
	box->includeBox(*other);
	lua_pushvalue(L, 1);
	return 1;
}

int aabbGetCenter(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	pushVec2(L, Vec2(box->x + box->w * 0.5, box->y + box->h * 0.5));
	return 1;
}

int aabbGetSize(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	pushVec2(L, Vec2(box->w, box->h));
	return 1;
}

int aabbCopy(lua_State *L)
{
	pushRawAabb(L, *checkRawAabb(L, 1));
	return 1;
}

int aabbType(lua_State *L)
{
	checkRawAabb(L, 1);
	lua_pushliteral(L, "AABB");
	return 1;
}

int aabbToString(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	char buffer[200];
	snprintf(buffer, sizeof(buffer), "AABB(%.14g, %.14g, %.14g, %.14g)", box->x, box->y, box->w, box->h);
	lua_pushlstring(L, buffer, strlen(buffer));
	return 1;
}

// --- pure module functions ------------------------------------------------------------------

int w_fromPoints(lua_State *L)
{
	const Vec2 *a = checkVec2(L, 1);
	const Vec2 *b = checkVec2(L, 2);
	pushRawAabb(L, aabbFromPoints(a->x, a->y, b->x, b->y));
	return 1;
}

int w_fromCenter(lua_State *L)
{
	const Vec2 *center = checkVec2(L, 1);
	const Vec2 *size = checkVec2(L, 2);
	pushRawAabb(L, aabbFromCenter(center->x, center->y, size->x, size->y));
	return 1;
}

int w_intersects(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		const Aabb *a = checkRawAabb(L, 1);
		const Aabb *b = checkRawAabb(L, 2);
		Aabb expanded = *a;
		if (!lua_isnoneornil(L, 3))
		{
			if (lua_type(L, 3) != LUA_TNUMBER)
				throw love::Exception("intersects expand must be a finite number");
			double expand = lua_tonumber(L, 3);
			if (!std::isfinite(expand))
				throw love::Exception("intersects expand must be a finite number");
			expanded.x -= expand;
			expanded.y -= expand;
			expanded.w = std::max(0.0, expanded.w + expand * 2.0);
			expanded.h = std::max(0.0, expanded.h + expand * 2.0);
		}
		luax_pushboolean(L, expanded.intersects(*b));
		resultCount = 1;
	});
	return resultCount;
}

int w_layer(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		int count = lua_gettop(L);
		lua_Integer bits = 0;
		for (int i = 1; i <= count; i++)
		{
			if (!lua_isinteger(L, i))
				throw love::Exception("layer index must be an integer in 0..31");
			lua_Integer index = lua_tointeger(L, i);
			if (index < 0 || index > 31)
				throw love::Exception("layer index must be an integer in 0..31");
			bits |= (lua_Integer(1) << index);
		}
		lua_pushinteger(L, bits);
		resultCount = 1;
	});
	return resultCount;
}

int w_hasLayer(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_isinteger(L, 1))
			throw love::Exception("hasLayer mask must be an integer");
		if (!lua_isinteger(L, 2))
			throw love::Exception("hasLayer index must be an integer in 0..31");
		lua_Integer mask = lua_tointeger(L, 1);
		lua_Integer index = lua_tointeger(L, 2);
		if (index < 0 || index > 31)
			throw love::Exception("hasLayer index must be an integer in 0..31");
		luax_pushboolean(L, (mask & (lua_Integer(1) << index)) != 0);
		resultCount = 1;
	});
	return resultCount;
}

int w_containsPoint(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	const Vec2 *point = checkVec2(L, 2);
	luax_pushboolean(L, box->containsPoint(point->x, point->y));
	return 1;
}

int w_containsBox(lua_State *L)
{
	const Aabb *a = checkRawAabb(L, 1);
	const Aabb *b = checkRawAabb(L, 2);
	luax_pushboolean(L, a->containsBox(*b));
	return 1;
}

int w_intersection(lua_State *L)
{
	const Aabb *a = checkRawAabb(L, 1);
	const Aabb *b = checkRawAabb(L, 2);
	Aabb out;
	if (!a->intersection(*b, out))
	{
		lua_pushnil(L);
		return 1;
	}
	pushRawAabb(L, out);
	return 1;
}

int w_union(lua_State *L)
{
	const Aabb *a = checkRawAabb(L, 1);
	const Aabb *b = checkRawAabb(L, 2);
	pushRawAabb(L, a->unionWith(*b));
	return 1;
}

int w_closestPoint(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	const Vec2 *point = checkVec2(L, 2);
	double ox, oy;
	box->closestPoint(point->x, point->y, ox, oy);
	pushVec2(L, Vec2(ox, oy));
	return 1;
}

int w_distanceSquared(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	const Vec2 *point = checkVec2(L, 2);
	lua_pushnumber(L, box->distanceSquared(point->x, point->y));
	return 1;
}

int w_sweep(lua_State *L)
{
	const Aabb *moving = checkRawAabb(L, 1);
	const Aabb *stationary = checkRawAabb(L, 2);
	const Vec2 *velocity = checkVec2(L, 3);
	AabbSweepResult result;
	if (!aabbSweepDetailed(*moving, *stationary, velocity->x, velocity->y, result))
	{
		lua_pushnil(L);
		return 1;
	}
	lua_pushnumber(L, result.time);
	if (result.hasNormal)
		pushVec2(L, Vec2(result.nx, result.ny));
	else
		lua_pushnil(L);
	lua_pushnumber(L, result.overlapX);
	lua_pushnumber(L, result.overlapY);
	lua_pushboolean(L, result.startedOverlapping);
	return 5;
}

int w_raycast(lua_State *L)
{
	const Aabb *box = checkRawAabb(L, 1);
	const Vec2 *origin = checkVec2(L, 2);
	const Vec2 *direction = checkVec2(L, 3);
	double maxTime = luaL_optnumber(L, 4, 1.0);
	double t, nx, ny;
	if (!aabbRaycast(*box, origin->x, origin->y, direction->x, direction->y, maxTime, t, nx, ny))
	{
		lua_pushnil(L);
		return 1;
	}
	lua_pushnumber(L, t);
	pushVec2(L, Vec2(nx, ny));
	return 2;
}

// --- debugDraw helpers ----------------------------------------------------------------------

graphics::Graphics *getGraphics(lua_State *L)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr || !gfx->isCreated())
		luaL_error(L, "Drawing requires a created love.graphics module");
	return gfx;
}

Colorf readColor(lua_State *L, int idx, const char *key)
{
	idx = lua_absindex(L, idx);
	if (!lua_istable(L, idx))
	{
		luaL_error(L, "colors.%s must be a {r, g, b, a?} table", key);
		return Colorf();
	}

	lua_rawgeti(L, idx, 1);
	lua_rawgeti(L, idx, 2);
	lua_rawgeti(L, idx, 3);
	lua_rawgeti(L, idx, 4);
	Colorf c;
	c.r = (float) luaL_checknumber(L, -4);
	c.g = (float) luaL_checknumber(L, -3);
	c.b = (float) luaL_checknumber(L, -2);
	c.a = (float) luaL_optnumber(L, -1, 1.0);
	lua_pop(L, 4);
	return c;
}

Colorf readColorField(lua_State *L, int colorsIdx, const char *primary, const char *alias, Colorf fallback)
{
	if (colorsIdx == 0)
		return fallback;

	lua_getfield(L, colorsIdx, primary);
	if (lua_isnil(L, -1) && alias != nullptr)
	{
		lua_pop(L, 1);
		lua_getfield(L, colorsIdx, alias);
	}
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return fallback;
	}
	Colorf c = readColor(L, -1, primary);
	lua_pop(L, 1);
	return c;
}

// --- World ----------------------------------------------------------------------------------

World *checkWorld(lua_State *L, int idx)
{
	return luax_checktype<World>(L, idx);
}

Body *checkBody(lua_State *L, int idx)
{
	Body *body = luax_checktype<Body>(L, idx);
	if (body->isDestroyed())
		luaL_error(L, "Body is destroyed");
	return body;
}

Body *checkLiveBody(lua_State *L, int idx)
{
	return checkBody(L, idx);
}

int w_newWorld(lua_State *L)
{
	int settingsIdx = 0;
	if (!lua_isnoneornil(L, 1))
	{
		if (lua_istable(L, 1) || lua_type(L, 1) == LUA_TSTRING)
			settingsIdx = 1;
		else
			return luaL_error(L, "newWorld expects a settings table or 'grid'/'bvh' mode");
	}

	Broadphase broadphase;
	int cellSize, largeBodyMinCells, longPathMinCells;
	readWorldSettings(L, settingsIdx, broadphase, cellSize, largeBodyMinCells, longPathMinCells);
	World *world = new World(broadphase, cellSize, largeBodyMinCells, longPathMinCells);
	luax_pushtype(L, world);
	world->release();
	return 1;
}

int w_World_newBody(lua_State *L)
{
	World *world = checkWorld(L, 1);
	const Aabb *box = checkRawAabb(L, 2);

	uint32_t layer = 1;
	uint32_t mask = 0xFFFFFFFFu;
	bool enabled = true;

	if (lua_gettop(L) >= 3 && !lua_isnil(L, 3))
	{
		luaL_checktype(L, 3, LUA_TTABLE);
		lua_getfield(L, 3, "layer");
		if (!lua_isnil(L, -1))
			layer = readMask(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 3, "mask");
		if (!lua_isnil(L, -1))
			mask = readMask(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 3, "enabled");
		if (!lua_isnil(L, -1))
			enabled = luax_checkboolean(L, -1);
		lua_pop(L, 1);
	}

	Body *body = world->newBody(*box, layer, mask, enabled);
	luax_pushtype(L, body);
	body->release();
	return 1;
}

int w_World_remove(lua_State *L)
{
	World *world = checkWorld(L, 1);
	Body *body = luax_checktype<Body>(L, 2);
	if (body->isDestroyed())
		return luaL_error(L, "Body is destroyed");
	if (!world->owns(body))
		return luaL_error(L, "Body belongs to another World");
	world->remove(body);
	return 0;
}

int w_World_clear(lua_State *L)
{
	checkWorld(L, 1)->clear();
	return 0;
}

int w_World_getBodyCount(lua_State *L)
{
	lua_pushinteger(L, checkWorld(L, 1)->getBodyCount());
	return 1;
}

void pushSweepHits(lua_State *L, const std::vector<World::SweepHit> &hits)
{
	lua_createtable(L, (int) hits.size(), 0);
	for (size_t i = 0; i < hits.size(); i++)
	{
		const World::SweepHit &hit = hits[i];
		lua_createtable(L, 0, 8);
		luax_pushtype(L, hit.body);
		lua_setfield(L, -2, "body");
		lua_pushnumber(L, hit.time);
		lua_setfield(L, -2, "time");
		if (hit.hasNormal)
		{
			pushVec2(L, Vec2(hit.nx, hit.ny));
			lua_setfield(L, -2, "normal");
		}
		pushVec2(L, Vec2(hit.x, hit.y));
		lua_setfield(L, -2, "position");
		lua_pushnumber(L, hit.overlapX);
		lua_setfield(L, -2, "overlapX");
		lua_pushnumber(L, hit.overlapY);
		lua_setfield(L, -2, "overlapY");
		lua_pushnumber(L, hit.overlapMinX);
		lua_setfield(L, -2, "overlapMinX");
		lua_pushnumber(L, hit.overlapMaxX);
		lua_setfield(L, -2, "overlapMaxX");
		lua_pushnumber(L, hit.overlapMinY);
		lua_setfield(L, -2, "overlapMinY");
		lua_pushnumber(L, hit.overlapMaxY);
		lua_setfield(L, -2, "overlapMaxY");
		lua_pushboolean(L, hit.startedOverlapping);
		lua_setfield(L, -2, "startedOverlapping");
		lua_rawseti(L, -2, (int) i + 1);
	}
}

int w_World_sweep(lua_State *L)
{
	World *world = checkWorld(L, 1);
	const Aabb *box = checkRawAabb(L, 2);
	const Vec2 *delta = checkVec2(L, 3);
	uint32_t mask = 0xFFFFFFFFu;
	if (lua_gettop(L) >= 4 && !lua_isnil(L, 4))
		mask = readMask(L, 4);

	std::vector<World::SweepHit> hits;
	world->sweep(*box, delta->x, delta->y, mask, hits);
	pushSweepHits(L, hits);
	return 1;
}

int w_World_query(lua_State *L)
{
	World *world = checkWorld(L, 1);
	const Aabb *box = checkRawAabb(L, 2);
	uint32_t mask = 0xFFFFFFFFu;
	if (lua_gettop(L) >= 3 && !lua_isnil(L, 3))
		mask = readMask(L, 3);

	std::vector<Body *> found;
	world->query(*box, mask, found);
	lua_createtable(L, (int) found.size(), 0);
	for (size_t i = 0; i < found.size(); i++)
	{
		luax_pushtype(L, found[i]);
		lua_rawseti(L, -2, (int) i + 1);
	}
	return 1;
}

int w_World_raycast(lua_State *L)
{
	World *world = checkWorld(L, 1);
	const Vec2 *origin = checkVec2(L, 2);
	const Vec2 *direction = checkVec2(L, 3);
	double limit = luaL_optnumber(L, 4, 1.0);
	uint32_t mask = 0xFFFFFFFFu;
	if (lua_gettop(L) >= 5 && !lua_isnil(L, 5))
		mask = readMask(L, 5);

	World::Hit hit;
	if (!world->raycast(origin->x, origin->y, direction->x, direction->y, limit, mask, hit))
	{
		lua_pushnil(L);
		return 1;
	}
	luax_pushtype(L, hit.body);
	pushVec2(L, Vec2(hit.nx, hit.ny));
	lua_pushnumber(L, hit.time);
	return 3;
}

int w_World_debugDraw(lua_State *L)
{
	World *world = checkWorld(L, 1);

	const math::Transform *transform = nullptr;
	int colorsIdx = 0;

	if (!lua_isnoneornil(L, 2))
	{
		if (luax_istype(L, 2, math::Transform::type))
			transform = luax_checktype<math::Transform>(L, 2);
		else if (lua_istable(L, 2))
			colorsIdx = 2;
		else
			return luaL_error(L, "debugDraw expects a love.math.Transform, a colors table, or nil");
	}

	if (!lua_isnoneornil(L, 3))
	{
		if (!lua_istable(L, 3))
			return luaL_error(L, "debugDraw colors must be a table");
		if (colorsIdx == 0)
			colorsIdx = 3;
	}

	DebugDrawColors colors;
	colors.grid = readColorField(L, colorsIdx, "grid", nullptr, colors.grid);
	colors.enabled = readColorField(L, colorsIdx, "enabled", "box", colors.enabled);
	colors.disabled = readColorField(L, colorsIdx, "disabled", nullptr, colors.disabled);
	colors.large = readColorField(L, colorsIdx, "large", nullptr, colors.large);
	colors.largeDisabled = readColorField(L, colorsIdx, "largeDisabled", nullptr, colors.largeDisabled);

	world->debugDraw(getGraphics(L), transform != nullptr ? &transform->getMatrix() : nullptr, colors);
	return 0;
}

// --- Body -----------------------------------------------------------------------------------

Body *bodyFromIndex(lua_State *L)
{
	return luax_checktype<Body>(L, 1);
}

int bodyIndex(lua_State *L)
{
	Body *body = bodyFromIndex(L);
	const char *key = luaL_checkstring(L, 2);
	if (strcmp(key, "layer") == 0)
	{
		lua_pushinteger(L, (lua_Integer) body->getLayer());
		return 1;
	}
	if (strcmp(key, "mask") == 0)
	{
		lua_pushinteger(L, (lua_Integer) body->getMask());
		return 1;
	}
	if (strcmp(key, "userdata") == 0)
	{
		body->pushUserdata(L);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	return 1;
}

int bodyNewIndex(lua_State *L)
{
	Body *body = bodyFromIndex(L);
	if (body->isDestroyed())
		return luaL_error(L, "Body is destroyed");
	const char *key = luaL_checkstring(L, 2);
	if (strcmp(key, "layer") == 0)
	{
		body->setLayer(readMask(L, 3));
		return 0;
	}
	if (strcmp(key, "mask") == 0)
	{
		body->setMask(readMask(L, 3));
		return 0;
	}
	if (strcmp(key, "userdata") == 0)
	{
		body->setUserdata(L, 3);
		return 0;
	}
	return luaL_error(L, "Body has no field '%s'", key);
}

int w_Body_isEnabled(lua_State *L)
{
	lua_pushboolean(L, checkBody(L, 1)->isEnabled());
	return 1;
}

int w_Body_setEnabled(lua_State *L)
{
	checkBody(L, 1)->setEnabled(luax_checkboolean(L, 2));
	return 0;
}

int w_Body_getBox(lua_State *L)
{
	pushRawAabb(L, checkBody(L, 1)->getBox());
	return 1;
}

int w_Body_getPosition(lua_State *L)
{
	const Aabb &box = checkBody(L, 1)->getBox();
	pushVec2(L, Vec2(box.x, box.y));
	return 1;
}

int w_Body_getSize(lua_State *L)
{
	const Aabb &box = checkBody(L, 1)->getBox();
	pushVec2(L, Vec2(box.w, box.h));
	return 1;
}

int w_Body_setPosition(lua_State *L)
{
	Body *body = checkBody(L, 1);
	if (isVec2(L, 2))
	{
		const Vec2 *pos = checkVec2(L, 2);
		body->setPosition(pos->x, pos->y);
	}
	else
	{
		double x = luaL_checknumber(L, 2);
		double y = luaL_checknumber(L, 3);
		body->setPosition(x, y);
	}
	return 0;
}

int w_Body_setBox(lua_State *L)
{
	Body *body = checkBody(L, 1);
	body->setBox(*checkRawAabb(L, 2));
	return 0;
}

int w_Body_getCenter(lua_State *L)
{
	const Aabb &box = checkBody(L, 1)->getBox();
	pushVec2(L, Vec2(box.x + box.w * 0.5, box.y + box.h * 0.5));
	return 1;
}

int w_Body_setCenter(lua_State *L)
{
	Body *body = checkBody(L, 1);
	Vec2 center;
	if (isVec2(L, 2))
	{
		const Vec2 *value = checkVec2(L, 2);
		center.x = value->x;
		center.y = value->y;
	}
	else
	{
		center.x = luaL_checknumber(L, 2);
		center.y = luaL_checknumber(L, 3);
	}
	const Aabb &box = body->getBox();
	body->setPosition(center.x - box.w * 0.5, center.y - box.h * 0.5);
	return 0;
}

int w_Body_destroy(lua_State *L)
{
	Body *body = luax_checktype<Body>(L, 1);
	body->destroy();
	return 0;
}

int w_Body_sweep(lua_State *L)
{
	Body *body = checkLiveBody(L, 1);
	const Vec2 *delta = checkVec2(L, 2);

	bool useMask = !lua_isnoneornil(L, 3);
	uint32_t mask = useMask ? readMask(L, 3) : body->getMask();

	World *world = body->getWorld();
	if (world == nullptr)
		return luaL_error(L, "Body is not attached to a World");

	std::vector<World::SweepHit> hits;
	world->sweepBody(body, delta->x, delta->y, useMask, mask, hits);
	pushSweepHits(L, hits);
	return 1;
}

int w_Body_isDestroyed(lua_State *L)
{
	lua_pushboolean(L, luax_checktype<Body>(L, 1)->isDestroyed());
	return 1;
}

// --- mergeEarliest ---------------------------------------------------------------------------

namespace
{

struct MergeHit
{
	double time = 0.0;
	double overlapX = 0.0;
	double overlapY = 0.0;
	bool startedOverlapping = false;
	bool hasNormal = false;
	Vec2 normal;
	Vec2 position;
};

double checkFiniteNumberField(lua_State *L, int tableIdx, const char *key, int hitIndex, double minValue)
{
	lua_getfield(L, tableIdx, key);
	if (lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 1);
		luaL_error(L, "mergeEarliest hits[%d].%s must be a number", hitIndex, key);
		return 0.0;
	}
	double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(value) || value < minValue)
	{
		luaL_error(L, "mergeEarliest hits[%d].%s must be a finite number >= %g", hitIndex, key, minValue);
		return 0.0;
	}
	return value;
}

} // namespace

int w_mergeEarliest(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_error(L, "mergeEarliest hits must be a table");

	double delta = 1e-9;
	if (lua_gettop(L) >= 2 && !lua_isnil(L, 2))
	{
		if (lua_type(L, 2) != LUA_TNUMBER)
			return luaL_error(L, "mergeEarliest timeDelta must be a non-negative finite number");
		delta = lua_tonumber(L, 2);
		if (!std::isfinite(delta) || delta < 0.0)
			return luaL_error(L, "mergeEarliest timeDelta must be a non-negative finite number");
	}

	lua_Integer rawCount = lua_rawlen(L, 1);
	if (rawCount == 0)
	{
		lua_pushnil(L);
		return 1;
	}
	if (rawCount < 0 || rawCount > 1000000000)
		return luaL_error(L, "mergeEarliest hits array is too large");

	size_t count = (size_t) rawCount;
	std::vector<MergeHit> parsed;
	parsed.reserve(count);
	double minTime = std::numeric_limits<double>::infinity();

	for (size_t i = 0; i < count; i++)
	{
		lua_rawgeti(L, 1, (lua_Integer) i + 1);
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			return luaL_error(L, "mergeEarliest hits[%d] must be a SweepHit table", (int) i + 1);
		}
		int tableIdx = lua_gettop(L);
		MergeHit h;
		h.time = checkFiniteNumberField(L, tableIdx, "time", (int) i + 1, 0.0);
		h.overlapX = checkFiniteNumberField(L, tableIdx, "overlapX", (int) i + 1, 0.0);
		h.overlapY = checkFiniteNumberField(L, tableIdx, "overlapY", (int) i + 1, 0.0);

		lua_getfield(L, tableIdx, "position");
		if (!isVec2(L, -1))
		{
			lua_pop(L, 1);
			lua_pop(L, 1);
			return luaL_error(L, "mergeEarliest hits[%d].position must be a Vec2", (int) i + 1);
		}
		h.position = *checkVec2(L, -1);
		lua_pop(L, 1);

		lua_getfield(L, tableIdx, "normal");
		if (!lua_isnil(L, -1))
		{
			if (!isVec2(L, -1))
			{
				lua_pop(L, 1);
				lua_pop(L, 1);
				return luaL_error(L, "mergeEarliest hits[%d].normal must be a Vec2 or nil", (int) i + 1);
			}
			h.normal = *checkVec2(L, -1);
			h.hasNormal = true;
		}
		lua_pop(L, 1);

		lua_getfield(L, tableIdx, "startedOverlapping");
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TBOOLEAN)
			{
				lua_pop(L, 1);
				lua_pop(L, 1);
				return luaL_error(L, "mergeEarliest hits[%d].startedOverlapping must be a boolean", (int) i + 1);
			}
			h.startedOverlapping = lua_toboolean(L, -1) != 0;
		}
		lua_pop(L, 1);

		lua_pop(L, 1); // hit table
		minTime = std::min(minTime, h.time);
		parsed.push_back(h);
	}

	double cutoff = minTime + delta;
	std::vector<size_t> cluster;
	std::vector<int> clusterIndices;
	cluster.reserve(parsed.size());
	clusterIndices.reserve(parsed.size());
	double overlapX = 0.0, overlapY = 0.0;
	bool startedOverlapping = false;
	bool haveEarliestPosition = false;
	Vec2 position;
	bool commonNormal = true;
	bool haveCommonNormal = false;
	Vec2 normal;

	for (size_t i = 0; i < parsed.size(); i++)
	{
		const MergeHit &h = parsed[i];
		if (h.time > cutoff)
			continue;
		cluster.push_back(i);
		clusterIndices.push_back((int) i + 1);
		overlapX += h.overlapX;
		overlapY += h.overlapY;
		startedOverlapping = startedOverlapping || h.startedOverlapping;
		if (!haveEarliestPosition && h.time == minTime)
		{
			position = h.position;
			haveEarliestPosition = true;
		}
		if (!h.hasNormal)
		{
			commonNormal = false;
		}
		else if (!haveCommonNormal)
		{
			normal = h.normal;
			haveCommonNormal = true;
		}
		else if (h.normal.x != normal.x || h.normal.y != normal.y)
		{
			commonNormal = false;
		}
	}
	if (!haveEarliestPosition)
	{
		for (size_t idx : cluster)
		{
			position = parsed[idx].position;
			break;
		}
	}
	if (!haveCommonNormal)
		commonNormal = false;

	lua_createtable(L, 0, 8);
	int outIdx = lua_gettop(L);
	lua_pushnumber(L, minTime);
	lua_setfield(L, outIdx, "time");
	pushVec2(L, position);
	lua_setfield(L, outIdx, "position");
	lua_pushnumber(L, overlapX);
	lua_setfield(L, outIdx, "overlapX");
	lua_pushnumber(L, overlapY);
	lua_setfield(L, outIdx, "overlapY");
	lua_pushboolean(L, startedOverlapping);
	lua_setfield(L, outIdx, "startedOverlapping");
	if (commonNormal)
	{
		pushVec2(L, normal);
		lua_setfield(L, outIdx, "commonNormal");
	}

	lua_createtable(L, (int) cluster.size(), 0);
	for (size_t j = 0; j < cluster.size(); j++)
	{
		lua_rawgeti(L, 1, clusterIndices[j]);
		lua_rawseti(L, -2, (int) j + 1);
	}
	lua_setfield(L, outIdx, "hits");
	return 1;
}

// --- module tables --------------------------------------------------------------------------

const luaL_Reg aabbFunctions[] = {
	{"newWorld", w_newWorld},
	{"fromPoints", w_fromPoints},
	{"fromCenter", w_fromCenter},
	{"layer", w_layer},
	{"hasLayer", w_hasLayer},
	{"intersects", w_intersects},
	{"containsPoint", w_containsPoint},
	{"containsBox", w_containsBox},
	{"intersection", w_intersection},
	{"union", w_union},
	{"closestPoint", w_closestPoint},
	{"distanceSquared", w_distanceSquared},
	{"sweep", w_sweep},
	{"raycast", w_raycast},
	{"mergeEarliest", w_mergeEarliest},
	{0, 0}
};

const luaL_Reg worldFunctions[] = {
	{"newBody", w_World_newBody},
	{"remove", w_World_remove},
	{"clear", w_World_clear},
	{"getBodyCount", w_World_getBodyCount},
	{"query", w_World_query},
	{"sweep", w_World_sweep},
	{"raycast", w_World_raycast},
	{"debugDraw", w_World_debugDraw},
	{0, 0}
};

const luaL_Reg bodyFunctions[] = {
	{"isEnabled", w_Body_isEnabled},
	{"setEnabled", w_Body_setEnabled},
	{"getBox", w_Body_getBox},
	{"getPosition", w_Body_getPosition},
	{"getCenter", w_Body_getCenter},
	{"getSize", w_Body_getSize},
	{"setPosition", w_Body_setPosition},
	{"setCenter", w_Body_setCenter},
	{"setBox", w_Body_setBox},
	{"sweep", w_Body_sweep},
	{"destroy", w_Body_destroy},
	{"isDestroyed", w_Body_isDestroyed},
	{0, 0}
};

const luaL_Reg aabbMethods[] = {
	{"set", aabbSet},
	{"setCenter", aabbSetCenter},
	{"setSize", aabbSetSize},
	{"move", aabbMove},
	{"includePoint", aabbIncludePoint},
	{"merge", aabbMerge},
	{"getCenter", aabbGetCenter},
	{"getSize", aabbGetSize},
	{"copy", aabbCopy},
	{"type", aabbType},
	{0, 0}
};

void installAabbMetatable(lua_State *L)
{
	lua_newtable(L); // method table
	int methodsIndex = lua_gettop(L);
	luaL_setfuncs(L, aabbMethods, 0);

	luaL_newmetatable(L, AABB_MT);
	lua_pushvalue(L, methodsIndex);
	lua_pushcclosure(L, aabbIndex, 1);
	lua_setfield(L, -2, "__index");
	lua_pushcfunction(L, aabbNewIndex);
	lua_setfield(L, -2, "__newindex");
	lua_pushcfunction(L, aabbToString);
	lua_setfield(L, -2, "__tostring");
	lua_pushliteral(L, "AABB");
	lua_setfield(L, -2, "__name");

	lua_pushvalue(L, -1);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &AABB_MARKER);
	lua_pop(L, 1);
	lua_remove(L, methodsIndex);
}

void pushAabbConstructor(lua_State *L)
{
	lua_newtable(L);
	lua_newtable(L);
	lua_pushcfunction(L, aabbConstruct);
	lua_setfield(L, -2, "__call");
	lua_setmetatable(L, -2);
	luaL_setfuncs(L, aabbMethods, 0);
}

} // namespace

void pushAabb(lua_State *L, const Aabb &box)
{
	pushRawAabb(L, box);
}

const Aabb *checkAabb(lua_State *L, int idx)
{
	return checkAabbPtr(L, idx);
}

extern "C" int luaopen_lovex_aabb(lua_State *L)
{
	luax_register_type(L, &World::type, worldFunctions, nullptr);
	luax_register_type(L, &Body::type, bodyFunctions, nullptr);

	// Body exposes layer, mask and userdata as fields; methods stay in the metatable.
	luax_gettypemetatable(L, Body::type);
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, bodyIndex, 1);
	lua_setfield(L, -2, "__index");
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, bodyNewIndex, 1);
	lua_setfield(L, -2, "__newindex");
	lua_pop(L, 1);

	installAabbMetatable(L);

	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIdx = lua_gettop(L);
	luaL_setfuncs(L, aabbFunctions, 0);

	// AABB constructor table, callable as lovex.aabb.AABB(...).
	pushAabbConstructor(L);
	lua_setfield(L, moduleIdx, "AABB");

	lua_pushvalue(L, moduleIdx);
	lua_setfield(L, lovexIndex, "aabb");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
