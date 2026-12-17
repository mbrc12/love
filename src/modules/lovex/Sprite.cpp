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

#include "Sprite.h"
#include "wrap_Math.h"

// LOVE
#include "common/Color.h"
#include "common/Exception.h"
#include "common/Module.h"
#include "graphics/Graphics.h"
#include "graphics/Quad.h"
#include "graphics/Texture.h"
#include "math/Transform.h"

// STD
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

namespace love
{
namespace lovex
{

namespace
{

constexpr const char *SPRITE_MT = "lovex.graphics.Sprite";
constexpr uint32_t SPRITE_MAGIC = 0x53505254u;

struct SourceData
{
	int x = 0;
	int y = 0;
	int w = 0;
	int h = 0;
};

struct SpriteImpl
{
	StrongRef<graphics::Texture> texture;
	int texWidth = 0;
	int texHeight = 0;
	int sourceX = 0;
	int sourceY = 0;
	int sourceW = 0;
	int sourceH = 0;
	SpriteDrawSettingsData defaults;

	StrongRef<graphics::Quad> quad;
	graphics::Graphics *quadGraphics = nullptr;
	uint64_t quadGeneration = 0;

	graphics::Quad *ensureQuad(graphics::Graphics *gfx)
	{
		uint64_t generation = graphics::Graphics::getInstanceGeneration();
		if (!quad || quadGraphics != gfx || quadGeneration != generation)
		{
			graphics::Quad::Viewport v = {
				(double) sourceX,
				(double) sourceY,
				(double) sourceW,
				(double) sourceH,
			};
			graphics::Quad *created = gfx->newQuad(v, (double) texWidth, (double) texHeight);
			if (created == nullptr)
				throw love::Exception("Could not create quad for lovex.graphics.Sprite");
			quad.set(created, Acquire::NORETAIN);
			quadGraphics = gfx;
			quadGeneration = generation;
		}
		return quad.get();
	}
};

struct SpriteUser
{
	SpriteImpl *impl = nullptr;
	uint32_t magic = SPRITE_MAGIC;
};

graphics::Graphics *requireGraphics(const char *message)
{
	graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("%s", message);
	return gfx;
}

SpriteImpl *checkSprite(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(SpriteUser))
		throw love::Exception("bad argument #%d (lovex.graphics.Sprite expected)", idx);
	SpriteUser *user = static_cast<SpriteUser *>(memory);
	if (user->magic != SPRITE_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.graphics.Sprite");
	return user->impl;
}

int pushSprite(lua_State *L, SpriteImpl *impl)
{
	SpriteUser *user = static_cast<SpriteUser *>(lua_newuserdatauv(L, sizeof(SpriteUser), 0));
	user->impl = impl;
	user->magic = SPRITE_MAGIC;
	luaL_setmetatable(L, SPRITE_MT);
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

void readNumberField(lua_State *L, int table, const char *name, double &target, const char *context)
{
	lua_getfield(L, table, name);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return;
	}
	if (lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 1);
		throw love::Exception("%s %s must be a finite number", context, name);
	}
	double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(value))
		throw love::Exception("%s %s must be a finite number", context, name);
	target = value;
}

void readBoolField(lua_State *L, int table, const char *name, bool &target, const char *context)
{
	lua_getfield(L, table, name);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return;
	}
	if (lua_type(L, -1) != LUA_TBOOLEAN)
	{
		lua_pop(L, 1);
		throw love::Exception("%s %s must be a boolean", context, name);
	}
	target = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
}

bool readIntegerField(lua_State *L, int table, const char *name, long long &out, const char *context)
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
		throw love::Exception("%s source '%s' must be an integer", context, name);
	}
	out = (long long) lua_tointeger(L, -1);
	lua_pop(L, 1);
	return true;
}

SourceData parseSpriteSource(lua_State *L, int idx, int texWidth, int texHeight, const char *context)
{
	SourceData source = {0, 0, texWidth, texHeight};

	if (lua_isnoneornil(L, idx))
		return source;

	if (!lua_istable(L, idx))
		throw love::Exception("%s source must be a table", context);

	int table = lua_absindex(L, idx);
	static const char *const allowed[] = {"x", "y", "w", "h"};
	validateKeys(L, table, "lovex.graphics.newSprite source", allowed, 4);

	long long x = 0, y = 0, w = 0, h = 0;
	bool hasW = false, hasH = false;
	readIntegerField(L, table, "x", x, "lovex.graphics.newSprite");
	readIntegerField(L, table, "y", y, "lovex.graphics.newSprite");
	hasW = readIntegerField(L, table, "w", w, "lovex.graphics.newSprite");
	hasH = readIntegerField(L, table, "h", h, "lovex.graphics.newSprite");

	if (x < 0 || y < 0)
		throw love::Exception("lovex.graphics.newSprite source x and y must be non-negative integers");
	if (!hasW)
		w = (long long) texWidth - x;
	if (!hasH)
		h = (long long) texHeight - y;
	if (w <= 0 || h <= 0)
		throw love::Exception("lovex.graphics.newSprite source width and height must be positive integers");
	if (x > texWidth || y > texHeight ||
		w > (long long) texWidth - x || h > (long long) texHeight - y)
		throw love::Exception("lovex.graphics.newSprite source rectangle must lie inside texture bounds");

	source.x = (int) x;
	source.y = (int) y;
	source.w = (int) w;
	source.h = (int) h;
	return source;
}

int spriteGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(SpriteUser))
	{
		SpriteUser *user = static_cast<SpriteUser *>(memory);
		if (user->magic == SPRITE_MAGIC && user->impl != nullptr)
		{
			delete user->impl;
			user->impl = nullptr;
			user->magic = 0;
		}
	}
	return 0;
}

int w_newSprite(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before calling lovex.graphics.newSprite");
		(void) gfx;
		graphics::Texture *texture = luax_totype<graphics::Texture>(L, 1);
		if (texture == nullptr)
			throw love::Exception("lovex.graphics.newSprite texture must be a love.graphics.Texture");

		int texWidth = texture->getWidth();
		int texHeight = texture->getHeight();
		if (texWidth <= 0 || texHeight <= 0)
			throw love::Exception("lovex.graphics.newSprite texture has no dimensions");

		SourceData source = parseSpriteSource(L, 2, texWidth, texHeight, "lovex.graphics.newSprite");

		SpriteDrawSettingsData defaults;
		if (!lua_isnoneornil(L, 3))
		{
			if (!lua_istable(L, 3))
				throw love::Exception("lovex.graphics.newSprite settings must be a table");
			applySpriteDrawSettings(L, 3, defaults, "lovex.graphics.newSprite settings");
		}

		auto impl = std::make_unique<SpriteImpl>();
		impl->texture.set(texture);
		impl->texWidth = texWidth;
		impl->texHeight = texHeight;
		impl->sourceX = source.x;
		impl->sourceY = source.y;
		impl->sourceW = source.w;
		impl->sourceH = source.h;
		impl->defaults = defaults;

		pushSprite(L, impl.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_Sprite_draw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		SpriteImpl *impl = checkSprite(L, 1);
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before drawing a lovex.graphics.Sprite");

		SpriteDrawSettingsData settings = impl->defaults;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("lovex.graphics.Sprite:draw settings must be a table");
			applySpriteDrawSettings(L, 2, settings, "lovex.graphics.Sprite:draw settings");
		}

		graphics::Quad *quad = impl->ensureQuad(gfx);
		drawSpriteQuad(gfx, impl->texture.get(), quad, settings, impl->sourceW, impl->sourceH);
	});
	return 0;
}

int w_Sprite_getQuad(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		SpriteImpl *impl = checkSprite(L, 1);
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before calling lovex.graphics.Sprite:getQuad");
		graphics::Quad *quad = impl->ensureQuad(gfx);
		luax_pushtype(L, quad);
		resultCount = 1;
	});
	return resultCount;
}

int w_Sprite_index(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		SpriteImpl *impl = checkSprite(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		const char *key = lua_tostring(L, 2);
		if (std::strcmp(key, "draw") == 0)
		{
			lua_pushcfunction(L, w_Sprite_draw);
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "getQuad") == 0)
		{
			lua_pushcfunction(L, w_Sprite_getQuad);
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "texture") == 0)
		{
			luax_pushtype(L, impl->texture.get());
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "source") == 0)
		{
			lua_createtable(L, 0, 4);
			lua_pushinteger(L, impl->sourceX);
			lua_setfield(L, -2, "x");
			lua_pushinteger(L, impl->sourceY);
			lua_setfield(L, -2, "y");
			lua_pushinteger(L, impl->sourceW);
			lua_setfield(L, -2, "w");
			lua_pushinteger(L, impl->sourceH);
			lua_setfield(L, -2, "h");
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "width") == 0)
		{
			lua_pushinteger(L, impl->sourceW);
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "height") == 0)
		{
			lua_pushinteger(L, impl->sourceH);
			resultCount = 1;
			return;
		}
		lua_pushnil(L);
		resultCount = 1;
	});
	return resultCount;
}

int w_Sprite_newindex(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		checkSprite(L, 1);
		throw love::Exception("lovex.graphics.Sprite fields are read-only");
	});
	return 0;
}

void initSpriteMethods(lua_State *L)
{
	if (luaL_newmetatable(L, SPRITE_MT))
	{
		lua_pushcfunction(L, spriteGc);
		lua_setfield(L, -2, "__gc");
		lua_pushcfunction(L, w_Sprite_index);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, w_Sprite_newindex);
		lua_setfield(L, -2, "__newindex");
	}
	lua_pop(L, 1);
}

} // namespace

void applySpriteDrawSettings(lua_State *L, int idx, SpriteDrawSettingsData &settings, const char *context)
{
	if (!lua_istable(L, idx))
		throw love::Exception("%s must be a table", context);

	int table = lua_absindex(L, idx);
	static const char *const allowed[] = {"x", "y", "center", "rotation", "scale", "flipX", "flipY"};
	validateKeys(L, table, context, allowed, 7);

	readNumberField(L, table, "x", settings.x, context);
	readNumberField(L, table, "y", settings.y, context);
	readNumberField(L, table, "rotation", settings.rotation, context);

	lua_getfield(L, table, "center");
	if (!lua_isnil(L, -1))
	{
		if (!isVec2(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("%s center must be a lovex.math.Vec2", context);
		}
		Vec2 v = *checkVec2(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(v.x) || !std::isfinite(v.y))
			throw love::Exception("%s center must contain finite numbers", context);
		settings.centerX = v.x;
		settings.centerY = v.y;
	}
	else
		lua_pop(L, 1);

	lua_getfield(L, table, "scale");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) == LUA_TNUMBER)
		{
			double value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(value))
				throw love::Exception("%s scale must be a finite number or lovex.math.Vec2", context);
			settings.scaleX = value;
			settings.scaleY = value;
		}
		else if (isVec2(L, -1))
		{
			Vec2 v = *checkVec2(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(v.x) || !std::isfinite(v.y))
				throw love::Exception("%s scale must contain finite numbers", context);
			settings.scaleX = v.x;
			settings.scaleY = v.y;
		}
		else
		{
			lua_pop(L, 1);
			throw love::Exception("%s scale must be a finite number or lovex.math.Vec2", context);
		}
	}
	else
		lua_pop(L, 1);

	readBoolField(L, table, "flipX", settings.flipX, context);
	readBoolField(L, table, "flipY", settings.flipY, context);
}

void drawSpriteQuad(graphics::Graphics *gfx, graphics::Texture *texture, graphics::Quad *quad,
	const SpriteDrawSettingsData &settings, double frameWidth, double frameHeight)
{
	double originX = settings.centerX * frameWidth;
	double originY = settings.centerY * frameHeight;
	double scaleX = settings.scaleX * (settings.flipX ? -1.0 : 1.0);
	double scaleY = settings.scaleY * (settings.flipY ? -1.0 : 1.0);

	Matrix4 local(
		(float) settings.x,
		(float) settings.y,
		(float) settings.rotation,
		(float) scaleX,
		(float) scaleY,
		(float) originX,
		(float) originY,
		0.0f,
		0.0f
	);
	gfx->draw(texture, quad, local);
}

void initLovexGraphicsSprite(lua_State *L, int moduleIndex)
{
	initSpriteMethods(L);
	lua_pushcfunction(L, w_newSprite);
	lua_setfield(L, moduleIndex, "newSprite");
}

} // lovex
} // love
