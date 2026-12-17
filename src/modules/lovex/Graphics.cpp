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
#include "common/Color.h"
#include "common/Exception.h"
#include "common/Module.h"
#include "graphics/Graphics.h"
#include "graphics/Mesh.h"
#include "graphics/Shader.h"
#include "graphics/Texture.h"
#include "graphics/vertex.h"
#include "math/Transform.h"

// STD
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

struct NinePatchCache
{
	graphics::Graphics *graphics = nullptr;
	uint64_t generation = 0;
	StrongRef<graphics::Shader> shader;
	StrongRef<graphics::Mesh> mesh;
};

NinePatchCache &getCache()
{
	// Intentionally never destroyed: the cached GPU objects should not be
	// released during static teardown after love.graphics has shut down.
	static NinePatchCache *cache = new NinePatchCache();
	return *cache;
}

const char *NINEPATCH_VERTEX_SHADER = R"GLSL(
extern vec4 uRect;
varying highp vec2 vLocal;

vec4 position(mat4 clipSpaceFromLocal, vec4 localPosition)
{
	vec2 local = localPosition.xy * uRect.zw;
	vLocal = local;
	vec2 pos = uRect.xy + local;
	return clipSpaceFromLocal * vec4(pos, 0.0, 1.0);
}
)GLSL";

const char *NINEPATCH_FRAGMENT_SHADER = R"GLSL(
extern vec4 uDstSize;
extern vec4 uSrcRect;
extern vec4 uTexSize;
extern vec4 uInsets;
extern number uTile;
varying highp vec2 vLocal;

float mapSlice(float pos, float dstSpan, float srcStart, float srcSpan,
	float insetA, float insetB, float dstA, float dstB, bool tile)
{
	if (dstA > 0.0 && pos < dstA)
		return srcStart + (pos / dstA) * insetA;

	if (dstB > 0.0 && pos >= dstSpan - dstB)
	{
		float fromEnd = dstSpan - pos;
		return srcStart + srcSpan - (fromEnd / dstB) * insetB;
	}

	float midPos = pos - dstA;
	float srcMid = srcSpan - insetA - insetB;
	float dstMid = dstSpan - dstA - dstB;
	if (srcMid <= 0.0)
		return srcStart + insetA;

	if (tile)
		return srcStart + insetA + mod(midPos, srcMid);

	float t = dstMid > 0.0 ? midPos / dstMid : 0.0;
	return srcStart + insetA + clamp(t, 0.0, 1.0) * srcMid;
}

vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords)
{
	float sumX = uInsets.x + uInsets.z;
	float sumY = uInsets.y + uInsets.w;
	float scaleX = (sumX > 0.0 && uDstSize.x < sumX) ? uDstSize.x / sumX : 1.0;
	float scaleY = (sumY > 0.0 && uDstSize.y < sumY) ? uDstSize.y / sumY : 1.0;

	float dl = uInsets.x * scaleX;
	float dr = uInsets.z * scaleX;
	float dt = uInsets.y * scaleY;
	float db = uInsets.w * scaleY;

	bool tile = uTile > 0.5;
	vec2 src = vec2(
		mapSlice(vLocal.x, uDstSize.x, uSrcRect.x, uSrcRect.z,
			uInsets.x, uInsets.z, dl, dr, tile),
		mapSlice(vLocal.y, uDstSize.y, uSrcRect.y, uSrcRect.w,
			uInsets.y, uInsets.w, dt, db, tile)
	);

	src = clamp(src, uSrcRect.xy, uSrcRect.xy + uSrcRect.zw);
	vec2 uv = src / uTexSize.xy;
	return Texel(tex, uv) * color;
}
)GLSL";

void ensureCache(graphics::Graphics *gfx, NinePatchCache &cache)
{
	uint64_t generation = graphics::Graphics::getInstanceGeneration();
	if (cache.graphics != gfx || cache.generation != generation)
	{
		cache.mesh.set(nullptr);
		cache.shader.set(nullptr);
		cache.graphics = gfx;
		cache.generation = generation;
	}

	if (!cache.shader)
	{
		std::vector<std::string> stages;
		stages.emplace_back(NINEPATCH_VERTEX_SHADER);
		stages.emplace_back(NINEPATCH_FRAGMENT_SHADER);

		graphics::Shader::CompileOptions options;
		options.debugName = "lovex.graphics.ninepatch";

		graphics::Shader *shader = gfx->newShader(stages, options);
		if (shader == nullptr)
			throw love::Exception("Could not create shader for lovex.graphics.ninepatch");
		cache.shader.set(shader, Acquire::NORETAIN);
	}

	if (!cache.mesh)
	{
		const graphics::Vertex vertices[4] = {
			{0.0f, 0.0f, 0.0f, 0.0f, Color32(255, 255, 255, 255)},
			{1.0f, 0.0f, 1.0f, 0.0f, Color32(255, 255, 255, 255)},
			{1.0f, 1.0f, 1.0f, 1.0f, Color32(255, 255, 255, 255)},
			{0.0f, 1.0f, 0.0f, 1.0f, Color32(255, 255, 255, 255)},
		};

		graphics::Mesh *mesh = gfx->newMesh(graphics::Mesh::getDefaultVertexFormat(),
			vertices, sizeof(vertices), graphics::PRIMITIVE_TRIANGLE_FAN,
			graphics::BUFFERDATAUSAGE_STATIC);
		if (mesh == nullptr)
			throw love::Exception("Could not create mesh for lovex.graphics.ninepatch");
		cache.mesh.set(mesh, Acquire::NORETAIN);
	}
}

const graphics::Shader::UniformInfo *requireFloatUniform(graphics::Shader *shader,
	const char *name, int components)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active)
		throw love::Exception("lovex.graphics.ninepatch shader has no active uniform '%s'", name);
	if (info->baseType != graphics::Shader::UNIFORM_FLOAT || info->count != 1 || info->components != components)
		throw love::Exception("lovex.graphics.ninepatch uniform '%s' must be a %d-component number", name, components);
	return info;
}

void sendVec4(graphics::Shader *shader, const char *name, float a, float b, float c, float d)
{
	const graphics::Shader::UniformInfo *info = requireFloatUniform(shader, name, 4);
	info->floats[0] = a;
	info->floats[1] = b;
	info->floats[2] = c;
	info->floats[3] = d;
	shader->updateUniform(info, 1);
}

void sendNumber(graphics::Shader *shader, const char *name, float value)
{
	const graphics::Shader::UniformInfo *info = requireFloatUniform(shader, name, 1);
	info->floats[0] = value;
	shader->updateUniform(info, 1);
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

void validateTableKeys(lua_State *L, int table, const char *context,
	const char *const *allowed, size_t count)
{
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("%s must have string keys", context);
		}
		std::string key(lua_tostring(L, -2));
		if (!keyAllowed(key, allowed, count))
		{
			lua_pop(L, 2);
			throw love::Exception("unknown %s '%s'", context, key.c_str());
		}
		lua_pop(L, 1);
	}
}

double readFiniteNumber(lua_State *L, int idx, const char *what, bool positive)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		throw love::Exception("lovex.graphics.ninepatch %s must be a %sfinite number",
			what, positive ? "positive " : "");
	double value = lua_tonumber(L, idx);
	if (!std::isfinite(value) || (positive && value <= 0.0))
		throw love::Exception("lovex.graphics.ninepatch %s must be a %sfinite number",
			what, positive ? "positive " : "");
	return value;
}

bool readIntegerField(lua_State *L, int table, const char *field, const char *message,
	long long &out)
{
	lua_getfield(L, table, field);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return false;
	}
	if (!lua_isinteger(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("%s", message);
	}
	lua_Integer value = lua_tointeger(L, -1);
	lua_pop(L, 1);
	out = (long long) value;
	return true;
}

struct ParsedNinePatch
{
	double x = 0.0;
	double y = 0.0;
	double width = 0.0;
	double height = 0.0;

	long long left = 0;
	long long top = 0;
	long long right = 0;
	long long bottom = 0;

	long long srcX = 0;
	long long srcY = 0;
	long long srcW = 0;
	long long srcH = 0;

	bool tile = false;
};

void drawNinepatch(lua_State *L)
{
	graphics::Texture *texture = luax_totype<graphics::Texture>(L, 1);
	if (texture == nullptr)
		throw love::Exception("lovex.graphics.ninepatch texture must be a love.graphics.Texture");

	int textureWidth = texture->getPixelWidth();
	int textureHeight = texture->getPixelHeight();
	if (textureWidth <= 0 || textureHeight <= 0)
		throw love::Exception("lovex.graphics.ninepatch texture has no pixels");

	ParsedNinePatch parsed;
	parsed.x = readFiniteNumber(L, 2, "x", false);
	parsed.y = readFiniteNumber(L, 3, "y", false);
	parsed.width = readFiniteNumber(L, 4, "width", true);
	parsed.height = readFiniteNumber(L, 5, "height", true);

	parsed.srcW = textureWidth;
	parsed.srcH = textureHeight;

	if (!lua_isnoneornil(L, 6))
	{
		if (!lua_istable(L, 6))
			throw love::Exception("lovex.graphics.ninepatch settings must be a table");

		int settings = lua_absindex(L, 6);
		static const char *const settingKeys[] = {"insets", "mode", "source"};
		validateTableKeys(L, settings, "ninepatch setting", settingKeys, 3);

		lua_getfield(L, settings, "insets");
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) == LUA_TNUMBER)
			{
				if (!lua_isinteger(L, -1))
				{
					lua_pop(L, 1);
					throw love::Exception("ninepatch insets must be a non-negative integer or table");
				}
				lua_Integer value = lua_tointeger(L, -1);
				if (value < 0)
				{
					lua_pop(L, 1);
					throw love::Exception("ninepatch insets must be a non-negative integer or table");
				}
				parsed.left = parsed.top = parsed.right = parsed.bottom = (long long) value;
			}
			else if (lua_istable(L, -1))
			{
				int insets = lua_absindex(L, -1);
				static const char *const insetKeys[] = {"left", "top", "right", "bottom"};
				validateTableKeys(L, insets, "ninepatch insets field", insetKeys, 4);

				readIntegerField(L, insets, "left",
					"ninepatch insets 'left' must be a non-negative integer", parsed.left);
				readIntegerField(L, insets, "top",
					"ninepatch insets 'top' must be a non-negative integer", parsed.top);
				readIntegerField(L, insets, "right",
					"ninepatch insets 'right' must be a non-negative integer", parsed.right);
				readIntegerField(L, insets, "bottom",
					"ninepatch insets 'bottom' must be a non-negative integer", parsed.bottom);

				if (parsed.left < 0 || parsed.top < 0 || parsed.right < 0 || parsed.bottom < 0)
				{
					lua_pop(L, 1);
					throw love::Exception("ninepatch insets must be non-negative integers");
				}
			}
			else
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch insets must be a number or table");
			}
		}
		lua_pop(L, 1);

		lua_getfield(L, settings, "mode");
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TSTRING)
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch mode must be 'stretch' or 'tile'");
			}
			std::string mode(lua_tostring(L, -1));
			if (mode == "tile")
				parsed.tile = true;
			else if (mode != "stretch")
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch mode must be 'stretch' or 'tile'");
			}
		}
		lua_pop(L, 1);

		lua_getfield(L, settings, "source");
		if (!lua_isnil(L, -1))
		{
			if (!lua_istable(L, -1))
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch source must be a table");
			}
			int source = lua_absindex(L, -1);
			static const char *const sourceKeys[] = {"x", "y", "w", "h"};
			validateTableKeys(L, source, "ninepatch source field", sourceKeys, 4);

			long long value = 0;
			if (readIntegerField(L, source, "x", "ninepatch source 'x' must be an integer", value))
				parsed.srcX = value;
			if (readIntegerField(L, source, "y", "ninepatch source 'y' must be an integer", value))
				parsed.srcY = value;

			bool hasW = readIntegerField(L, source, "w", "ninepatch source 'w' must be an integer", value);
			if (hasW)
				parsed.srcW = value;
			bool hasH = readIntegerField(L, source, "h", "ninepatch source 'h' must be an integer", value);
			if (hasH)
				parsed.srcH = value;

			if (parsed.srcX < 0 || parsed.srcY < 0)
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch source rectangle must lie inside texture bounds");
			}
			if (!hasW)
				parsed.srcW = (long long) textureWidth - parsed.srcX;
			if (!hasH)
				parsed.srcH = (long long) textureHeight - parsed.srcY;
			if (parsed.srcW <= 0 || parsed.srcH <= 0)
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch source width and height must be positive");
			}
			if (parsed.srcX > textureWidth || parsed.srcY > textureHeight ||
				parsed.srcW > (long long) textureWidth - parsed.srcX ||
				parsed.srcH > (long long) textureHeight - parsed.srcY)
			{
				lua_pop(L, 1);
				throw love::Exception("ninepatch source rectangle must lie inside texture bounds");
			}
		}
		lua_pop(L, 1);
	}

	if (parsed.left > parsed.srcW || parsed.right > parsed.srcW - parsed.left)
		throw love::Exception("ninepatch insets left + right must not exceed source width");
	if (parsed.top > parsed.srcH || parsed.bottom > parsed.srcH - parsed.top)
		throw love::Exception("ninepatch insets top + bottom must not exceed source height");

	int srcX = (int) parsed.srcX;
	int srcY = (int) parsed.srcY;
	int srcW = (int) parsed.srcW;
	int srcH = (int) parsed.srcH;
	int left = (int) parsed.left;
	int top = (int) parsed.top;
	int right = (int) parsed.right;
	int bottom = (int) parsed.bottom;

	graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before calling lovex.graphics.ninepatch");

	NinePatchCache &cache = getCache();
	ensureCache(gfx, cache);

	gfx->push(graphics::Graphics::STACK_ALL);
	try
	{
		gfx->setMeshCullMode(graphics::CULL_NONE);
		gfx->setShader(cache.shader.get());

		sendVec4(cache.shader.get(), "uRect",
			(float) parsed.x, (float) parsed.y, (float) parsed.width, (float) parsed.height);
		sendVec4(cache.shader.get(), "uDstSize",
			(float) parsed.width, (float) parsed.height, 0.0f, 0.0f);
		sendVec4(cache.shader.get(), "uSrcRect",
			(float) srcX, (float) srcY, (float) srcW, (float) srcH);
		sendVec4(cache.shader.get(), "uTexSize",
			(float) textureWidth, (float) textureHeight, 0.0f, 0.0f);
		sendVec4(cache.shader.get(), "uInsets",
			(float) left, (float) top, (float) right, (float) bottom);
		sendNumber(cache.shader.get(), "uTile", parsed.tile ? 1.0f : 0.0f);

		cache.mesh->setTexture(texture);
		gfx->draw(cache.mesh.get(), Matrix4());
		cache.mesh->setTexture();
		gfx->pop();
	}
	catch (...)
	{
		cache.mesh->setTexture();
		gfx->pop();
		throw;
	}
}

int w_ninepatch(lua_State *L)
{
	luax_catchexcept(L, [&]() { drawNinepatch(L); });
	return 0;
}

static const luaL_Reg functions[] = {
	{"ninepatch", w_ninepatch},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_graphics(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, functions, 0);
	initLovexGraphicsSprite(L, moduleIndex);
	initLovexGraphicsAnim(L, moduleIndex);
	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "graphics");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
