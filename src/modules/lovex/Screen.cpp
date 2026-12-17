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

#include "Screen.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "common/Reference.h"
#include "common/pixelformat.h"
#include "graphics/Graphics.h"
#include "graphics/Texture.h"
#include "graphics/renderstate.h"
#include "math/Transform.h"
#include "Debug.h"

// STD
#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr const char *MANAGER_MT = "lovex.render.ScreenManager";
constexpr uint32_t MANAGER_MAGIC = 0x53435200u;

const char *const SCREEN_HOOKS[] = {"enter", "exit", "suspend", "resume", "update", "draw"};

struct CanvasConfig
{
	int width = 0;
	int height = 0;
	PixelFormat format = PIXELFORMAT_NORMAL;
	int msaa = 0;
	graphics::SamplerState sampler;
};

struct ManagerImpl;
struct ManagerUser
{
	ManagerImpl *impl = nullptr;
	uint32_t magic = MANAGER_MAGIC;
};

struct DeferredHook
{
	std::unique_ptr<Reference> screen;
	const char *hook = nullptr;
};

struct Placement
{
	double x = 0.0;
	double y = 0.0;
	double scale = 1.0;
	double width = 0.0;
	double height = 0.0;
};

struct ManagerImpl
{
	CanvasConfig canvasConfig;
	StrongRef<graphics::Texture> canvas; // main composite
	uint64_t graphicsGeneration = 0;
	float clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};

	bool fitInteger = false;
	bool placementValid = false;
	int placementWindowW = 0;
	int placementWindowH = 0;
	double placementCanvasW = 0.0;
	double placementCanvasH = 0.0;
	Placement cachedPlacement;
	std::unique_ptr<Reference> fitFn;
	std::unique_ptr<Reference> presentFn;

	std::vector<std::unique_ptr<Reference>> screens; // bottom to top
	std::vector<std::unique_ptr<Reference>> fromScreens;
	std::vector<DeferredHook> deferred;
	std::unique_ptr<Reference> transition;
	double duration = 0.0;
	double elapsed = 0.0;
	std::string operation;
	bool active = false;
	bool inTransitionDraw = false;
	bool busy = false;

	StrongRef<graphics::Texture> fromCanvas;
	StrongRef<graphics::Texture> toCanvas;
	bool fromRendered = false;
	bool toRendered = false;
};

struct BusyGuard
{
	ManagerImpl *impl;
	bool previous;
	explicit BusyGuard(ManagerImpl *impl) : impl(impl), previous(impl->busy) { impl->busy = true; }
	~BusyGuard() { impl->busy = previous; }
};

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

ManagerImpl *checkManager(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(ManagerUser))
		throw love::Exception("bad argument #%d (lovex.render.ScreenManager expected)", idx);
	ManagerUser *user = static_cast<ManagerUser *>(memory);
	if (user->magic != MANAGER_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.render.ScreenManager");
	return user->impl;
}

ManagerImpl *checkManagerUpvalue(lua_State *L)
{
	int idx = lua_upvalueindex(1);
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(ManagerUser))
		throw love::Exception("invalid lovex.render.ScreenManager in transition context");
	ManagerUser *user = static_cast<ManagerUser *>(memory);
	if (user->magic != MANAGER_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.render.ScreenManager in transition context");
	return user->impl;
}

std::unique_ptr<Reference> retainValue(lua_State *L, int idx)
{
	lua_pushvalue(L, idx);
	return std::make_unique<Reference>(L);
}

std::unique_ptr<Reference> cloneReference(lua_State *L, Reference *reference)
{
	reference->push(L);
	return std::make_unique<Reference>(L);
}

void pushReferenceArray(lua_State *L, const std::vector<std::unique_ptr<Reference>> &references)
{
	lua_createtable(L, (int) references.size(), 0);
	int table = lua_gettop(L);
	for (size_t i = 0; i < references.size(); i++)
	{
		references[i]->push(L);
		lua_rawseti(L, table, (int) i + 1);
	}
}

graphics::Texture *createCanvasTexture(const CanvasConfig &config)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before a lovex.render.ScreenManager");

	graphics::Texture::Settings settings;
	settings.width = config.width;
	settings.height = config.height;
	settings.renderTarget = true;
	settings.format = config.format;
	settings.msaa = config.msaa;
	settings.dpiScale = 1.0f;

	graphics::Texture *texture = gfx->newTexture(settings);
	if (texture == nullptr)
		throw love::Exception("Could not create canvas for a lovex.render.ScreenManager");
	texture->setSamplerState(config.sampler);
	return texture; // refcount 1 ownership passes to caller's StrongRef(..., NORETAIN)
}

void clearTarget(graphics::Graphics *gfx, graphics::Texture *target, const float color[4])
{
	gfx->setRenderTarget(graphics::Graphics::RenderTarget(target), 0);
	gfx->setScissor();
	gfx->clear(graphics::OptionalColorD(ColorD(color[0], color[1], color[2], color[3])),
		love::OptionalInt(), love::OptionalDouble());
}

void readColor(lua_State *L, int idx, float out[4])
{
	if (!lua_istable(L, idx))
		throw love::Exception("clear must be a color table");
	idx = lua_absindex(L, idx);

	int base = lua_gettop(L);
	lua_rawgeti(L, idx, 1);
	bool positional = !lua_isnil(L, -1);
	lua_settop(L, base);

	auto readNumber = [&](int stackIdx, const char *label) -> float {
		if (lua_type(L, stackIdx) != LUA_TNUMBER)
			throw love::Exception("clear %s must be a finite number", label);
		double v = lua_tonumber(L, stackIdx);
		if (!std::isfinite(v))
			throw love::Exception("clear %s must be a finite number", label);
		return (float) v;
	};

	if (positional)
	{
		for (int i = 1; i <= 3; i++)
		{
			lua_rawgeti(L, idx, i);
			out[i - 1] = readNumber(lua_gettop(L), i == 1 ? "red" : (i == 2 ? "green" : "blue"));
			lua_pop(L, 1);
		}
		lua_rawgeti(L, idx, 4);
		if (lua_isnil(L, -1))
			out[3] = 1.0f;
		else
			out[3] = readNumber(lua_gettop(L), "alpha");
		lua_pop(L, 1);
		return;
	}

	const char *names[4] = {"r", "g", "b", "a"};
	for (int i = 0; i < 4; i++)
	{
		lua_getfield(L, idx, names[i]);
		if (i < 3)
		{
			if (lua_isnil(L, -1))
			{
				lua_pop(L, 1);
				throw love::Exception("clear.%s must be a finite number", names[i]);
			}
			out[i] = readNumber(lua_gettop(L), names[i]);
		}
		else if (lua_isnil(L, -1))
			out[i] = 1.0f;
		else
			out[i] = readNumber(lua_gettop(L), names[i]);
		lua_pop(L, 1);
	}
}

CanvasConfig parseCanvasConfig(lua_State *L, int idx)
{
	if (!lua_istable(L, idx))
		throw love::Exception("lovex.render.newScreenManager canvas must be a table");
	idx = lua_absindex(L, idx);

	static const char *allowed[] = {"width", "height", "format", "msaa", "filter", "wrap"};
	lua_pushnil(L);
	while (lua_next(L, idx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("canvas keys must be strings");
		}
		size_t length = 0;
		const char *keyText = lua_tolstring(L, -2, &length);
		std::string key(keyText, length);
		bool known = false;
		for (const char *entry : allowed)
		{
			if (key == entry)
			{
				known = true;
				break;
			}
		}
		if (!known)
		{
			lua_pop(L, 2);
			throw love::Exception("unknown canvas field '%s'", key.c_str());
		}
		lua_pop(L, 1);
	}

	CanvasConfig config;
	config.sampler = graphics::SamplerState();

	bool haveWidth = false;
	bool haveHeight = false;

	lua_getfield(L, idx, "width");
	if (!lua_isnil(L, -1))
	{
		if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) <= 0 || lua_tointeger(L, -1) > 0x7fffffff)
		{
			lua_pop(L, 1);
			throw love::Exception("canvas.width must be a positive integer");
		}
		config.width = (int) lua_tointeger(L, -1);
		haveWidth = true;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "height");
	if (!lua_isnil(L, -1))
	{
		if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) <= 0 || lua_tointeger(L, -1) > 0x7fffffff)
		{
			lua_pop(L, 1);
			throw love::Exception("canvas.height must be a positive integer");
		}
		config.height = (int) lua_tointeger(L, -1);
		haveHeight = true;
	}
	lua_pop(L, 1);

	if (!haveWidth || !haveHeight)
		throw love::Exception("canvas.width and canvas.height are required");

	lua_getfield(L, idx, "format");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("canvas.format must be a string");
		}
		const char *name = lua_tostring(L, -1);
		if (!love::getConstant(name, config.format))
		{
			lua_pop(L, 1);
			throw love::Exception("unknown canvas format '%s'", name);
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "msaa");
	if (!lua_isnil(L, -1))
	{
		if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 0 || lua_tointeger(L, -1) > 64)
		{
			lua_pop(L, 1);
			throw love::Exception("canvas.msaa must be a nonnegative integer");
		}
		config.msaa = (int) lua_tointeger(L, -1);
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "filter");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("canvas.filter must be 'linear' or 'nearest'");
		}
		const char *name = lua_tostring(L, -1);
		graphics::SamplerState::FilterMode filter;
		if (!graphics::SamplerState::getConstant(name, filter))
		{
			lua_pop(L, 1);
			throw love::Exception("unknown canvas filter '%s'", name);
		}
		config.sampler.minFilter = filter;
		config.sampler.magFilter = filter;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "wrap");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("canvas.wrap must be a string");
		}
		const char *name = lua_tostring(L, -1);
		graphics::SamplerState::WrapMode wrap;
		if (!graphics::SamplerState::getConstant(name, wrap))
		{
			lua_pop(L, 1);
			throw love::Exception("unknown canvas wrap '%s'", name);
		}
		config.sampler.wrapU = wrap;
		config.sampler.wrapV = wrap;
		config.sampler.wrapW = wrap;
	}
	lua_pop(L, 1);

	return config;
}

void validateScreen(lua_State *L, int idx)
{
	if (!lua_istable(L, idx))
		throw love::Exception("screen must be a table");
	idx = lua_absindex(L, idx);
	for (const char *hook : SCREEN_HOOKS)
	{
		lua_getfield(L, idx, hook);
		if (!lua_isnil(L, -1) && !lua_isfunction(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("screen.%s must be a function", hook);
		}
		lua_pop(L, 1);
	}
}

bool callScreenHook(lua_State *L, Reference *screen, const char *hook)
{
	int base = lua_gettop(L);
	screen->push(L);
	int screenIdx = base + 1;
	lua_getfield(L, screenIdx, hook);
	if (lua_isnil(L, -1))
	{
		lua_settop(L, base);
		return false;
	}
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("screen.%s must be a function", hook);
	}
	lua_pushvalue(L, screenIdx);
	int status = lua_pcall(L, 1, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
	return true;
}

bool callScreenUpdate(lua_State *L, Reference *screen, double dt)
{
	int base = lua_gettop(L);
	screen->push(L);
	int screenIdx = base + 1;
	lua_getfield(L, screenIdx, "update");
	if (lua_isnil(L, -1))
	{
		lua_settop(L, base);
		return false;
	}
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("screen.update must be a function");
	}
	lua_pushvalue(L, screenIdx);
	lua_pushnumber(L, dt);
	int status = lua_pcall(L, 2, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
	return true;
}

void validateTransition(lua_State *L, int idx, double &duration)
{
	if (!lua_istable(L, idx))
		throw love::Exception("transition must be a table");
	idx = lua_absindex(L, idx);

	lua_getfield(L, idx, "duration");
	if (lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 1);
		throw love::Exception("transition.duration must be a positive finite number");
	}
	duration = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(duration) || !(duration > 0.0))
		throw love::Exception("transition.duration must be a positive finite number");

	lua_getfield(L, idx, "draw");
	if (!lua_isfunction(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("transition.draw must be a function");
	}
	lua_pop(L, 1);

	for (const char *hook : {"start", "update", "finish"})
	{
		lua_getfield(L, idx, hook);
		if (!lua_isnil(L, -1) && !lua_isfunction(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("transition.%s must be a function", hook);
		}
		lua_pop(L, 1);
	}
}

void validateOptions(lua_State *L, int idx, bool &hasTransition, double &duration)
{
	hasTransition = false;
	duration = 0.0;
	if (lua_isnoneornil(L, idx))
		return;
	if (!lua_istable(L, idx))
		throw love::Exception("screen options must be a table");
	idx = lua_absindex(L, idx);

	lua_pushnil(L);
	while (lua_next(L, idx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("screen option keys must be strings");
		}
		size_t keyLength = 0;
		const char *keyText = lua_tolstring(L, -2, &keyLength);
		std::string key(keyText, keyLength);
		if (key != "transition")
		{
			lua_pop(L, 2);
			throw love::Exception("unknown screen option '%s'", key.c_str());
		}
		if (!lua_isnil(L, -1))
		{
			validateTransition(L, lua_gettop(L), duration);
			hasTransition = true;
		}
		lua_pop(L, 1);
	}
}

std::unique_ptr<Reference> retainTransitionOption(lua_State *L, int optionsIdx)
{
	optionsIdx = lua_absindex(L, optionsIdx);
	lua_getfield(L, optionsIdx, "transition");
	return std::make_unique<Reference>(L);
}

void ensureManagerGraphics(ManagerImpl *impl, graphics::Graphics *gfx)
{
	uint64_t generation = graphics::Graphics::getInstanceGeneration();
	if (impl->graphicsGeneration == generation && impl->canvas)
		return;
	impl->canvas.set(createCanvasTexture(impl->canvasConfig), Acquire::NORETAIN);
	impl->fromCanvas.set(nullptr);
	impl->toCanvas.set(nullptr);
	impl->fromRendered = false;
	impl->toRendered = false;
	impl->graphicsGeneration = generation;
}

void ensureTransitionCanvases(ManagerImpl *impl)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before a screen transition");
	ensureManagerGraphics(impl, gfx);
	if (!impl->fromCanvas)
		impl->fromCanvas.set(createCanvasTexture(impl->canvasConfig), Acquire::NORETAIN);
	if (!impl->toCanvas)
		impl->toCanvas.set(createCanvasTexture(impl->canvasConfig), Acquire::NORETAIN);
}

void pushPlacementTable(lua_State *L, const Placement &placement)
{
	lua_createtable(L, 0, 5);
	lua_pushnumber(L, placement.x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, placement.y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, placement.scale);
	lua_setfield(L, -2, "scale");
	lua_pushnumber(L, placement.width);
	lua_setfield(L, -2, "width");
	lua_pushnumber(L, placement.height);
	lua_setfield(L, -2, "height");
}

void computePlacement(lua_State *L, ManagerImpl *impl, Placement &out)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before presenting a screen");

	double canvasW = (double) impl->canvasConfig.width;
	double canvasH = (double) impl->canvasConfig.height;
	double windowW = (double) gfx->getWidth();
	double windowH = (double) gfx->getHeight();

	double x = 0.0, y = 0.0, scale = 1.0;

	if (impl->placementValid && impl->placementWindowW == gfx->getWidth() &&
		impl->placementWindowH == gfx->getHeight() &&
		impl->placementCanvasW == canvasW && impl->placementCanvasH == canvasH)
	{
		out = impl->cachedPlacement;
		return;
	}

	if (windowW <= 0.0 || windowH <= 0.0)
	{
		x = 0.0;
		y = 0.0;
		scale = 1.0;
	}
	else if (impl->fitFn)
	{
		int base = lua_gettop(L);
		impl->fitFn->push(L);
		lua_pushnumber(L, canvasW);
		lua_pushnumber(L, canvasH);
		lua_pushnumber(L, windowW);
		lua_pushnumber(L, windowH);
		int status = lua_pcall(L, 4, 1, 0);
		if (status != LUA_OK)
		{
			std::string message = luaErrorString(L, -1);
			lua_settop(L, base);
			throw love::Exception("%s", message.c_str());
		}
		if (!lua_istable(L, -1))
		{
			lua_settop(L, base);
			throw love::Exception("fit function must return a placement table");
		}
		int resultIdx = lua_gettop(L);
		auto readNumber = [&](const char *field) -> double {
			lua_getfield(L, resultIdx, field);
			if (lua_type(L, -1) != LUA_TNUMBER)
			{
				lua_pop(L, 1);
				throw love::Exception("fit function placement.%s must be a finite number", field);
			}
			double value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(value))
				throw love::Exception("fit function placement.%s must be a finite number", field);
			return value;
		};
		try
		{
			x = readNumber("x");
			y = readNumber("y");
			scale = readNumber("scale");
		}
		catch (...)
		{
			lua_settop(L, base);
			throw;
		}
		lua_settop(L, base);
		if (!(scale > 0.0))
			throw love::Exception("fit function placement.scale must be positive");
	}
	else
	{
		scale = std::min(windowW / canvasW, windowH / canvasH);
		if (impl->fitInteger)
		{
			scale = std::floor(scale);
			if (scale < 1.0)
				scale = 1.0;
		}
		x = (windowW - canvasW * scale) / 2.0;
		y = (windowH - canvasH * scale) / 2.0;
	}

	out.x = x;
	out.y = y;
	out.scale = scale;
	out.width = canvasW * scale;
	out.height = canvasH * scale;
	impl->cachedPlacement = out;
	impl->placementWindowW = gfx->getWidth();
	impl->placementWindowH = gfx->getHeight();
	impl->placementCanvasW = canvasW;
	impl->placementCanvasH = canvasH;
	impl->placementValid = true;
}

void presentMain(lua_State *L, ManagerImpl *impl, int managerSelfIdx, Placement &placementOut)
{
	computePlacement(L, impl, placementOut);

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before presenting a screen");

	gfx->push(graphics::Graphics::STACK_ALL);
	bool pushed = true;
	try
	{
		gfx->setRenderTarget();
		gfx->setScissor();
		gfx->replaceTransform(Matrix4());
		gfx->setShader();
		gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
		gfx->setStencilMode();
		gfx->setWireframe(false);
		gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_PREMULTIPLIED);
		gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
		gfx->clear(graphics::OptionalColorD(ColorD(impl->clearColor[0], impl->clearColor[1], impl->clearColor[2], impl->clearColor[3])),
			love::OptionalInt(), love::OptionalDouble());

		if (impl->presentFn)
		{
			int base = lua_gettop(L);
			impl->presentFn->push(L);
			luax_pushtype(L, impl->canvas.get());
			pushPlacementTable(L, placementOut);
			lua_pushvalue(L, managerSelfIdx);
			int status = lua_pcall(L, 3, 0, 0);
			if (status != LUA_OK)
			{
				std::string message = luaErrorString(L, -1);
				lua_settop(L, base);
				throw love::Exception("%s", message.c_str());
			}
			lua_settop(L, base);
		}
		else
		{
			Matrix4 transform((float) placementOut.x, (float) placementOut.y, 0.0f,
				(float) placementOut.scale, (float) placementOut.scale, 0.0f, 0.0f, 0.0f, 0.0f);
			gfx->draw(static_cast<graphics::Drawable *>(impl->canvas.get()), transform);
		}

		gfx->pop();
		pushed = false;
	}
	catch (...)
	{
		if (pushed)
			gfx->pop();
		throw;
	}
}

void clearRootWindow(lua_State *L, ManagerImpl *impl)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		return;
	gfx->push(graphics::Graphics::STACK_ALL);
	try
	{
		gfx->setRenderTarget();
		gfx->setScissor();
		gfx->clear(graphics::OptionalColorD(ColorD(impl->clearColor[0], impl->clearColor[1], impl->clearColor[2], impl->clearColor[3])),
			love::OptionalInt(), love::OptionalDouble());
		gfx->pop();
	}
	catch (...)
	{
		gfx->pop();
		throw;
	}
}

void renderScreenToCanvas(lua_State *L, ManagerImpl *impl, Reference *screen, graphics::Texture *target);

void pushContext(lua_State *L, ManagerImpl *impl, int managerSelfIdx,
	const std::vector<std::unique_ptr<Reference>> &from, bool interrupted)
{
	double progress = impl->duration > 0.0 ? impl->elapsed / impl->duration : 0.0;
	if (progress < 0.0)
		progress = 0.0;
	else if (progress > 1.0)
		progress = 1.0;

	lua_createtable(L, 0, 10);
	int context = lua_gettop(L);

	lua_pushlstring(L, impl->operation.data(), impl->operation.size());
	lua_setfield(L, context, "operation");
	lua_pushnumber(L, progress);
	lua_setfield(L, context, "progress");
	lua_pushnumber(L, impl->elapsed);
	lua_setfield(L, context, "elapsed");
	lua_pushnumber(L, impl->duration);
	lua_setfield(L, context, "duration");
	lua_pushboolean(L, interrupted ? 1 : 0);
	lua_setfield(L, context, "interrupted");
	lua_pushnumber(L, impl->canvasConfig.width);
	lua_setfield(L, context, "width");
	lua_pushnumber(L, impl->canvasConfig.height);
	lua_setfield(L, context, "height");

	pushReferenceArray(L, from);
	lua_setfield(L, context, "from");
	pushReferenceArray(L, impl->screens);
	lua_setfield(L, context, "to");

	lua_pushvalue(L, managerSelfIdx);
	lua_pushcclosure(L, [](lua_State *L) -> int {
		int resultCount = 0;
		luax_catchexcept(L, [&]() {
			ManagerImpl *impl = checkManagerUpvalue(L);
			if (!impl->active || !impl->inTransitionDraw)
				throw love::Exception("ctx:drawFrom() is only available during Transition:draw");
			if (impl->fromScreens.empty())
			{
				lua_pushnil(L);
				resultCount = 1;
				return;
			}
			ensureTransitionCanvases(impl);
			if (!impl->fromRendered)
			{
				renderScreenToCanvas(L, impl, impl->fromScreens.back().get(), impl->fromCanvas.get());
				impl->fromRendered = true;
			}
			luax_pushtype(L, impl->fromCanvas.get());
			resultCount = 1;
		});
		return resultCount;
	}, 1);
	lua_setfield(L, context, "drawFrom");

	lua_pushvalue(L, managerSelfIdx);
	lua_pushcclosure(L, [](lua_State *L) -> int {
		int resultCount = 0;
		luax_catchexcept(L, [&]() {
			ManagerImpl *impl = checkManagerUpvalue(L);
			if (!impl->active || !impl->inTransitionDraw)
				throw love::Exception("ctx:drawTo() is only available during Transition:draw");
			if (impl->screens.empty())
			{
				lua_pushnil(L);
				resultCount = 1;
				return;
			}
			ensureTransitionCanvases(impl);
			if (!impl->toRendered)
			{
				renderScreenToCanvas(L, impl, impl->screens.back().get(), impl->toCanvas.get());
				impl->toRendered = true;
			}
			luax_pushtype(L, impl->toCanvas.get());
			resultCount = 1;
		});
		return resultCount;
	}, 1);
	lua_setfield(L, context, "drawTo");
}

void callScreenDraw(lua_State *L, Reference *screen, graphics::Texture *canvas)
{
	int base = lua_gettop(L);
	screen->push(L);
	int screenIdx = base + 1;
	lua_getfield(L, screenIdx, "draw");
	if (lua_isnil(L, -1))
	{
		lua_settop(L, base);
		return;
	}
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("screen.draw must be a function");
	}
	lua_pushvalue(L, screenIdx);
	luax_pushtype(L, canvas);
	int status = lua_pcall(L, 2, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
}

void renderScreenToCanvas(lua_State *L, ManagerImpl *impl, Reference *screen, graphics::Texture *target)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before rendering a screen");

	int base = lua_gettop(L);
	gfx->push(graphics::Graphics::STACK_ALL);
	bool pushed = true;
	try
	{
		gfx->setRenderTarget(graphics::Graphics::RenderTarget(target), 0);
		gfx->setScissor();
		gfx->setShader();
		gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
		gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_MULTIPLY);
		gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
		gfx->setStencilMode();
		gfx->setWireframe(false);
		gfx->clear(graphics::OptionalColorD(ColorD(impl->clearColor[0], impl->clearColor[1], impl->clearColor[2], impl->clearColor[3])),
			love::OptionalInt(), love::OptionalDouble());
		gfx->replaceTransform(Matrix4());

		callScreenDraw(L, screen, target);
		lua_settop(L, base);
		gfx->pop();
		pushed = false;
	}
	catch (...)
	{
		lua_settop(L, base);
		if (pushed)
			gfx->pop();
		throw;
	}
}

template <typename PushArgs>
void callTransitionHook(lua_State *L, ManagerImpl *impl, const char *hook, bool optional, PushArgs &&pushArgs)
{
	int base = lua_gettop(L);
	impl->transition->push(L);
	int transitionIdx = base + 1;
	lua_getfield(L, transitionIdx, hook);
	if (lua_isnil(L, -1))
	{
		lua_settop(L, base);
		if (optional)
			return;
		throw love::Exception("transition.%s must be a function", hook);
	}
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("transition.%s must be a function", hook);
	}

	lua_pushvalue(L, transitionIdx);
	int nargs = 1;
	pushArgs(L, nargs);

	int status = lua_pcall(L, nargs, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
}

void runDeferredBestEffort(lua_State *L, ManagerImpl *impl, std::vector<DeferredHook> &deferred)
{
	BusyGuard guard(impl);
	for (auto &item : deferred)
	{
		try
		{
			callScreenHook(L, item.screen.get(), item.hook);
		}
		catch (const std::exception &e)
		{
			debugLog(DebugLogLevel::Warn, std::string("screen hook failed during deferred cleanup: ") + e.what());
		}
		catch (...)
		{
			debugLog(DebugLogLevel::Warn, "screen hook failed during deferred cleanup");
		}
	}
}

void finishTransition(lua_State *L, ManagerImpl *impl, bool interrupted)
{
	if (!impl->active)
		return;

	auto from = std::move(impl->fromScreens);
	auto deferred = std::move(impl->deferred);
	double duration = impl->duration;

	if (!interrupted)
		impl->elapsed = duration;
	impl->active = false;
	impl->inTransitionDraw = false;

	std::exception_ptr firstError;
	bool previousBusy = impl->busy;
	impl->busy = true;

	try
	{
		callTransitionHook(L, impl, "finish", true, [&](lua_State *L, int &nargs) {
			pushContext(L, impl, 1, from, interrupted);
			nargs++;
		});
	}
	catch (...)
	{
		firstError = std::current_exception();
	}

	for (auto &item : deferred)
	{
		try
		{
			callScreenHook(L, item.screen.get(), item.hook);
		}
		catch (...)
		{
			if (!firstError)
				firstError = std::current_exception();
		}
	}

	impl->busy = previousBusy;
	impl->elapsed = 0.0;
	impl->duration = 0.0;
	impl->operation.clear();
	impl->fromScreens.clear();
	impl->deferred.clear();
	impl->transition.reset();
	impl->fromCanvas.set(nullptr);
	impl->toCanvas.set(nullptr);
	impl->fromRendered = false;
	impl->toRendered = false;

	if (firstError)
		std::rethrow_exception(firstError);
}

std::vector<std::unique_ptr<Reference>> snapshotScreens(lua_State *L, ManagerImpl *impl)
{
	std::vector<std::unique_ptr<Reference>> result;
	result.reserve(impl->screens.size());
	for (auto &reference : impl->screens)
		result.push_back(cloneReference(L, reference.get()));
	return result;
}

void pushTransition(lua_State *L, ManagerImpl *impl, const std::string &operation, double duration,
	std::vector<std::unique_ptr<Reference>> from, std::vector<DeferredHook> deferred,
	std::unique_ptr<Reference> transition)
{
	ensureTransitionCanvases(impl);
	impl->fromScreens = std::move(from);
	impl->deferred = std::move(deferred);
	impl->transition = std::move(transition);
	impl->operation = operation;
	impl->duration = duration;
	impl->elapsed = 0.0;
	impl->active = true;
	impl->inTransitionDraw = false;
	impl->fromRendered = false;
	impl->toRendered = false;

	try
	{
		BusyGuard guard(impl);
		callTransitionHook(L, impl, "start", true, [&](lua_State *L, int &nargs) {
			pushContext(L, impl, 1, impl->fromScreens, false);
			nargs++;
		});
	}
	catch (...)
	{
		auto oldDeferred = std::move(impl->deferred);
		impl->deferred.clear();
		impl->fromScreens.clear();
		impl->transition.reset();
		impl->active = false;
		impl->duration = 0.0;
		impl->elapsed = 0.0;
		impl->operation.clear();
		impl->fromCanvas.set(nullptr);
		impl->toCanvas.set(nullptr);
		runDeferredBestEffort(L, impl, oldDeferred);
		throw;
	}
}

// --- navigation -------------------------------------------------------------------------

void immediatePush(lua_State *L, ManagerImpl *impl, std::unique_ptr<Reference> screen)
{
	BusyGuard guard(impl);
	bool hadBelow = !impl->screens.empty();
	if (hadBelow)
		callScreenHook(L, impl->screens.back().get(), "suspend");
	impl->screens.push_back(std::move(screen));
	try
	{
		callScreenHook(L, impl->screens.back().get(), "enter");
	}
	catch (...)
	{
		impl->screens.pop_back();
		if (hadBelow)
		{
			try { callScreenHook(L, impl->screens.back().get(), "resume"); }
			catch (...) { debugLog(DebugLogLevel::Warn, "screen resume failed while rolling back push"); }
		}
		throw;
	}
}

std::unique_ptr<Reference> immediatePop(lua_State *L, ManagerImpl *impl)
{
	BusyGuard guard(impl);
	callScreenHook(L, impl->screens.back().get(), "exit");
	std::unique_ptr<Reference> removed = std::move(impl->screens.back());
	impl->screens.pop_back();
	if (!impl->screens.empty())
	{
		try
		{
			callScreenHook(L, impl->screens.back().get(), "resume");
		}
		catch (...)
		{
			impl->screens.push_back(std::move(removed));
			try { callScreenHook(L, impl->screens.back().get(), "suspend"); }
			catch (...) { debugLog(DebugLogLevel::Warn, "screen suspend failed while rolling back pop"); }
			throw;
		}
	}
	return removed;
}

void immediateReplace(lua_State *L, ManagerImpl *impl, std::unique_ptr<Reference> screen)
{
	BusyGuard guard(impl);
	std::unique_ptr<Reference> old;
	if (!impl->screens.empty())
	{
		callScreenHook(L, impl->screens.back().get(), "exit");
		old = std::move(impl->screens.back());
		impl->screens.back() = std::move(screen);
	}
	else
		impl->screens.push_back(std::move(screen));
	try
	{
		callScreenHook(L, impl->screens.back().get(), "enter");
	}
	catch (...)
	{
		impl->screens.back() = std::move(old);
		if (impl->screens.back())
		{
			try { callScreenHook(L, impl->screens.back().get(), "enter"); }
			catch (...) { debugLog(DebugLogLevel::Warn, "screen enter failed while rolling back replace"); }
		}
		else
			impl->screens.pop_back();
		throw;
	}
}

void immediateSwitch(lua_State *L, ManagerImpl *impl, std::unique_ptr<Reference> screen)
{
	BusyGuard guard(impl);
	std::vector<std::unique_ptr<Reference>> old;
	while (!impl->screens.empty())
	{
		callScreenHook(L, impl->screens.back().get(), "exit");
		old.insert(old.begin(), std::move(impl->screens.back()));
		impl->screens.pop_back();
	}
	impl->screens.push_back(std::move(screen));
	try
	{
		callScreenHook(L, impl->screens.back().get(), "enter");
	}
	catch (...)
	{
		impl->screens = std::move(old);
		for (auto it = impl->screens.rbegin(); it != impl->screens.rend(); ++it)
		{
			try { callScreenHook(L, it->get(), "enter"); }
			catch (...) { debugLog(DebugLogLevel::Warn, "screen enter failed while rolling back switch"); }
		}
		throw;
	}
}

void transitionPush(lua_State *L, ManagerImpl *impl, std::unique_ptr<Reference> screen,
	std::unique_ptr<Reference> transition, double duration)
{
	auto from = snapshotScreens(L, impl);
	std::vector<DeferredHook> deferred;
	if (!impl->screens.empty())
		deferred.push_back({cloneReference(L, impl->screens.back().get()), "suspend"});
	impl->screens.push_back(std::move(screen));
	try
	{
		BusyGuard guard(impl);
		callScreenHook(L, impl->screens.back().get(), "enter");
	}
	catch (...)
	{
		runDeferredBestEffort(L, impl, deferred);
		throw;
	}
	pushTransition(L, impl, "push", duration, std::move(from), std::move(deferred), std::move(transition));
}

std::unique_ptr<Reference> transitionPop(lua_State *L, ManagerImpl *impl,
	std::unique_ptr<Reference> transition, double duration)
{
	auto from = snapshotScreens(L, impl);
	auto removed = std::move(impl->screens.back());
	impl->screens.pop_back();
	std::unique_ptr<Reference> result = cloneReference(L, removed.get());
	std::vector<DeferredHook> deferred;
	deferred.push_back({std::move(removed), "exit"});
	try
	{
		BusyGuard guard(impl);
		if (!impl->screens.empty())
			callScreenHook(L, impl->screens.back().get(), "resume");
	}
	catch (...)
	{
		runDeferredBestEffort(L, impl, deferred);
		throw;
	}
	pushTransition(L, impl, "pop", duration, std::move(from), std::move(deferred), std::move(transition));
	return result;
}

void transitionReplace(lua_State *L, ManagerImpl *impl, std::unique_ptr<Reference> screen,
	std::unique_ptr<Reference> transition, double duration)
{
	auto from = snapshotScreens(L, impl);
	std::vector<DeferredHook> deferred;
	if (!impl->screens.empty())
	{
		deferred.push_back({std::move(impl->screens.back()), "exit"});
		impl->screens.back() = std::move(screen);
	}
	else
		impl->screens.push_back(std::move(screen));

	try
	{
		BusyGuard guard(impl);
		callScreenHook(L, impl->screens.back().get(), "enter");
	}
	catch (...)
	{
		runDeferredBestEffort(L, impl, deferred);
		throw;
	}
	pushTransition(L, impl, "replace", duration, std::move(from), std::move(deferred), std::move(transition));
}

void transitionSwitch(lua_State *L, ManagerImpl *impl, std::unique_ptr<Reference> screen,
	std::unique_ptr<Reference> transition, double duration)
{
	auto from = snapshotScreens(L, impl);
	std::vector<DeferredHook> deferred;
	for (auto it = impl->screens.rbegin(); it != impl->screens.rend(); ++it)
		deferred.push_back({std::move(*it), "exit"});
	impl->screens.clear();
	impl->screens.push_back(std::move(screen));

	try
	{
		BusyGuard guard(impl);
		callScreenHook(L, impl->screens.back().get(), "enter");
	}
	catch (...)
	{
		runDeferredBestEffort(L, impl, deferred);
		throw;
	}
	pushTransition(L, impl, "switch", duration, std::move(from), std::move(deferred), std::move(transition));
}

// --- userdata methods -------------------------------------------------------------------

int managerGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(ManagerUser))
	{
		ManagerUser *user = static_cast<ManagerUser *>(memory);
		if (user->magic == MANAGER_MAGIC)
		{
			delete user->impl;
			user->impl = nullptr;
			user->magic = 0;
		}
	}
	return 0;
}

int w_push(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (impl->busy)
			throw love::Exception("cannot change screens during a screen lifecycle hook");
		validateScreen(L, 2);

		bool hasTransition = false;
		double duration = 0.0;
		validateOptions(L, 3, hasTransition, duration);
		if (impl->active)
			finishTransition(L, impl, true);

		auto screen = retainValue(L, 2);
		if (hasTransition)
			transitionPush(L, impl, std::move(screen), retainTransitionOption(L, 3), duration);
		else
			immediatePush(L, impl, std::move(screen));

		lua_pushvalue(L, 2);
		resultCount = 1;
	});
	return resultCount;
}

int w_pop(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (impl->busy)
			throw love::Exception("cannot change screens during a screen lifecycle hook");

		bool hasTransition = false;
		double duration = 0.0;
		validateOptions(L, 2, hasTransition, duration);
		if (impl->active)
			finishTransition(L, impl, true);

		if (impl->screens.empty())
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}

		std::unique_ptr<Reference> removed;
		if (hasTransition)
			removed = transitionPop(L, impl, retainTransitionOption(L, 2), duration);
		else
			removed = immediatePop(L, impl);

		removed->push(L);
		resultCount = 1;
	});
	return resultCount;
}

int w_replace(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (impl->busy)
			throw love::Exception("cannot change screens during a screen lifecycle hook");
		validateScreen(L, 2);

		bool hasTransition = false;
		double duration = 0.0;
		validateOptions(L, 3, hasTransition, duration);
		if (impl->active)
			finishTransition(L, impl, true);

		auto screen = retainValue(L, 2);
		if (hasTransition)
			transitionReplace(L, impl, std::move(screen), retainTransitionOption(L, 3), duration);
		else
			immediateReplace(L, impl, std::move(screen));

		lua_pushvalue(L, 2);
		resultCount = 1;
	});
	return resultCount;
}

int w_switch(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (impl->busy)
			throw love::Exception("cannot change screens during a screen lifecycle hook");
		validateScreen(L, 2);

		bool hasTransition = false;
		double duration = 0.0;
		validateOptions(L, 3, hasTransition, duration);
		if (impl->active)
			finishTransition(L, impl, true);

		auto screen = retainValue(L, 2);
		if (hasTransition)
			transitionSwitch(L, impl, std::move(screen), retainTransitionOption(L, 3), duration);
		else
			immediateSwitch(L, impl, std::move(screen));

		lua_pushvalue(L, 2);
		resultCount = 1;
	});
	return resultCount;
}

int w_getCurrent(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (impl->screens.empty())
			lua_pushnil(L);
		else
			impl->screens.back()->push(L);
		resultCount = 1;
	});
	return resultCount;
}

int w_get(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (!lua_isinteger(L, 2))
			throw love::Exception("screen index must be an integer");
		lua_Integer index = lua_tointeger(L, 2);
		if (index < 1 || (size_t) index > impl->screens.size())
			lua_pushnil(L);
		else
			impl->screens[(size_t) index - 1]->push(L);
		resultCount = 1;
	});
	return resultCount;
}

int w_getSize(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		lua_pushinteger(L, (lua_Integer) impl->screens.size());
		resultCount = 1;
	});
	return resultCount;
}

int w_isEmpty(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		lua_pushboolean(L, impl->screens.empty() ? 1 : 0);
		resultCount = 1;
	});
	return resultCount;
}

int w_isTransitioning(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		lua_pushboolean(L, impl->active ? 1 : 0);
		resultCount = 1;
	});
	return resultCount;
}

int w_finishTransition(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (impl->busy)
			throw love::Exception("cannot finish a transition during a screen lifecycle hook");
		bool wasActive = impl->active;
		if (wasActive)
			finishTransition(L, impl, true);
		lua_pushboolean(L, wasActive ? 1 : 0);
		resultCount = 1;
	});
	return resultCount;
}

int w_getCanvas(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
		if (gfx == nullptr)
			throw love::Exception("love.graphics must be created before accessing a screen manager canvas");
		ensureManagerGraphics(impl, gfx);
		luax_pushtype(L, impl->canvas.get());
		resultCount = 1;
	});
	return resultCount;
}

int w_update(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		if (lua_type(L, 2) != LUA_TNUMBER)
			throw love::Exception("screen manager update dt must be a number");
		double dt = lua_tonumber(L, 2);
		if (!std::isfinite(dt) || dt < 0.0)
			throw love::Exception("screen manager update dt must be a nonnegative finite number");

		if (impl->active)
		{
			impl->elapsed += dt;
			if (impl->elapsed > impl->duration)
				impl->elapsed = impl->duration;

			{
				BusyGuard guard(impl);
				callTransitionHook(L, impl, "update", true, [&](lua_State *L, int &nargs) {
					lua_pushnumber(L, dt);
					nargs++;
					pushContext(L, impl, 1, impl->fromScreens, false);
					nargs++;
				});
			}

			if (impl->active && impl->elapsed >= impl->duration)
				finishTransition(L, impl, false);

			return;
		}

		if (!impl->screens.empty())
			callScreenUpdate(L, impl->screens.back().get(), dt);
	});
	return 0;
}

int w_draw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
		if (gfx == nullptr)
			throw love::Exception("love.graphics must be created before drawing screens");
		ensureManagerGraphics(impl, gfx);

		Placement placement;

		if (impl->active)
		{
			ensureTransitionCanvases(impl);
			gfx->push(graphics::Graphics::STACK_ALL);
			bool pushed = true;
			try
			{
				clearTarget(gfx, impl->canvas.get(), impl->clearColor);
				gfx->setShader();
				gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
				gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_MULTIPLY);
				gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
				gfx->setStencilMode();
				gfx->setWireframe(false);
				gfx->replaceTransform(Matrix4());

				impl->inTransitionDraw = true;
				try
				{
					BusyGuard guard(impl);
					callTransitionHook(L, impl, "draw", false, [&](lua_State *L, int &nargs) {
						pushContext(L, impl, 1, impl->fromScreens, false);
						nargs++;
					});
				}
				catch (...)
				{
					impl->inTransitionDraw = false;
					throw;
				}
				impl->inTransitionDraw = false;

				gfx->pop();
				pushed = false;
			}
			catch (...)
			{
				impl->inTransitionDraw = false;
				if (pushed)
					gfx->pop();
				throw;
			}

			presentMain(L, impl, 1, placement);
			return;
		}

		if (impl->screens.empty())
		{
			clearRootWindow(L, impl);
			return;
		}

		renderScreenToCanvas(L, impl, impl->screens.back().get(), impl->canvas.get());
		presentMain(L, impl, 1, placement);
	});
	return 0;
}

void computeManagerPointerTransform(lua_State *L, ManagerImpl *impl, Matrix4 &out)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr || gfx->getWidth() <= 0 || gfx->getHeight() <= 0)
	{
		out = Matrix4();
		return;
	}
	Placement placement;
	computePlacement(L, impl, placement);
	if (!(placement.scale > 0.0))
		throw love::Exception("fit placement.scale must be positive");

	math::Transform fitInverse;
	fitInverse.scale((float) (1.0 / placement.scale), (float) (1.0 / placement.scale));
	fitInverse.translate((float) -placement.x, (float) -placement.y);
	out = fitInverse.getMatrix();
}

int w_getPointerTransform(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ManagerImpl *impl = checkManager(L, 1);
		Matrix4 matrix;
		computeManagerPointerTransform(L, impl, matrix);
		math::Transform *transform = new math::Transform(matrix);
		luax_pushtype(L, transform);
		transform->release();
		resultCount = 1;
	});
	return resultCount;
}

const luaL_Reg methods[] = {
	{"push", w_push},
	{"pop", w_pop},
	{"replace", w_replace},
	{"switch", w_switch},
	{"getCurrent", w_getCurrent},
	{"get", w_get},
	{"getSize", w_getSize},
	{"isEmpty", w_isEmpty},
	{"isTransitioning", w_isTransitioning},
	{"finishTransition", w_finishTransition},
	{"getCanvas", w_getCanvas},
	{"getPointerTransform", w_getPointerTransform},
	{"update", w_update},
	{"draw", w_draw},
	{0, 0}
};

int w_newManager(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_istable(L, 1))
			throw love::Exception("lovex.render.newScreenManager settings must be a table");
		int settingsIdx = lua_absindex(L, 1);

		static const char *allowed[] = {"canvas", "clear", "fit", "present"};
		lua_pushnil(L);
		while (lua_next(L, settingsIdx) != 0)
		{
			if (lua_type(L, -2) != LUA_TSTRING)
			{
				lua_pop(L, 2);
				throw love::Exception("manager settings keys must be strings");
			}
			size_t length = 0;
			const char *keyText = lua_tolstring(L, -2, &length);
			std::string key(keyText, length);
			bool known = false;
			for (const char *entry : allowed)
			{
				if (key == entry)
				{
					known = true;
					break;
				}
			}
			if (!known)
			{
				lua_pop(L, 2);
				throw love::Exception("unknown manager setting '%s'", key.c_str());
			}
			lua_pop(L, 1);
		}

		auto impl = std::make_unique<ManagerImpl>();

		lua_getfield(L, settingsIdx, "canvas");
		try
		{
			impl->canvasConfig = parseCanvasConfig(L, lua_gettop(L));
		}
		catch (...)
		{
			lua_pop(L, 1);
			throw;
		}
		lua_pop(L, 1);

		lua_getfield(L, settingsIdx, "clear");
		if (!lua_isnil(L, -1))
		{
			try
			{
				readColor(L, lua_gettop(L), impl->clearColor);
			}
			catch (...)
			{
				lua_pop(L, 1);
				throw;
			}
		}
		lua_pop(L, 1);

		lua_getfield(L, settingsIdx, "fit");
		if (!lua_isnil(L, -1))
		{
			if (lua_isfunction(L, -1))
			{
				lua_pushvalue(L, -1);
				impl->fitFn = std::make_unique<Reference>(L);
			}
			else if (lua_istable(L, -1))
			{
				int fitIdx = lua_gettop(L);
				lua_pushnil(L);
				while (lua_next(L, fitIdx) != 0)
				{
					if (lua_type(L, -2) != LUA_TSTRING)
					{
						lua_pop(L, 3);
						throw love::Exception("fit option keys must be strings");
					}
					size_t length = 0;
					const char *keyText = lua_tolstring(L, -2, &length);
					std::string key(keyText, length);
					if (key != "integer")
					{
						lua_pop(L, 3);
						throw love::Exception("unknown fit option '%s'", key.c_str());
					}
					if (!lua_isnil(L, -1))
					{
						if (!lua_isboolean(L, -1))
						{
							lua_pop(L, 3);
							throw love::Exception("fit.integer must be a boolean");
						}
						impl->fitInteger = lua_toboolean(L, -1) != 0;
					}
					lua_pop(L, 1);
				}
			}
			else
			{
				lua_pop(L, 1);
				throw love::Exception("fit must be a table or a function");
			}
		}
		lua_pop(L, 1);

		lua_getfield(L, settingsIdx, "present");
		if (!lua_isnil(L, -1))
		{
			if (!lua_isfunction(L, -1))
			{
				lua_pop(L, 1);
				throw love::Exception("present must be a function");
			}
			lua_pushvalue(L, -1);
			impl->presentFn = std::make_unique<Reference>(L);
		}
		lua_pop(L, 1);

		impl->graphicsGeneration = graphics::Graphics::getInstanceGeneration();
		impl->canvas.set(createCanvasTexture(impl->canvasConfig), Acquire::NORETAIN);

		ManagerImpl *raw = impl.release();
		ManagerUser *user = static_cast<ManagerUser *>(lua_newuserdatauv(L, sizeof(ManagerUser), 0));
		user->impl = raw;
		user->magic = MANAGER_MAGIC;
		luaL_setmetatable(L, MANAGER_MT);
		resultCount = 1;
	});
	return resultCount;
}

} // namespace

bool getLovexRenderScreenManagerPointerTransform(lua_State *L, int idx, Matrix4 &out)
{
	ManagerImpl *impl = checkManager(L, idx);
	computeManagerPointerTransform(L, impl, out);
	return true;
}

void initLovexRenderScreenManager(lua_State *L, int renderIdx)
{
	renderIdx = lua_absindex(L, renderIdx);
	if (luaL_newmetatable(L, MANAGER_MT))
	{
		lua_pushcfunction(L, managerGc);
		lua_setfield(L, -2, "__gc");
		lua_newtable(L);
		luaL_setfuncs(L, methods, 0);
		lua_setfield(L, -2, "__index");
	}
	lua_pop(L, 1);

	lua_pushcfunction(L, w_newManager);
	lua_setfield(L, renderIdx, "newScreenManager");
}

} // lovex
} // love
