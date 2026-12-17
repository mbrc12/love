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

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "common/Reference.h"
#include "common/pixelformat.h"
#include "graphics/Graphics.h"
#include "graphics/Shader.h"
#include "graphics/Texture.h"
#include "graphics/renderstate.h"

// STD
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr const char *EFFECT_MT = "lovex.post.Effect";
constexpr const char *CHAIN_MT = "lovex.post.Chain";
constexpr uint32_t EFFECT_MAGIC = 0x50454600u;
constexpr uint32_t CHAIN_MAGIC = 0x50434800u;

enum class EffectKind
{
	Custom,
	Glow,
	ChromaSep,
	Scanlines,
	Phosphor,
	FilmGrain
};

struct Param
{
	std::string name;
	int components = 1;
	double values[4] = {0.0, 0.0, 0.0, 0.0};
	bool hasMin = false;
	bool exclusiveMin = false;
	double minValue = 0.0;
	bool hasMax = false;
	bool exclusiveMax = false;
	double maxValue = 0.0;
};

struct EffectImpl
{
	EffectKind kind = EffectKind::Custom;
	std::string name;
	bool enabled = true;
	std::vector<Param> params;
	std::unordered_map<std::string, size_t> paramMap;

	StrongRef<graphics::Shader> customShader;
	StrongRef<graphics::Shader> glowThreshold;
	StrongRef<graphics::Shader> glowBlur;
	StrongRef<graphics::Shader> glowCombine;
	StrongRef<graphics::Shader> chromaShader;
	StrongRef<graphics::Shader> scanlinesShader;
	StrongRef<graphics::Shader> phosphorShader;
	StrongRef<graphics::Shader> grainShader;
};

struct EffectUser
{
	EffectImpl *impl = nullptr;
	uint32_t magic = EFFECT_MAGIC;
};

struct EffectEntry
{
	EffectImpl *impl = nullptr;
	std::unique_ptr<Reference> ref;
};

struct ChainImpl
{
	std::vector<EffectEntry> effects;
	PixelFormat format = PIXELFORMAT_NORMAL;
	graphics::SamplerState sampler;
	float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	int width = 0;
	int height = 0;
	graphics::Graphics *gfx = nullptr;
	uint64_t gfxGeneration = 0;
	int bufferCount = 0;
	StrongRef<graphics::Texture> buffers[3];
};

struct ChainUser
{
	ChainImpl *impl = nullptr;
	uint32_t magic = CHAIN_MAGIC;
};

EffectImpl *checkEffect(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(EffectUser))
		throw love::Exception("bad argument #%d (lovex.post.Effect expected)", idx);
	EffectUser *user = static_cast<EffectUser *>(memory);
	if (user->magic != EFFECT_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.post.Effect");
	return user->impl;
}

ChainImpl *checkChain(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(ChainUser))
		throw love::Exception("bad argument #%d (lovex.post.Chain expected)", idx);
	ChainUser *user = static_cast<ChainUser *>(memory);
	if (user->magic != CHAIN_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.post.Chain");
	return user->impl;
}

EffectUser *pushEffect(lua_State *L, EffectImpl *impl)
{
	EffectUser *user = static_cast<EffectUser *>(lua_newuserdatauv(L, sizeof(EffectUser), 0));
	user->impl = impl;
	user->magic = EFFECT_MAGIC;
	luaL_setmetatable(L, EFFECT_MT);
	return user;
}

ChainUser *pushChain(lua_State *L, ChainImpl *impl)
{
	ChainUser *user = static_cast<ChainUser *>(lua_newuserdatauv(L, sizeof(ChainUser), 0));
	user->impl = impl;
	user->magic = CHAIN_MAGIC;
	luaL_setmetatable(L, CHAIN_MT);
	return user;
}

std::unique_ptr<Reference> retainReference(lua_State *L, int idx)
{
	lua_pushvalue(L, idx);
	return std::make_unique<Reference>(L);
}

double readFiniteNumber(lua_State *L, int idx, const char *label)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		throw love::Exception("%s must be a finite number", label);
	double value = lua_tonumber(L, idx);
	if (!std::isfinite(value))
		throw love::Exception("%s must be a finite number", label);
	return value;
}

void validateParamRange(const EffectImpl &effect, const Param &param, const double values[4])
{
	for (int i = 0; i < param.components; i++)
	{
		double value = values[i];
		if (!std::isfinite(value))
			throw love::Exception("%s.%s must contain finite numbers", effect.name.c_str(), param.name.c_str());
		bool minInvalid = param.hasMin && (param.exclusiveMin ? value <= param.minValue : value < param.minValue);
		bool maxInvalid = param.hasMax && (param.exclusiveMax ? value >= param.maxValue : value > param.maxValue);
		if (minInvalid || maxInvalid)
		{
			if (param.hasMin && param.hasMax && !param.exclusiveMin && !param.exclusiveMax)
				throw love::Exception("%s.%s must be between %g and %g", effect.name.c_str(), param.name.c_str(), param.minValue, param.maxValue);
			if (minInvalid)
				throw love::Exception("%s.%s must be %s %g", effect.name.c_str(), param.name.c_str(), param.exclusiveMin ? "greater than" : "at least", param.minValue);
			throw love::Exception("%s.%s must be %s %g", effect.name.c_str(), param.name.c_str(), param.exclusiveMax ? "less than" : "at most", param.maxValue);
		}
	}
}

void parseParamValue(lua_State *L, int idx, EffectImpl &effect, const Param &param, double out[4])
{
	for (int i = 0; i < param.components; i++)
		out[i] = 0.0;

	if (param.components == 1)
	{
		if (lua_type(L, idx) != LUA_TNUMBER)
			throw love::Exception("%s.%s must be a finite number", effect.name.c_str(), param.name.c_str());
		double value = lua_tonumber(L, idx);
		if (!std::isfinite(value))
			throw love::Exception("%s.%s must be a finite number", effect.name.c_str(), param.name.c_str());
		out[0] = value;
	}
	else
	{
		if (!lua_istable(L, idx))
			throw love::Exception("%s.%s must be a table of %d numbers", effect.name.c_str(), param.name.c_str(), param.components);
		int tableIdx = lua_absindex(L, idx);
		size_t length = lua_rawlen(L, tableIdx);
		if ((int) length != param.components)
			throw love::Exception("%s.%s must have %d components", effect.name.c_str(), param.name.c_str(), param.components);

		lua_pushnil(L);
		while (lua_next(L, tableIdx) != 0)
		{
			if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || lua_tointeger(L, -2) > param.components)
			{
				lua_pop(L, 2);
				throw love::Exception("%s.%s must be an array of %d numbers", effect.name.c_str(), param.name.c_str(), param.components);
			}
			lua_pop(L, 1);
		}

		for (int i = 0; i < param.components; i++)
		{
			lua_rawgeti(L, tableIdx, i + 1);
			if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
			{
				lua_pop(L, 1);
				throw love::Exception("%s.%s must contain finite numbers", effect.name.c_str(), param.name.c_str());
			}
			out[i] = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
	}

	validateParamRange(effect, param, out);
}

void pushParamValue(lua_State *L, const Param &param)
{
	if (param.components == 1)
	{
		lua_pushnumber(L, param.values[0]);
		return;
	}
	lua_createtable(L, param.components, 0);
	for (int i = 0; i < param.components; i++)
	{
		lua_pushnumber(L, param.values[i]);
		lua_rawseti(L, -2, i + 1);
	}
}

void setParamValue(lua_State *L, EffectImpl &effect, Param &param, int idx)
{
	double values[4];
	parseParamValue(L, idx, effect, param, values);
	for (int i = 0; i < param.components; i++)
		param.values[i] = values[i];
}

Param &addParam(EffectImpl &effect, const char *name, int components, const double *defaults)
{
	Param param;
	param.name = name;
	param.components = components;
	for (int i = 0; i < components; i++)
		param.values[i] = defaults[i];
	effect.paramMap[param.name] = effect.params.size();
	effect.params.push_back(param);
	return effect.params.back();
}

void addRange(Param &param, double minValue, bool exclusiveMin, double maxValue, bool exclusiveMax)
{
	param.hasMin = true;
	param.minValue = minValue;
	param.exclusiveMin = exclusiveMin;
	param.hasMax = true;
	param.maxValue = maxValue;
	param.exclusiveMax = exclusiveMax;
}

void addMin(Param &param, double minValue, bool exclusiveMin)
{
	param.hasMin = true;
	param.minValue = minValue;
	param.exclusiveMin = exclusiveMin;
}

void addMax(Param &param, double maxValue, bool exclusiveMax)
{
	param.hasMax = true;
	param.maxValue = maxValue;
	param.exclusiveMax = exclusiveMax;
}

void parseParamsTable(lua_State *L, int idx, EffectImpl &effect)
{
	if (!lua_istable(L, idx))
		throw love::Exception("post effect params must be a table");
	idx = lua_absindex(L, idx);

	lua_pushnil(L);
	while (lua_next(L, idx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("post effect params keys must be strings");
		}
		size_t length = 0;
		const char *key = lua_tolstring(L, -2, &length);
		std::string name(key, length);
		auto it = effect.paramMap.find(name);
		if (it == effect.paramMap.end())
		{
			lua_pop(L, 2);
			throw love::Exception("%s has no parameter '%s'", effect.name.c_str(), name.c_str());
		}
		setParamValue(L, effect, effect.params[it->second], -1);
		lua_pop(L, 1);
	}
}

graphics::Graphics *getGraphics(const char *message)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("%s", message);
	return gfx;
}

StrongRef<graphics::Shader> compileShader(graphics::Graphics *gfx, const char *source, const char *name)
{
	std::vector<std::string> stages;
	stages.emplace_back(source);
	graphics::Shader::CompileOptions options;
	options.debugName = name;
	graphics::Shader *shader = gfx->newShader(stages, options);
	if (shader == nullptr)
		throw love::Exception("Could not create shader for lovex.post effect '%s'", name);
	StrongRef<graphics::Shader> ref(shader, Acquire::NORETAIN);
	return ref;
}

const graphics::Shader::UniformInfo *requireFloatUniform(graphics::Shader *shader, const char *name, int components, const char *context)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active)
		throw love::Exception("%s has no active uniform '%s'", context, name);
	if (info->baseType != graphics::Shader::UNIFORM_FLOAT || info->count != 1 || info->components != components)
		throw love::Exception("%s uniform '%s' must be a %d-component number", context, name, components);
	return info;
}

void sendRawUniform(graphics::Shader *shader, const char *name, const float *values, int components, const char *context)
{
	const graphics::Shader::UniformInfo *info = requireFloatUniform(shader, name, components, context);
	for (int i = 0; i < components; i++)
		info->floats[i] = values[i];
	shader->updateUniform(info, 1);
}

void sendFloatArrayUniform(graphics::Shader *shader, const char *name, const float *values, int count, const char *context)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active)
		throw love::Exception("%s has no active uniform '%s'", context, name);
	if (info->baseType != graphics::Shader::UNIFORM_FLOAT || info->components != 1 || info->count != count)
		throw love::Exception("%s uniform '%s' must be a %d-element number array", context, name, count);
	for (int i = 0; i < count; i++)
		info->floats[i] = values[i];
	shader->updateUniform(info, count);
}

void sendParamUniform(graphics::Shader *shader, const char *name, const Param &param, const char *context)
{
	float values[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	for (int i = 0; i < param.components; i++)
		values[i] = (float) param.values[i];
	sendRawUniform(shader, name, values, param.components, context);
}

const Param &getParam(const EffectImpl &effect, const char *name)
{
	auto it = effect.paramMap.find(name);
	if (it == effect.paramMap.end())
		throw love::Exception("internal error: missing post parameter '%s' on '%s'", name, effect.name.c_str());
	return effect.params[it->second];
}

void sendNameParam(graphics::Shader *shader, const EffectImpl &effect, const char *paramName, const char *uniformName)
{
	const Param &param = getParam(effect, paramName);
	sendParamUniform(shader, uniformName, param, effect.name.c_str());
}

void sendTextureUniform(graphics::Shader *shader, const char *name, graphics::Texture *texture, const char *context)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active)
		throw love::Exception("%s has no active image uniform '%s'", context, name);
	if (info->baseType != graphics::Shader::UNIFORM_SAMPLER)
		throw love::Exception("%s uniform '%s' must be an image", context, name);
	graphics::Texture *textures[1] = {texture};
	shader->sendTextures(info, textures, 1);
}

void unbindTextureUniform(graphics::Shader *shader, const char *name, const char *context)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active || info->baseType != graphics::Shader::UNIFORM_SAMPLER)
		return;
	graphics::Texture *textures[1] = {nullptr};
	shader->sendTextures(info, textures, 1);
}

// Shader sources. The pipeline does not interpret colors; every shader owns its color math.
const char *GLOW_THRESHOLD_SHADER = R"GLSL(
extern number minLuma;

vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords)
{
	vec4 pixel = Texel(tex, tc);
	float luma = dot(vec3(0.299, 0.587, 0.114), pixel.rgb);
	return pixel * step(minLuma, luma) * color;
}
)GLSL";

const char *GLOW_BLUR_SHADER = R"GLSL(
extern vec2 direction;
extern number support;
extern number weights[17];

vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords)
{
	int radius = int(support);
	vec4 sum = vec4(0.0);
	float norm = 0.0;
	for (int i = -16; i <= 16; i++)
	{
		if (i < -radius || i > radius)
			continue;
		float w = weights[abs(i)];
		sum += Texel(tex, tc + direction * float(i)) * w;
		norm += w;
	}
	return (sum / norm) * color;
}
)GLSL";

const char *GLOW_COMBINE_SHADER = R"GLSL(
extern Image bloom;

vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords)
{
	vec4 original = Texel(tex, tc);
	vec4 glowing = Texel(bloom, tc);
	return vec4(original.rgb + glowing.rgb, original.a) * color;
}
)GLSL";

const char *CHROMA_SEP_SHADER = R"GLSL(
extern number angle;
extern number radius;

vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords)
{
	vec2 dir = vec2(cos(angle), sin(angle)) * radius / love_ScreenSize.xy;
	vec4 center = Texel(tex, tc);
	vec3 rgb = vec3(
		Texel(tex, tc - dir).r,
		center.g,
		Texel(tex, tc + dir).b
	);
	return vec4(rgb, center.a) * color;
}
)GLSL";

const char *SCANLINES_SHADER = R"GLSL(
extern number width;
extern number phase;
extern number thickness;
extern number opacity;
extern vec3 color;

vec4 effect(vec4 vertexColor, Image tex, vec2 tc, vec2 screen_coords)
{
	vec4 pixel = Texel(tex, tc);
	float wave = 0.5 * (sin(screen_coords.y * 3.141592653589793 / max(width, 0.0001) + phase) + 1.0);
	float line = pow(1.0 - wave, max(thickness, 0.0001));
	pixel.rgb = mix(pixel.rgb, color * pixel.a, clamp(line * opacity, 0.0, 1.0));
	return pixel * vertexColor;
}
)GLSL";

const char *PHOSPHOR_SHADER = R"GLSL(
extern number strength;

vec4 effect(vec4 vertexColor, Image tex, vec2 tc, vec2 screen_coords)
{
	vec4 pixel = Texel(tex, tc);
	float column = mod(floor(screen_coords.x), 3.0);
	vec3 mask = vec3(0.9);
	if (column < 1.0)
		mask.r = 1.2;
	else if (column < 2.0)
		mask.g = 1.2;
	else
		mask.b = 1.2;
	pixel.rgb *= mix(vec3(1.0), mask, strength);
	return pixel * vertexColor;
}
)GLSL";

const char *FILM_GRAIN_SHADER = R"GLSL(
extern number strength;
extern number size;
extern number seed;

float rand(vec2 p)
{
	return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

vec4 effect(vec4 vertexColor, Image tex, vec2 tc, vec2 screen_coords)
{
	vec4 pixel = Texel(tex, tc);
	vec2 cell = floor(screen_coords / max(size, 1.0));
	vec2 offset = vec2(seed * 0.1031, seed * 0.1737);
	float grain = rand(cell + offset) - 0.5;
	pixel.rgb = clamp(pixel.rgb + grain * strength, 0.0, 1.0);
	return pixel * vertexColor;
}
)GLSL";

std::unique_ptr<EffectImpl> newGlow(lua_State *L, int paramsIdx)
{
	auto gfx = getGraphics("love.graphics must be created before lovex.post effects");
	auto effect = std::make_unique<EffectImpl>();
	effect->kind = EffectKind::Glow;
	effect->name = "glow";

	double minLumaDefault[1] = {0.7};
	Param &minLuma = addParam(*effect, "minLuma", 1, minLumaDefault);
	addRange(minLuma, 0.0, false, 1.0, false);

	double strengthDefault[1] = {1.0};
	Param &strength = addParam(*effect, "strength", 1, strengthDefault);
	addMin(strength, 0.0, false);

	effect->glowThreshold = compileShader(gfx, GLOW_THRESHOLD_SHADER, "lovex.post glow threshold");
	effect->glowBlur = compileShader(gfx, GLOW_BLUR_SHADER, "lovex.post glow blur");
	effect->glowCombine = compileShader(gfx, GLOW_COMBINE_SHADER, "lovex.post glow combine");

	if (!lua_isnoneornil(L, paramsIdx))
		parseParamsTable(L, paramsIdx, *effect);
	return effect;
}

std::unique_ptr<EffectImpl> newChromaSep(lua_State *L, int paramsIdx)
{
	auto gfx = getGraphics("love.graphics must be created before lovex.post effects");
	auto effect = std::make_unique<EffectImpl>();
	effect->kind = EffectKind::ChromaSep;
	effect->name = "chromaSep";

	double angleDefault[1] = {0.0};
	addParam(*effect, "angle", 1, angleDefault);

	double radiusDefault[1] = {0.3};
	Param &radius = addParam(*effect, "radius", 1, radiusDefault);
	addMin(radius, 0.0, false);

	effect->chromaShader = compileShader(gfx, CHROMA_SEP_SHADER, "lovex.post chromaSep");

	if (!lua_isnoneornil(L, paramsIdx))
		parseParamsTable(L, paramsIdx, *effect);
	return effect;
}

std::unique_ptr<EffectImpl> newScanlines(lua_State *L, int paramsIdx)
{
	auto gfx = getGraphics("love.graphics must be created before lovex.post effects");
	auto effect = std::make_unique<EffectImpl>();
	effect->kind = EffectKind::Scanlines;
	effect->name = "scanlines";

	double widthDefault[1] = {2.0};
	Param &width = addParam(*effect, "width", 1, widthDefault);
	addMin(width, 0.0, true);

	double phaseDefault[1] = {0.0};
	addParam(*effect, "phase", 1, phaseDefault);

	double thicknessDefault[1] = {0.8};
	Param &thickness = addParam(*effect, "thickness", 1, thicknessDefault);
	addMin(thickness, 0.0, true);

	double opacityDefault[1] = {0.3};
	Param &opacity = addParam(*effect, "opacity", 1, opacityDefault);
	addRange(opacity, 0.0, false, 1.0, false);

	double colorDefault[3] = {0.0, 0.0, 0.0};
	Param &color = addParam(*effect, "color", 3, colorDefault);
	addRange(color, 0.0, false, 1.0, false);

	effect->scanlinesShader = compileShader(gfx, SCANLINES_SHADER, "lovex.post scanlines");

	if (!lua_isnoneornil(L, paramsIdx))
		parseParamsTable(L, paramsIdx, *effect);
	return effect;
}

std::unique_ptr<EffectImpl> newPhosphor(lua_State *L, int paramsIdx)
{
	auto gfx = getGraphics("love.graphics must be created before lovex.post effects");
	auto effect = std::make_unique<EffectImpl>();
	effect->kind = EffectKind::Phosphor;
	effect->name = "phosphor";

	double strengthDefault[1] = {0.18};
	Param &strength = addParam(*effect, "strength", 1, strengthDefault);
	addRange(strength, 0.0, false, 1.0, false);

	effect->phosphorShader = compileShader(gfx, PHOSPHOR_SHADER, "lovex.post phosphor");

	if (!lua_isnoneornil(L, paramsIdx))
		parseParamsTable(L, paramsIdx, *effect);
	return effect;
}

std::unique_ptr<EffectImpl> newFilmGrain(lua_State *L, int paramsIdx)
{
	auto gfx = getGraphics("love.graphics must be created before lovex.post effects");
	auto effect = std::make_unique<EffectImpl>();
	effect->kind = EffectKind::FilmGrain;
	effect->name = "filmGrain";

	double strengthDefault[1] = {0.08};
	Param &strength = addParam(*effect, "strength", 1, strengthDefault);
	addMin(strength, 0.0, false);

	double sizeDefault[1] = {1.0};
	Param &size = addParam(*effect, "size", 1, sizeDefault);
	addMin(size, 1.0, false);

	double seedDefault[1] = {0.0};
	addParam(*effect, "seed", 1, seedDefault);

	effect->grainShader = compileShader(gfx, FILM_GRAIN_SHADER, "lovex.post filmGrain");

	if (!lua_isnoneornil(L, paramsIdx))
		parseParamsTable(L, paramsIdx, *effect);
	return effect;
}

std::unique_ptr<EffectImpl> newCustomEffect(lua_State *L, int specIdx)
{
	if (!lua_istable(L, specIdx))
		throw love::Exception("lovex.post.newEffect spec must be a table");
	specIdx = lua_absindex(L, specIdx);

	static const char *allowed[] = {"name", "shader", "params"};
	lua_pushnil(L);
	while (lua_next(L, specIdx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("newEffect spec keys must be strings");
		}
		size_t length = 0;
		const char *key = lua_tolstring(L, -2, &length);
		std::string name(key, length);
		bool known = false;
		for (const char *entry : allowed)
		{
			if (name == entry)
			{
				known = true;
				break;
			}
		}
		if (!known)
		{
			lua_pop(L, 2);
			throw love::Exception("unknown newEffect field '%s'", name.c_str());
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, specIdx, "name");
	if (lua_type(L, -1) != LUA_TSTRING)
	{
		lua_pop(L, 1);
		throw love::Exception("newEffect name must be a non-empty string");
	}
	size_t nameLength = 0;
	const char *nameText = lua_tolstring(L, -1, &nameLength);
	if (nameLength == 0)
	{
		lua_pop(L, 1);
		throw love::Exception("newEffect name must be a non-empty string");
	}
	std::string name(nameText, nameLength);
	lua_pop(L, 1);

	lua_getfield(L, specIdx, "shader");
	graphics::Shader *shader = luax_totype<graphics::Shader>(L, -1);
	if (shader == nullptr)
	{
		lua_pop(L, 1);
		throw love::Exception("newEffect shader must be a love.graphics.Shader");
	}
	lua_pop(L, 1);

	auto effect = std::make_unique<EffectImpl>();
	effect->kind = EffectKind::Custom;
	effect->name = name;
	effect->customShader.set(shader, Acquire::RETAIN);

	lua_getfield(L, specIdx, "params");
	if (!lua_isnil(L, -1))
	{
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("newEffect params must be a table");
		}
		int paramsIdx = lua_gettop(L);

		lua_pushnil(L);
		while (lua_next(L, paramsIdx) != 0)
		{
			if (lua_type(L, -2) != LUA_TSTRING)
			{
				lua_pop(L, 3);
				throw love::Exception("newEffect params keys must be strings");
			}
			size_t keyLength = 0;
			const char *keyText = lua_tolstring(L, -2, &keyLength);
			std::string key(keyText, keyLength);
			if (key == "name" || key == "enabled")
			{
				lua_pop(L, 3);
				throw love::Exception("newEffect parameter name '%s' is reserved", key.c_str());
			}

			Param param;
			param.name = key;
			if (lua_type(L, -1) == LUA_TNUMBER)
			{
				param.components = 1;
				param.values[0] = readFiniteNumber(L, -1, ("newEffect." + key).c_str());
			}
			else if (lua_istable(L, -1))
			{
				int valueIdx = lua_absindex(L, -1);
				size_t length = lua_rawlen(L, valueIdx);
				if (length < 2 || length > 4)
				{
					lua_pop(L, 3);
					throw love::Exception("newEffect.%s must have 2 to 4 components", key.c_str());
				}
				param.components = (int) length;
				lua_pushnil(L);
				while (lua_next(L, valueIdx) != 0)
				{
					if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || lua_tointeger(L, -2) > param.components)
					{
						lua_pop(L, 4);
						throw love::Exception("newEffect.%s must be an array of %d numbers", key.c_str(), param.components);
					}
					lua_pop(L, 1);
				}
				for (int i = 0; i < param.components; i++)
				{
					lua_rawgeti(L, valueIdx, i + 1);
					param.values[i] = readFiniteNumber(L, -1, ("newEffect." + key).c_str());
					lua_pop(L, 1);
				}
			}
			else
			{
				lua_pop(L, 3);
				throw love::Exception("newEffect.%s must be a finite number or a table of 2 to 4 numbers", key.c_str());
			}

			effect->paramMap[param.name] = effect->params.size();
			effect->params.push_back(param);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	else
		lua_pop(L, 1);

	// Validate parameter-to-uniform bindings up front.
	for (const Param &param : effect->params)
	{
		const graphics::Shader::UniformInfo *info = effect->customShader->getUniformInfo(param.name);
		if (info == nullptr || !info->active)
			throw love::Exception("Effect '%s' shader has no active uniform '%s'", effect->name.c_str(), param.name.c_str());
		if (info->baseType != graphics::Shader::UNIFORM_FLOAT || info->count != 1)
			throw love::Exception("Effect '%s' uniform '%s' must be a number or vector", effect->name.c_str(), param.name.c_str());
		if (info->components != param.components)
			throw love::Exception("Effect '%s' parameter '%s' must have %d components to match its uniform", effect->name.c_str(), param.name.c_str(), info->components);
	}

	return effect;
}

graphics::Texture *createCanvas(graphics::Graphics *gfx, int width, int height, PixelFormat format, const graphics::SamplerState &sampler)
{
	graphics::Texture::Settings settings;
	settings.width = width;
	settings.height = height;
	settings.renderTarget = true;
	settings.format = format;
	settings.msaa = 0;
	settings.dpiScale = 1.0f;

	graphics::Texture *texture = gfx->newTexture(settings);
	if (texture == nullptr)
		throw love::Exception("Could not create canvas for a lovex.post chain");
	texture->setSamplerState(sampler);
	return texture;
}

int requiredBufferCount(const ChainImpl &chain)
{
	for (const EffectEntry &entry : chain.effects)
	{
		if (entry.impl != nullptr && entry.impl->enabled && entry.impl->kind == EffectKind::Glow)
			return 3;
	}
	return 2;
}

void ensureBuffers(ChainImpl &chain, graphics::Graphics *gfx, int width, int height)
{
	const auto &caps = gfx->getCapabilities();
	const int maxSize = caps.limits[graphics::Graphics::LIMIT_TEXTURE_SIZE];
	if (width <= 0 || height <= 0 || width > maxSize || height > maxSize)
		throw love::Exception("post chain size %dx%d exceeds the graphics texture limit %d", width, height, maxSize);

	int needed = requiredBufferCount(chain);
	uint64_t generation = graphics::Graphics::getInstanceGeneration();
	if (chain.gfx == gfx && chain.gfxGeneration == generation && chain.width == width && chain.height == height &&
		chain.bufferCount >= needed && chain.buffers[0].get() != nullptr)
		return;

	StrongRef<graphics::Texture> created[3];
	for (int i = 0; i < needed; i++)
		created[i].set(createCanvas(gfx, width, height, chain.format, chain.sampler), Acquire::NORETAIN);

	for (int i = 0; i < 3; i++)
		chain.buffers[i] = i < needed ? created[i] : StrongRef<graphics::Texture>();
	chain.bufferCount = needed;
	chain.gfx = gfx;
	chain.gfxGeneration = generation;
	chain.width = width;
	chain.height = height;
}

void clearTexture(graphics::Graphics *gfx, graphics::Texture *target, const float color[4])
{
	gfx->setRenderTarget(graphics::Graphics::RenderTarget(target), 0);
	gfx->setScissor();
	gfx->clear(graphics::OptionalColorD(ColorD(color[0], color[1], color[2], color[3])),
		love::OptionalInt(), love::OptionalDouble());
}

void drawToTarget(graphics::Graphics *gfx, graphics::Texture *source, graphics::Texture *target, int width, int height)
{
	gfx->setRenderTarget(graphics::Graphics::RenderTarget(target), 0);
	gfx->setScissor();
	gfx->replaceTransform(Matrix4());
	float sourceW = static_cast<float>(source->getWidth());
	float sourceH = static_cast<float>(source->getHeight());
	if (sourceW <= 0.0f || sourceH <= 0.0f)
		throw love::Exception("post chain source texture has invalid dimensions");
	float sx = (float) width / sourceW;
	float sy = (float) height / sourceH;
	Matrix4 local(0.0f, 0.0f, 0.0f, sx, sy, 0.0f, 0.0f, 0.0f, 0.0f);
	gfx->draw(static_cast<graphics::Drawable *>(source), local);
}

void beginShaderPass(graphics::Graphics *gfx, graphics::Shader *shader, graphics::Texture *target)
{
	gfx->setShader(shader);
	gfx->setRenderTarget(graphics::Graphics::RenderTarget(target), 0);
	gfx->setScissor();
	gfx->replaceTransform(Matrix4());
	gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
	gfx->setBlendMode(graphics::BLEND_NONE, graphics::BLENDALPHA_PREMULTIPLIED);
	gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
	gfx->setStencilMode();
	gfx->setWireframe(false);
}

void runSinglePass(graphics::Graphics *gfx, const EffectImpl &effect, graphics::Shader *shader, graphics::Texture *input, graphics::Texture *target, int width, int height)
{
	beginShaderPass(gfx, shader, target);

	if (effect.kind == EffectKind::Custom)
	{
		for (const Param &param : effect.params)
			sendParamUniform(shader, param.name.c_str(), param, effect.name.c_str());
	}
	else if (effect.kind == EffectKind::ChromaSep)
	{
		sendNameParam(shader, effect, "angle", "angle");
		sendNameParam(shader, effect, "radius", "radius");
	}
	else if (effect.kind == EffectKind::Scanlines)
	{
		sendNameParam(shader, effect, "width", "width");
		sendNameParam(shader, effect, "phase", "phase");
		sendNameParam(shader, effect, "thickness", "thickness");
		sendNameParam(shader, effect, "opacity", "opacity");
		sendNameParam(shader, effect, "color", "color");
	}
	else if (effect.kind == EffectKind::Phosphor)
	{
		sendNameParam(shader, effect, "strength", "strength");
	}
	else if (effect.kind == EffectKind::FilmGrain)
	{
		sendNameParam(shader, effect, "strength", "strength");
		sendNameParam(shader, effect, "size", "size");
		sendNameParam(shader, effect, "seed", "seed");
	}

	drawToTarget(gfx, input, target, width, height);
}

int applyGlow(graphics::Graphics *gfx, const EffectImpl &effect, graphics::Texture *const buffers[3], int current, int width, int height)
{
	int bufferX = (current + 1) % 3;
	int bufferY = (current + 2) % 3;
	graphics::Texture *input = buffers[current];
	graphics::Texture *scratchX = buffers[bufferX];
	graphics::Texture *scratchY = buffers[bufferY];

	const Param &minLuma = getParam(effect, "minLuma");
	const Param &strength = getParam(effect, "strength");
	float sigma = (float) strength.values[0];

	// Precompute normalized Gaussian weights once per pass instead of per pixel.
	float weights[17] = {};
	int support = 0;
	if (sigma > 0.0f)
		support = std::min(16, (int) std::ceil(3.0 * sigma));
	double norm = 1.0;
	weights[0] = 1.0f;
	for (int i = 1; i <= support; i++)
	{
		double fi = (double) i;
		double w = std::exp(-0.5 * fi * fi / ((double) sigma * (double) sigma));
		weights[i] = (float) w;
		norm += 2.0 * w;
	}
	if (norm > 0.0)
	{
		for (int i = 0; i <= support; i++)
			weights[i] = (float) (weights[i] / norm);
	}
	float supportRaw[1] = {(float) support};

	// Threshold.
	graphics::Shader *threshold = effect.glowThreshold.get();
	beginShaderPass(gfx, threshold, scratchX);
	sendParamUniform(threshold, "minLuma", minLuma, effect.name.c_str());
	drawToTarget(gfx, input, scratchX, width, height);

	// Horizontal blur.
	graphics::Shader *blur = effect.glowBlur.get();
	beginShaderPass(gfx, blur, scratchY);
	float dirX[2] = {1.0f / (float) width, 0.0f};
	sendRawUniform(blur, "direction", dirX, 2, effect.name.c_str());
	sendRawUniform(blur, "support", supportRaw, 1, effect.name.c_str());
	sendFloatArrayUniform(blur, "weights", weights, 17, effect.name.c_str());
	drawToTarget(gfx, scratchX, scratchY, width, height);

	// Vertical blur.
	beginShaderPass(gfx, blur, scratchX);
	float dirY[2] = {0.0f, 1.0f / (float) height};
	sendRawUniform(blur, "direction", dirY, 2, effect.name.c_str());
	sendRawUniform(blur, "support", supportRaw, 1, effect.name.c_str());
	sendFloatArrayUniform(blur, "weights", weights, 17, effect.name.c_str());
	drawToTarget(gfx, scratchY, scratchX, width, height);

	// Combine original input with the blurred threshold buffer.
	graphics::Shader *combine = effect.glowCombine.get();
	beginShaderPass(gfx, combine, scratchY);
	sendTextureUniform(combine, "bloom", scratchX, effect.name.c_str());
	drawToTarget(gfx, input, scratchY, width, height);
	unbindTextureUniform(combine, "bloom", effect.name.c_str());

	return bufferY;
}

graphics::Texture *applyChainAndGetOutput(ChainImpl &chain, graphics::Graphics *gfx, graphics::Texture *source, int width, int height)
{
	ensureBuffers(chain, gfx, width, height);
	graphics::Texture *buffers[3] = {chain.buffers[0].get(), chain.buffers[1].get(), chain.buffers[2].get()};

	gfx->push(graphics::Graphics::STACK_ALL);
	bool pushed = true;
	try
	{
		gfx->setShader();
		gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
		gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_PREMULTIPLIED);
		gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
		gfx->setStencilMode();
		gfx->setWireframe(false);
		gfx->replaceTransform(Matrix4());
		clearTexture(gfx, buffers[0], chain.clearColor);
		drawToTarget(gfx, source, buffers[0], width, height);

		int current = 0;
		for (const EffectEntry &entry : chain.effects)
		{
			EffectImpl *effect = entry.impl;
			if (effect == nullptr || !effect->enabled)
				continue;

			if (effect->kind == EffectKind::Glow)
			{
				current = applyGlow(gfx, *effect, buffers, current, width, height);
				continue;
			}

			graphics::Shader *shader = nullptr;
			switch (effect->kind)
			{
				case EffectKind::Custom: shader = effect->customShader.get(); break;
				case EffectKind::ChromaSep: shader = effect->chromaShader.get(); break;
				case EffectKind::Scanlines: shader = effect->scanlinesShader.get(); break;
				case EffectKind::Phosphor: shader = effect->phosphorShader.get(); break;
				case EffectKind::FilmGrain: shader = effect->grainShader.get(); break;
				default: break;
			}

			int target = (current + 1) % chain.bufferCount;
			runSinglePass(gfx, *effect, shader, buffers[current], buffers[target], width, height);
			current = target;
		}

		graphics::Texture *output = buffers[current];
		gfx->pop();
		pushed = false;
		return output;
	}
	catch (...)
	{
		if (pushed)
			gfx->pop();
		throw;
	}
}

// ---- Lua wrappers ---------------------------------------------------------

int w_newEffect(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		int specIdx = 1;
		std::unique_ptr<EffectImpl> effect = newCustomEffect(L, specIdx);
		pushEffect(L, effect.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_newGlow(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto effect = newGlow(L, 1);
		pushEffect(L, effect.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_newChromaSep(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto effect = newChromaSep(L, 1);
		pushEffect(L, effect.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_newScanlines(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto effect = newScanlines(L, 1);
		pushEffect(L, effect.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_newPhosphor(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto effect = newPhosphor(L, 1);
		pushEffect(L, effect.release());
		resultCount = 1;
	});
	return resultCount;
}

int w_newFilmGrain(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto effect = newFilmGrain(L, 1);
		pushEffect(L, effect.release());
		resultCount = 1;
	});
	return resultCount;
}

int effectGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(EffectUser))
	{
		EffectUser *user = static_cast<EffectUser *>(memory);
		if (user->magic == EFFECT_MAGIC && user->impl != nullptr)
		{
			delete user->impl;
			user->impl = nullptr;
			user->magic = 0;
		}
	}
	return 0;
}

int w_Effect_index(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		EffectImpl *effect = checkEffect(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		const char *key = lua_tostring(L, 2);
		if (std::strcmp(key, "name") == 0)
		{
			lua_pushlstring(L, effect->name.data(), effect->name.size());
			resultCount = 1;
			return;
		}
		if (std::strcmp(key, "enabled") == 0)
		{
			lua_pushboolean(L, effect->enabled ? 1 : 0);
			resultCount = 1;
			return;
		}
		auto it = effect->paramMap.find(key);
		if (it == effect->paramMap.end())
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		pushParamValue(L, effect->params[it->second]);
		resultCount = 1;
	});
	return resultCount;
}

int w_Effect_newindex(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		EffectImpl *effect = checkEffect(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
			throw love::Exception("Effect field name must be a string");
		const char *key = lua_tostring(L, 2);
		if (std::strcmp(key, "name") == 0)
			throw love::Exception("Effect.name is read-only");
		if (std::strcmp(key, "enabled") == 0)
		{
			if (lua_type(L, 3) != LUA_TBOOLEAN)
				throw love::Exception("Effect.enabled must be a boolean");
			effect->enabled = lua_toboolean(L, 3) != 0;
			return;
		}
		auto it = effect->paramMap.find(key);
		if (it == effect->paramMap.end())
			throw love::Exception("Effect '%s' has no parameter '%s'", effect->name.c_str(), key);
		setParamValue(L, *effect, effect->params[it->second], 3);
	});
	return 0;
}

int w_newChain(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto chain = std::make_unique<ChainImpl>();
		chain->sampler.minFilter = graphics::SamplerState::FILTER_NEAREST;
		chain->sampler.magFilter = graphics::SamplerState::FILTER_NEAREST;
		chain->sampler.wrapU = graphics::SamplerState::WRAP_CLAMP;
		chain->sampler.wrapV = graphics::SamplerState::WRAP_CLAMP;

		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_istable(L, 1))
				throw love::Exception("lovex.post.newChain settings must be a table");
			int settingsIdx = lua_absindex(L, 1);

			static const char *allowed[] = {"effects", "filter", "format", "clear"};
			lua_pushnil(L);
			while (lua_next(L, settingsIdx) != 0)
			{
				if (lua_type(L, -2) != LUA_TSTRING)
				{
					lua_pop(L, 2);
					throw love::Exception("newChain settings keys must be strings");
				}
				size_t length = 0;
				const char *key = lua_tolstring(L, -2, &length);
				std::string name(key, length);
				bool known = false;
				for (const char *entry : allowed)
				{
					if (name == entry)
					{
						known = true;
						break;
					}
				}
				if (!known)
				{
					lua_pop(L, 2);
					throw love::Exception("unknown newChain field '%s'", name.c_str());
				}
				lua_pop(L, 1);
			}

			lua_getfield(L, settingsIdx, "filter");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					throw love::Exception("newChain filter must be 'linear' or 'nearest'");
				}
				const char *filterName = lua_tostring(L, -1);
				if (std::strcmp(filterName, "linear") == 0)
				{
					chain->sampler.minFilter = graphics::SamplerState::FILTER_LINEAR;
					chain->sampler.magFilter = graphics::SamplerState::FILTER_LINEAR;
				}
				else if (std::strcmp(filterName, "nearest") == 0)
				{
					chain->sampler.minFilter = graphics::SamplerState::FILTER_NEAREST;
					chain->sampler.magFilter = graphics::SamplerState::FILTER_NEAREST;
				}
				else
				{
					lua_pop(L, 1);
					throw love::Exception("newChain filter must be 'linear' or 'nearest'");
				}
			}
			lua_pop(L, 1);

			lua_getfield(L, settingsIdx, "format");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					throw love::Exception("newChain format must be a string");
				}
				const char *formatName = lua_tostring(L, -1);
				if (!love::getConstant(formatName, chain->format))
				{
					lua_pop(L, 1);
					throw love::Exception("unknown newChain format '%s'", formatName);
				}
			}
			lua_pop(L, 1);

			lua_getfield(L, settingsIdx, "clear");
			if (!lua_isnil(L, -1))
			{
				if (!lua_istable(L, -1))
				{
					lua_pop(L, 1);
					throw love::Exception("newChain clear must be a color table");
				}
				int clearIdx = lua_absindex(L, -1);
				size_t length = lua_rawlen(L, clearIdx);
				if (length < 3 || length > 4)
				{
					lua_pop(L, 1);
					throw love::Exception("newChain clear must have 3 or 4 components");
				}
				for (int i = 0; i < 4; i++)
				{
					if (i < (int) length)
					{
						lua_rawgeti(L, clearIdx, i + 1);
						if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
						{
							lua_pop(L, 2);
							throw love::Exception("newChain clear components must be finite numbers");
						}
						chain->clearColor[i] = (float) lua_tonumber(L, -1);
						lua_pop(L, 1);
					}
					else
						chain->clearColor[i] = 1.0f;
				}
			}
			lua_pop(L, 1);

			lua_getfield(L, settingsIdx, "effects");
			if (!lua_isnil(L, -1))
			{
				if (!lua_istable(L, -1))
				{
					lua_pop(L, 1);
					throw love::Exception("newChain effects must be a table");
				}
				int effectsIdx = lua_absindex(L, -1);
				size_t count = lua_rawlen(L, effectsIdx);

				lua_pushnil(L);
				while (lua_next(L, effectsIdx) != 0)
				{
					if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || lua_tointeger(L, -2) > (lua_Integer) count)
					{
						lua_pop(L, 3);
						throw love::Exception("newChain effects must be an array");
					}
					lua_pop(L, 1);
				}

				for (size_t i = 0; i < count; i++)
				{
					lua_rawgeti(L, effectsIdx, (int) i + 1);
					EffectImpl *impl = checkEffect(L, -1);
					std::unique_ptr<Reference> ref = retainReference(L, -1);
					lua_pop(L, 1);
					chain->effects.push_back(EffectEntry{impl, std::move(ref)});
				}
			}
			lua_pop(L, 1);
		}

		pushChain(L, chain.release());
		resultCount = 1;
	});
	return resultCount;
}

int chainGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(ChainUser))
	{
		ChainUser *user = static_cast<ChainUser *>(memory);
		if (user->magic == CHAIN_MAGIC && user->impl != nullptr)
		{
			delete user->impl;
			user->impl = nullptr;
			user->magic = 0;
		}
	}
	return 0;
}

int w_Chain_add(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		ChainImpl *chain = checkChain(L, 1);
		EffectImpl *impl = checkEffect(L, 2);
		std::unique_ptr<Reference> ref = retainReference(L, 2);
		chain->effects.push_back(EffectEntry{impl, std::move(ref)});
	});
	return 0;
}

int w_Chain_getEffect(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ChainImpl *chain = checkChain(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
			throw love::Exception("chain.getEffect name must be a string");
		const char *name = lua_tostring(L, 2);
		for (const EffectEntry &entry : chain->effects)
		{
			if (entry.impl != nullptr && entry.impl->name == name)
			{
				entry.ref->push(L);
				resultCount = 1;
				return;
			}
		}
		lua_pushnil(L);
		resultCount = 1;
	});
	return resultCount;
}

int w_Chain_apply(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ChainImpl *chain = checkChain(L, 1);
		graphics::Texture *source = luax_totype<graphics::Texture>(L, 2);
		if (source == nullptr)
			throw love::Exception("post chain.apply source must be a Texture");

		int width = source->getPixelWidth();
		int height = source->getPixelHeight();

		if (!lua_isnoneornil(L, 3))
		{
			if (!lua_istable(L, 3))
				throw love::Exception("post chain.apply options must be a table");
			int optionsIdx = lua_absindex(L, 3);

			static const char *allowed[] = {"width", "height"};
			lua_pushnil(L);
			while (lua_next(L, optionsIdx) != 0)
			{
				if (lua_type(L, -2) != LUA_TSTRING)
				{
					lua_pop(L, 2);
					throw love::Exception("post chain.apply options keys must be strings");
				}
				const char *key = lua_tostring(L, -2);
				bool known = false;
				for (const char *entry : allowed)
				{
					if (std::strcmp(key, entry) == 0)
					{
						known = true;
						break;
					}
				}
				if (!known)
				{
					lua_pop(L, 2);
					throw love::Exception("unknown chain.apply option '%s'", key);
				}
				lua_pop(L, 1);
			}

			lua_getfield(L, optionsIdx, "width");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) <= 0 || lua_tointeger(L, -1) > 0x7fffffff)
				{
					lua_pop(L, 1);
					throw love::Exception("chain.apply width must be a positive integer");
				}
				width = (int) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);

			lua_getfield(L, optionsIdx, "height");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) <= 0 || lua_tointeger(L, -1) > 0x7fffffff)
				{
					lua_pop(L, 1);
					throw love::Exception("chain.apply height must be a positive integer");
				}
				height = (int) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);
		}

		auto gfx = getGraphics("love.graphics must be created before applying a lovex.post chain");
		graphics::Texture *output = applyChainAndGetOutput(*chain, gfx, source, width, height);
		luax_pushtype(L, output);
		resultCount = 1;
	});
	return resultCount;
}

void initLovexPost(lua_State *L, int moduleIdx)
{
	moduleIdx = lua_absindex(L, moduleIdx);

	if (luaL_newmetatable(L, EFFECT_MT))
	{
		lua_pushcfunction(L, effectGc);
		lua_setfield(L, -2, "__gc");
		lua_pushcfunction(L, w_Effect_index);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, w_Effect_newindex);
		lua_setfield(L, -2, "__newindex");
	}
	lua_pop(L, 1);

	if (luaL_newmetatable(L, CHAIN_MT))
	{
		lua_pushcfunction(L, chainGc);
		lua_setfield(L, -2, "__gc");
		lua_newtable(L);
		lua_pushcfunction(L, w_Chain_apply);
		lua_setfield(L, -2, "apply");
		lua_pushcfunction(L, w_Chain_add);
		lua_setfield(L, -2, "add");
		lua_pushcfunction(L, w_Chain_getEffect);
		lua_setfield(L, -2, "getEffect");
		lua_setfield(L, -2, "__index");
	}
	lua_pop(L, 1);

	lua_pushcfunction(L, w_newChain);
	lua_setfield(L, moduleIdx, "newChain");
	lua_pushcfunction(L, w_newEffect);
	lua_setfield(L, moduleIdx, "newEffect");

	lua_newtable(L);
	lua_pushcfunction(L, w_newGlow);
	lua_setfield(L, -2, "glow");
	lua_pushcfunction(L, w_newChromaSep);
	lua_setfield(L, -2, "chromaSep");
	lua_pushcfunction(L, w_newScanlines);
	lua_setfield(L, -2, "scanlines");
	lua_pushcfunction(L, w_newPhosphor);
	lua_setfield(L, -2, "phosphor");
	lua_pushcfunction(L, w_newFilmGrain);
	lua_setfield(L, -2, "filmGrain");
	lua_setfield(L, moduleIdx, "effects");
}

} // namespace

extern "C" int luaopen_lovex_post(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	initLovexPost(L, moduleIndex);

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "post");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
