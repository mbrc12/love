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

#include "common/runtime.h"
#include "Anim.h"
#include "Sprite.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "graphics/Graphics.h"
#include "graphics/Quad.h"
#include "graphics/Texture.h"

// STD
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr const char *CLIP_MT = "lovex.graphics.Clip";
constexpr uint32_t CLIP_MAGIC = 0x434C4950u;

struct ClipImpl
{
	StrongRef<graphics::Texture> texture;
	int texWidth = 0;
	int texHeight = 0;
	int sourceX = 0;
	int sourceY = 0;
	int sourceW = 0;
	int sourceH = 0;
	int nx = 0;
	int ny = 0;
	std::vector<int> sequence; // 0-based grid frame indices
	double duration = 0.0;
	bool loop = false;
	SpriteDrawSettingsData defaults;

	std::vector<StrongRef<graphics::Quad>> quads;
	graphics::Graphics *quadGraphics = nullptr;
	uint64_t quadGeneration = 0;

	graphics::Quad *ensureQuad(graphics::Graphics *gfx, int gridIndex)
	{
		size_t count = (size_t) nx * (size_t) ny;
		uint64_t generation = graphics::Graphics::getInstanceGeneration();
		if (quadGraphics != gfx || quadGeneration != generation || quads.size() != count)
		{
			quads.clear();
			quads.resize(count);
			quadGraphics = gfx;
			quadGeneration = generation;
		}
		StrongRef<graphics::Quad> &entry = quads[(size_t) gridIndex];
		if (!entry)
		{
			int col = gridIndex % nx;
			int row = gridIndex / nx;
			graphics::Quad::Viewport v = {
				(double) (sourceX + col * sourceW),
				(double) (sourceY + row * sourceH),
				(double) sourceW,
				(double) sourceH,
			};
			graphics::Quad *created = gfx->newQuad(v, (double) texWidth, (double) texHeight);
			if (created == nullptr)
				throw love::Exception("Could not create quad for lovex.graphics.Clip");
			entry.set(created, Acquire::NORETAIN);
		}
		return entry.get();
	}
};

struct ClipUser
{
	ClipImpl *impl = nullptr;
	uint32_t magic = CLIP_MAGIC;
};

graphics::Graphics *requireGraphics(const char *message)
{
	graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("%s", message);
	return gfx;
}

ClipImpl *checkClip(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(ClipUser))
		throw love::Exception("bad argument #%d (lovex.graphics.Clip expected)", idx);
	ClipUser *user = static_cast<ClipUser *>(memory);
	if (user->magic != CLIP_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.graphics.Clip");
	return user->impl;
}

int pushClip(lua_State *L, ClipImpl *impl)
{
	ClipUser *user = static_cast<ClipUser *>(lua_newuserdatauv(L, sizeof(ClipUser), 0));
	user->impl = impl;
	user->magic = CLIP_MAGIC;
	luaL_setmetatable(L, CLIP_MT);
	return 1;
}

bool keyAllowed(const std::string &key, const char *const *allowed, size_t count)
{
	for (size_t i = 0; i < count; i++)
	{
		if (key == allowed[i])
			return true;
	}
	return false;
}

void validateKeys(lua_State *L, int table, const char *context,
	const char *const *allowed, size_t count)
{
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("%s keys must be strings", context);
		}
		std::string key(lua_tostring(L, -2));
		if (!keyAllowed(key, allowed, count))
		{
			lua_pop(L, 2);
			throw love::Exception("unknown %s field '%s'", context, key.c_str());
		}
		lua_pop(L, 1);
	}
}

bool readIntegerField(lua_State *L, int table, const char *name, long long &out,
	const char *context, const char *object)
{
	lua_getfield(L, table, name);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return false;
	}
	if (!lua_isinteger(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("%s %s '%s' must be an integer", context, object, name);
	}
	out = (long long) lua_tointeger(L, -1);
	lua_pop(L, 1);
	return true;
}

int readRequiredPositiveInt(lua_State *L, int table, const char *name, const char *context)
{
	lua_getfield(L, table, name);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("%s %s must be a positive integer", context, name);
	}
	if (!lua_isinteger(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("%s %s must be a positive integer", context, name);
	}
	lua_Integer value = lua_tointeger(L, -1);
	lua_pop(L, 1);
	if (value <= 0 || value > std::numeric_limits<int>::max())
		throw love::Exception("%s %s must be a positive integer", context, name);
	return (int) value;
}

int clipGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(ClipUser))
	{
		ClipUser *user = static_cast<ClipUser *>(memory);
		if (user->magic == CLIP_MAGIC && user->impl != nullptr)
		{
			delete user->impl;
			user->impl = nullptr;
			user->magic = 0;
		}
	}
	return 0;
}

int w_newClip(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_istable(L, 1))
			throw love::Exception("lovex.graphics.newClip spec must be a table");
		int spec = lua_absindex(L, 1);

		static const char *const allowed[] = {"texture", "source", "nx", "ny", "seq", "duration", "loop"};
		validateKeys(L, spec, "lovex.graphics.newClip spec", allowed, 7);

		lua_getfield(L, spec, "texture");
		if (lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("lovex.graphics.newClip texture must be a love.graphics.Texture");
		}
		graphics::Texture *texture = luax_totype<graphics::Texture>(L, -1);
		lua_pop(L, 1);
		if (texture == nullptr)
			throw love::Exception("lovex.graphics.newClip texture must be a love.graphics.Texture");

		int texWidth = texture->getWidth();
		int texHeight = texture->getHeight();
		if (texWidth <= 0 || texHeight <= 0)
			throw love::Exception("lovex.graphics.newClip texture has no dimensions");

		int nx = readRequiredPositiveInt(L, spec, "nx", "lovex.graphics.newClip");
		int ny = readRequiredPositiveInt(L, spec, "ny", "lovex.graphics.newClip");

		lua_getfield(L, spec, "duration");
		if (lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("lovex.graphics.newClip duration must be a positive finite number");
		}
		if (lua_type(L, -1) != LUA_TNUMBER)
		{
			lua_pop(L, 1);
			throw love::Exception("lovex.graphics.newClip duration must be a positive finite number");
		}
		double duration = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(duration) || duration <= 0.0)
			throw love::Exception("lovex.graphics.newClip duration must be a positive finite number");

		bool loop = false;
		lua_getfield(L, spec, "loop");
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TBOOLEAN)
			{
				lua_pop(L, 1);
				throw love::Exception("lovex.graphics.newClip loop must be a boolean");
			}
			loop = lua_toboolean(L, -1) != 0;
		}
		lua_pop(L, 1);

		lua_getfield(L, spec, "source");
		if (lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("lovex.graphics.newClip source must be a table");
		}
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("lovex.graphics.newClip source must be a table");
		}
		int source = lua_absindex(L, -1);
		static const char *const sourceKeys[] = {"x", "y", "w", "h"};
		validateKeys(L, source, "lovex.graphics.newClip source", sourceKeys, 4);

		long long srcX = 0, srcY = 0, srcW = 0, srcH = 0;
		readIntegerField(L, source, "x", srcX, "lovex.graphics.newClip", "source");
		readIntegerField(L, source, "y", srcY, "lovex.graphics.newClip", "source");
		bool hasW = readIntegerField(L, source, "w", srcW, "lovex.graphics.newClip", "source");
		bool hasH = readIntegerField(L, source, "h", srcH, "lovex.graphics.newClip", "source");
		lua_pop(L, 1);

		if (srcX < 0 || srcY < 0)
			throw love::Exception("lovex.graphics.newClip source x and y must be non-negative integers");
		if (!hasW || !hasH)
			throw love::Exception("lovex.graphics.newClip source w and h are required");
		if (srcW <= 0 || srcH <= 0)
			throw love::Exception("lovex.graphics.newClip source w and h must be positive integers");

		if (srcX > texWidth || srcY > texHeight ||
			srcW > (long long) texWidth - srcX || srcH > (long long) texHeight - srcY ||
			nx > ((long long) texWidth - srcX) / srcW ||
			ny > ((long long) texHeight - srcY) / srcH)
			throw love::Exception("lovex.graphics.newClip frame grid must lie inside texture bounds");

		long long frameCountLL = (long long) nx * (long long) ny;
		if (frameCountLL <= 0 || frameCountLL > std::numeric_limits<int>::max())
			throw love::Exception("lovex.graphics.newClip frame grid is too large");
		int frameCount = (int) frameCountLL;

		std::vector<int> sequence;
		lua_getfield(L, spec, "seq");
		if (lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			sequence.resize((size_t) frameCount);
			for (int i = 0; i < frameCount; i++)
				sequence[(size_t) i] = i;
		}
		else
		{
			if (!lua_istable(L, -1))
			{
				lua_pop(L, 1);
				throw love::Exception("lovex.graphics.newClip seq must be a non-empty 1-based integer array");
			}
			int seq = lua_absindex(L, -1);
			size_t len = lua_rawlen(L, seq);
			if (len == 0)
			{
				lua_pop(L, 1);
				throw love::Exception("lovex.graphics.newClip seq must be a non-empty 1-based integer array");
			}
			sequence.resize(len);
			std::vector<bool> seen(len, false);
			lua_pushnil(L);
			while (lua_next(L, seq) != 0)
			{
				if (!lua_isinteger(L, -2))
				{
					lua_pop(L, 3);
					throw love::Exception("lovex.graphics.newClip seq must be a 1-based integer array");
				}
				lua_Integer key = lua_tointeger(L, -2);
				if (key < 1 || key > (lua_Integer) len || seen[(size_t) (key - 1)])
				{
					lua_pop(L, 3);
					throw love::Exception("lovex.graphics.newClip seq must be a 1-based integer array");
				}
				if (!lua_isinteger(L, -1))
				{
					lua_pop(L, 3);
					throw love::Exception("lovex.graphics.newClip seq values must be integers in 1..%d", frameCount);
				}
				lua_Integer value = lua_tointeger(L, -1);
				if (value < 1 || value > frameCount)
				{
					lua_pop(L, 3);
					throw love::Exception("lovex.graphics.newClip seq values must be integers in 1..%d", frameCount);
				}
				sequence[(size_t) (key - 1)] = (int) (value - 1);
				seen[(size_t) (key - 1)] = true;
				lua_pop(L, 1);
			}
			for (bool value : seen)
			{
				if (!value)
				{
					lua_pop(L, 1);
					throw love::Exception("lovex.graphics.newClip seq must be a 1-based integer array");
				}
			}
			lua_pop(L, 1);
		}

		SpriteDrawSettingsData defaults;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("lovex.graphics.newClip settings must be a table");
			applySpriteDrawSettings(L, 2, defaults, "lovex.graphics.newClip settings");
		}

		auto impl = std::make_unique<ClipImpl>();
		impl->texture.set(texture);
		impl->texWidth = texWidth;
		impl->texHeight = texHeight;
		impl->sourceX = (int) srcX;
		impl->sourceY = (int) srcY;
		impl->sourceW = (int) srcW;
		impl->sourceH = (int) srcH;
		impl->nx = nx;
		impl->ny = ny;
		impl->sequence = std::move(sequence);
		impl->duration = duration;
		impl->loop = loop;
		impl->defaults = defaults;

		pushClip(L, impl.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_Clip_draw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		ClipImpl *impl = checkClip(L, 1);

		if (lua_type(L, 2) != LUA_TNUMBER)
			throw love::Exception("lovex.graphics.Clip:draw t must be a non-negative finite number");
		double t = lua_tonumber(L, 2);
		if (!std::isfinite(t) || t < 0.0)
			throw love::Exception("lovex.graphics.Clip:draw t must be a non-negative finite number");

		SpriteDrawSettingsData settings = impl->defaults;
		if (!lua_isnoneornil(L, 3))
		{
			if (!lua_istable(L, 3))
				throw love::Exception("lovex.graphics.Clip:draw settings must be a table");
			applySpriteDrawSettings(L, 3, settings, "lovex.graphics.Clip:draw settings");
		}

		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before drawing a lovex.graphics.Clip");

		double total = (double) impl->sequence.size() * impl->duration;
		double effective = t;
		if (impl->loop)
		{
			if (total > 0.0)
				effective = std::fmod(t, total);
			if (effective < 0.0)
				effective += total;
		}
		else if (effective > total)
			effective = total;

		size_t step = (size_t) std::floor(effective / impl->duration);
		if (impl->loop)
		{
			if (step >= impl->sequence.size())
				step = 0;
		}
		else if (step >= impl->sequence.size())
			step = impl->sequence.size() - 1;

		int gridIndex = impl->sequence[step];
		graphics::Quad *quad = impl->ensureQuad(gfx, gridIndex);
		drawSpriteQuad(gfx, impl->texture.get(), quad, settings, impl->sourceW, impl->sourceH);
	});
	return 0;
}

int w_Clip_totalTime(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ClipImpl *impl = checkClip(L, 1);
		lua_pushnumber(L, (double) impl->sequence.size() * impl->duration);
		resultCount = 1;
	});
	return resultCount;
}

int w_Clip_index(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		checkClip(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		const char *key = lua_tostring(L, 2);
		if (std::strcmp(key, "draw") == 0)
		{
			lua_pushcfunction(L, w_Clip_draw);
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "totalTime") == 0)
		{
			lua_pushcfunction(L, w_Clip_totalTime);
			resultCount = 1;
			return;
		}
		lua_pushnil(L);
		resultCount = 1;
	});
	return resultCount;
}

int w_Clip_newindex(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		checkClip(L, 1);
		throw love::Exception("lovex.graphics.Clip fields are read-only");
	});
	return 0;
}

void initClipMethods(lua_State *L)
{
	if (luaL_newmetatable(L, CLIP_MT))
	{
		lua_pushcfunction(L, clipGc);
		lua_setfield(L, -2, "__gc");
		lua_pushcfunction(L, w_Clip_index);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, w_Clip_newindex);
		lua_setfield(L, -2, "__newindex");
	}
	lua_pop(L, 1);
}

} // namespace

void initLovexGraphicsAnim(lua_State *L, int moduleIndex)
{
	initClipMethods(L);
	lua_pushcfunction(L, w_newClip);
	lua_setfield(L, moduleIndex, "newClip");
}

} // lovex
} // love
