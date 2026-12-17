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

#include "Draw.h"
#include "Viewport.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "common/Reference.h"
#include "graphics/Graphics.h"
#include "graphics/Texture.h"
#include "graphics/renderstate.h"
#include "math/Transform.h"

// STD
#include <algorithm>
#include <cmath>
#include <cstring>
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

constexpr const char *DRAW_MT = "lovex.render.Draw";
constexpr uint32_t DRAW_MAGIC = 0x44524100u;

struct LayerCommand
{
	double z = 0.0;
	size_t order = 0;
	std::unique_ptr<Reference> fn;
};

struct Layer
{
	std::string name;
	StrongRef<Viewport> viewport;
	bool hasClear = true;
	float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	std::unique_ptr<Reference> composite;
	Matrix4 placement;
	Matrix4 placementInverse;
	bool pointer = false;
	graphics::BlendMode blendMode = graphics::BLEND_ALPHA;
	graphics::BlendAlpha blendAlpha = graphics::BLENDALPHA_PREMULTIPLIED;
	std::unique_ptr<Reference> postprocess;
	std::vector<LayerCommand> commands;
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

bool matrixFinite(const Matrix4 &m)
{
	const float *e = m.getElements();
	for (int i = 0; i < 16; i++)
	{
		if (!std::isfinite(e[i]))
			return false;
	}
	return true;
}

void readColor(lua_State *L, int idx, float out[4])
{
	if (!lua_istable(L, idx))
		throw love::Exception("clear must be a color table or false");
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
		{
			lua_pop(L, 1);
			out[3] = 1.0f;
		}
		else
		{
			out[3] = readNumber(lua_gettop(L), "alpha");
			lua_pop(L, 1);
		}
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

void validateLayerKeys(lua_State *L, int layerIdx)
{
	layerIdx = lua_absindex(L, layerIdx);
	static const char *allowed[] = {"name", "viewport", "clear", "composite", "placement", "pointer", "blend", "postprocess"};
	lua_pushnil(L);
	while (lua_next(L, layerIdx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("layer keys must be strings");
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
			throw love::Exception("unknown layer field '%s'", name.c_str());
		}
		lua_pop(L, 1);
	}
}

void parseBlend(lua_State *L, int layerIdx, graphics::BlendMode &mode, graphics::BlendAlpha &alpha)
{
	mode = graphics::BLEND_ALPHA;
	alpha = graphics::BLENDALPHA_PREMULTIPLIED;

	lua_getfield(L, layerIdx, "blend");
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return;
	}
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("layer.blend must be a table");
	}
	int blendIdx = lua_gettop(L);

	lua_pushnil(L);
	while (lua_next(L, blendIdx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 3);
			throw love::Exception("layer.blend keys must be strings");
		}
		size_t length = 0;
		const char *key = lua_tolstring(L, -2, &length);
		std::string keyName(key, length);
		if (keyName != "mode" && keyName != "alphaMode")
		{
			lua_pop(L, 3);
			throw love::Exception("unknown layer.blend field '%s'", keyName.c_str());
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, blendIdx, "mode");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("layer.blend.mode must be a string");
		}
		const char *text = lua_tostring(L, -1);
		if (!graphics::getConstant(text, mode) || mode == graphics::BLEND_CUSTOM)
		{
			lua_pop(L, 2);
			throw love::Exception("unknown layer.blend.mode '%s'", text);
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, blendIdx, "alphaMode");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("layer.blend.alphaMode must be a string");
		}
		const char *text = lua_tostring(L, -1);
		if (!graphics::getConstant(text, alpha))
		{
			lua_pop(L, 2);
			throw love::Exception("unknown layer.blend.alphaMode '%s'", text);
		}
	}
	lua_pop(L, 1);
	lua_pop(L, 1); // blend table

	if (alpha == graphics::BLENDALPHA_MULTIPLY && !graphics::isAlphaMultiplyBlendSupported(mode))
		throw love::Exception("layer.blend.mode requires premultiplied alpha");
}

void parseLayers(lua_State *L, int layersIdx, std::vector<Layer> &out)
{
	if (!lua_istable(L, layersIdx))
		throw love::Exception("layers must be an array");
	layersIdx = lua_absindex(L, layersIdx);

	size_t count = lua_rawlen(L, layersIdx);
	if (count == 0)
		throw love::Exception("layers must be a non-empty array");

	std::unordered_set<std::string> names;
	bool havePointer = false;

	for (size_t i = 1; i <= count; i++)
	{
		lua_rawgeti(L, layersIdx, (int) i);
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("layer %d must be a table", (int) i);
		}
		int layerIdx = lua_gettop(L);
		validateLayerKeys(L, layerIdx);

		lua_getfield(L, layerIdx, "name");
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("layer.name must be a string");
		}
		size_t nameLength = 0;
		const char *nameText = lua_tolstring(L, -1, &nameLength);
		std::string layerName(nameText, nameLength);
		lua_pop(L, 1);
		if (layerName.empty())
		{
			lua_pop(L, 1);
			throw love::Exception("layer.name must not be empty");
		}
		if (!names.insert(layerName).second)
		{
			lua_pop(L, 1);
			throw love::Exception("duplicate layer name '%s'", layerName.c_str());
		}

		out.emplace_back();
		Layer &layer = out.back();
		layer.name = layerName;

		lua_getfield(L, layerIdx, "viewport");
		Viewport *viewport = nullptr;
		if (luax_istype(L, -1, Viewport::type))
			viewport = luax_totype<Viewport>(L, -1);
		if (viewport == nullptr)
		{
			lua_pop(L, 2);
			throw love::Exception("layer '%s'.viewport must be a lovex.viewport.Viewport", layerName.c_str());
		}
		layer.viewport.set(viewport);
		lua_pop(L, 1);

		lua_getfield(L, layerIdx, "clear");
		if (lua_isnil(L, -1))
			layer.hasClear = true; // default transparent clear
		else if (lua_isboolean(L, -1) && !lua_toboolean(L, -1))
			layer.hasClear = false;
		else
		{
			if (lua_istable(L, -1))
				readColor(L, lua_gettop(L), layer.clearColor);
			else
			{
				lua_pop(L, 2);
				throw love::Exception("layer '%s'.clear must be a color table or false", layerName.c_str());
			}
			layer.hasClear = true;
		}
		lua_pop(L, 1);

		lua_getfield(L, layerIdx, "composite");
		if (!lua_isnil(L, -1))
		{
			if (!lua_isfunction(L, -1))
			{
				lua_pop(L, 2);
				throw love::Exception("layer '%s'.composite must be a function", layerName.c_str());
			}
			lua_pushvalue(L, -1);
			layer.composite = std::make_unique<Reference>(L);
		}
		lua_pop(L, 1);

		layer.placement = Matrix4();
		lua_getfield(L, layerIdx, "placement");
		if (!lua_isnil(L, -1))
		{
			if (!luax_istype(L, -1, math::Transform::type))
			{
				lua_pop(L, 2);
				throw love::Exception("layer '%s'.placement must be a love.math.Transform", layerName.c_str());
			}
			math::Transform *transform = luax_totype<math::Transform>(L, -1);
			layer.placement = transform->getMatrix();
			if (!matrixFinite(layer.placement))
			{
				lua_pop(L, 2);
				throw love::Exception("layer '%s'.placement must contain finite values", layerName.c_str());
			}
		}
		lua_pop(L, 1);

		lua_getfield(L, layerIdx, "pointer");
		if (!lua_isnil(L, -1))
		{
			if (!lua_isboolean(L, -1))
			{
				lua_pop(L, 2);
				throw love::Exception("layer '%s'.pointer must be a boolean", layerName.c_str());
			}
			layer.pointer = lua_toboolean(L, -1) != 0;
		}
		lua_pop(L, 1);

		parseBlend(L, layerIdx, layer.blendMode, layer.blendAlpha);

		lua_getfield(L, layerIdx, "postprocess");
		if (!lua_isnil(L, -1))
		{
			if (luaL_testudata(L, lua_gettop(L), "lovex.post.Chain") == nullptr)
			{
				lua_pop(L, 2);
				throw love::Exception("layer '%s'.postprocess must be a lovex.post.Chain", layerName.c_str());
			}
			lua_pushvalue(L, -1);
			layer.postprocess = std::make_unique<Reference>(L);
		}
		lua_pop(L, 1);

		if (layer.pointer)
		{
			if (havePointer)
			{
				lua_pop(L, 1);
				throw love::Exception("only one layer may set pointer = true");
			}
			havePointer = true;
			if (!layer.placement.isAffine2DTransform())
			{
				lua_pop(L, 1);
				throw love::Exception("pointer layer '%s' placement must be a 2D affine transform", layerName.c_str());
			}
			layer.placementInverse = layer.placement.inverse();
			if (!matrixFinite(layer.placementInverse))
			{
				lua_pop(L, 1);
				throw love::Exception("pointer layer '%s' placement is not invertible", layerName.c_str());
			}
		}

		lua_pop(L, 1); // layer table
	}
}

struct DrawUser
{
	std::shared_ptr<Draw> *draw = nullptr;
	uint32_t magic = DRAW_MAGIC;
};

Draw *checkDraw(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(DrawUser))
		throw love::Exception("bad argument #%d (lovex.render.Draw expected)", idx);
	DrawUser *user = static_cast<DrawUser *>(memory);
	if (user->magic != DRAW_MAGIC || user->draw == nullptr || !(*user->draw))
		throw love::Exception("invalid lovex.render.Draw");
	return user->draw->get();
}

} // namespace

struct Draw::Impl
{
	bool active = false;
	bool layersUpdated = false;
	StrongRef<graphics::Texture> composite;
	std::unique_ptr<Reference> layersTable;
	std::vector<Layer> layers;
	size_t commandOrder = 0;
	bool hasPointer = false;
	StrongRef<Viewport> pointerViewport;
	Matrix4 pointerPlacement;
	Matrix4 pointerPlacementInverse;
};

Draw::Draw()
	: impl(std::make_unique<Impl>())
{
}

Draw::~Draw()
{
}

bool Draw::isActive() const
{
	return impl->active;
}

void Draw::setLayersTable(lua_State *L, int idx)
{
	if (!lua_istable(L, idx))
		throw love::Exception("draw.layers must be a table");
	lua_pushvalue(L, idx);
	impl->layersTable = std::make_unique<Reference>(L);
	impl->layersUpdated = false;
	impl->hasPointer = false;
	impl->pointerViewport.set(nullptr);
	impl->layers.clear();
	impl->pointerPlacement = Matrix4();
	impl->pointerPlacementInverse = Matrix4();
}

void Draw::pushLayers(lua_State *L) const
{
	if (impl->layersTable)
		impl->layersTable->push(L);
	else
		lua_pushnil(L);
}

void Draw::updateLayers(lua_State *L)
{
	if (impl->active)
		throw love::Exception("draw.updateLayers called while a frame is active");
	if (!impl->layersTable)
		throw love::Exception("draw.layers must be a table");

	impl->layersUpdated = false;
	impl->layersTable->push(L);
	int layersIdx = lua_gettop(L);
	std::vector<Layer> parsed;
	try
	{
		parseLayers(L, layersIdx, parsed);
	}
	catch (...)
	{
		lua_pop(L, 1);
		throw;
	}
	lua_pop(L, 1);

	impl->layers = std::move(parsed);
	impl->commandOrder = 0;
	impl->hasPointer = false;
	impl->pointerViewport.set(nullptr);
	for (Layer &layer : impl->layers)
	{
		if (layer.pointer)
		{
			impl->hasPointer = true;
			impl->pointerViewport = layer.viewport;
			impl->pointerPlacement = layer.placement;
			impl->pointerPlacementInverse = layer.placementInverse;
			break;
		}
	}
	impl->layersUpdated = true;
}

bool Draw::getPointerTransform(Matrix4 &out) const
{
	if (!impl->hasPointer || !impl->pointerViewport)
		return false;
	out = impl->pointerViewport->getCamera()->getInverseMatrix() * impl->pointerPlacementInverse;
	return true;
}

void Draw::begin(graphics::Texture *composite)
{
	if (impl->active)
		throw love::Exception("draw.begin called while a frame is active");
	if (!impl->layersUpdated)
		throw love::Exception("draw.begin called before draw:updateLayers()");
	if (composite == nullptr || !composite->isRenderTarget())
		throw love::Exception("draw.begin composite must be a Canvas");

	int targetWidth = composite->getWidth();
	int targetHeight = composite->getHeight();
	for (Layer &layer : impl->layers)
	{
		Viewport *viewport = layer.viewport.get();
		if (viewport == nullptr || viewport->getCanvas() == nullptr)
			throw love::Exception("layer '%s'.viewport is invalid", layer.name.c_str());
		if (viewport->getWidth() != targetWidth || viewport->getHeight() != targetHeight)
		{
			int w = viewport->getWidth();
			int h = viewport->getHeight();
			throw love::Exception("layer '%s' viewport size %dx%d must match target %dx%d", layer.name.c_str(), w, h, targetWidth, targetHeight);
		}
		layer.commands.clear();
	}

	impl->composite.set(composite);
	impl->commandOrder = 0;
	impl->active = true;
}

void Draw::add(lua_State *L, const char *layerName, double z, int fnIdx)
{
	if (!impl->active)
		throw love::Exception("draw.add called before draw.begin");
	if (!std::isfinite(z))
		throw love::Exception("draw.add z must be a finite number");

	Layer *target = nullptr;
	for (Layer &layer : impl->layers)
	{
		if (layer.name == layerName)
		{
			target = &layer;
			break;
		}
	}
	if (target == nullptr)
		throw love::Exception("unknown layer '%s'", layerName);

	lua_pushvalue(L, fnIdx);
	LayerCommand command;
	command.z = z;
	command.order = impl->commandOrder++;
	command.fn = std::make_unique<Reference>(L);
	target->commands.push_back(std::move(command));
}

void Draw::abort()
{
	impl->active = false;
	impl->composite.set(nullptr);
	for (Layer &layer : impl->layers)
		layer.commands.clear();
}

namespace
{

void callDrawCommand(lua_State *L, Reference *fn)
{
	int base = lua_gettop(L);
	fn->push(L);
	int status = lua_pcall(L, 0, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
}

void callComposite(lua_State *L, Reference *composite, graphics::Texture *layerCanvas, graphics::Texture *targetCanvas)
{
	int base = lua_gettop(L);
	composite->push(L);
	luax_pushtype(L, layerCanvas);
	luax_pushtype(L, targetCanvas);
	int status = lua_pcall(L, 2, 0, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
}

StrongRef<graphics::Texture> applyLayerPostprocess(lua_State *L, Reference *postprocess, graphics::Texture *source, const std::string &layerName)
{
	int base = lua_gettop(L);
	postprocess->push(L);
	lua_getfield(L, -1, "apply");
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("layer '%s'.postprocess chain has no apply method", layerName.c_str());
	}
	lua_pushvalue(L, -2);
	luax_pushtype(L, source);
	int status = lua_pcall(L, 2, 1, 0);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("layer '%s'.postprocess failed: %s", layerName.c_str(), message.c_str());
	}
	graphics::Texture *texture = nullptr;
	if (luax_istype(L, -1, graphics::Texture::type))
		texture = luax_totype<graphics::Texture>(L, -1);
	if (texture == nullptr)
	{
		lua_settop(L, base);
		throw love::Exception("layer '%s'.postprocess apply must return a Texture", layerName.c_str());
	}
	StrongRef<graphics::Texture> result(texture, Acquire::RETAIN);
	lua_settop(L, base);
	return result;
}

} // namespace

StrongRef<graphics::Texture> Draw::finish(lua_State *L)
{
	if (!impl->active)
		throw love::Exception("draw.finish called before draw.begin");

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before drawing");

	StrongRef<graphics::Texture> composite(impl->composite);
	if (!composite)
		throw love::Exception("draw composite was released before finish");
	size_t viewportDepth = getActiveViewportDepth(L);
	size_t baseGfxDepth = gfx->getStackDepth();

	try
	{
		gfx->push(graphics::Graphics::STACK_ALL);
		try
		{
			for (Layer &layer : impl->layers)
			{
				std::stable_sort(layer.commands.begin(), layer.commands.end(),
					[](const LayerCommand &a, const LayerCommand &b) { return a.z < b.z; });

				pushActiveViewport(L, layer.viewport.get());
				graphics::Texture *layerCanvas = layer.viewport->getCanvas();

				gfx->setScissor();
				gfx->setShader();
				gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
				gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_MULTIPLY);
				gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
				gfx->setStencilMode();
				gfx->setWireframe(false);

				if (layer.hasClear)
				{
					gfx->clear(graphics::OptionalColorD(ColorD(layer.clearColor[0], layer.clearColor[1], layer.clearColor[2], layer.clearColor[3])),
						love::OptionalInt(), love::OptionalDouble());
				}

				for (LayerCommand &command : layer.commands)
				{
					gfx->replaceTransform(layer.viewport->getCamera()->getMatrix());
					gfx->setScissor();
					gfx->setShader();
					gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
					gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_MULTIPLY);
					gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
					gfx->setStencilMode();
					gfx->setWireframe(false);
					callDrawCommand(L, command.fn.get());
				}

				popActiveViewport(L, layer.viewport.get());

				StrongRef<graphics::Texture> processed;
				graphics::Texture *layerOutput = layerCanvas;
				if (layer.postprocess)
				{
					processed = applyLayerPostprocess(L, layer.postprocess.get(), layerCanvas, layer.name);
					layerOutput = processed.get();
				}

				gfx->setRenderTarget(graphics::Graphics::RenderTarget(composite.get()), 0);
				gfx->setScissor();
				gfx->setShader();
				gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
				gfx->setBlendMode(layer.blendMode, layer.blendAlpha);
				gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
				gfx->setStencilMode();
				gfx->setWireframe(false);
				gfx->replaceTransform(layer.placement);

				if (layer.composite)
					callComposite(L, layer.composite.get(), layerOutput, composite.get());
				else
					gfx->draw(static_cast<graphics::Drawable *>(layerOutput), Matrix4());
			}

			gfx->pop();
		}
		catch (...)
		{
			while (gfx->getStackDepth() > baseGfxDepth)
			{
				try
				{
					gfx->pop();
				}
				catch (...)
				{
					break;
				}
			}
			truncateActiveViewportStack(L, viewportDepth);
			throw;
		}
	}
	catch (...)
	{
		impl->active = false;
		impl->composite.set(nullptr);
		for (Layer &layer : impl->layers)
			layer.commands.clear();
		throw;
	}

	impl->active = false;
	impl->composite.set(nullptr);
	for (Layer &layer : impl->layers)
		layer.commands.clear();
	return composite;
}

namespace
{

int drawGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(DrawUser))
	{
		DrawUser *user = static_cast<DrawUser *>(memory);
		if (user->magic == DRAW_MAGIC)
		{
			delete user->draw;
			user->draw = nullptr;
			user->magic = 0;
		}
	}
	return 0;
}

int w_Draw_begin(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		if (!luax_istype(L, 2, graphics::Texture::type))
			throw love::Exception("draw.begin composite must be a Canvas");
		graphics::Texture *composite = luax_totype<graphics::Texture>(L, 2);
		if (composite == nullptr || !composite->isRenderTarget())
			throw love::Exception("draw.begin composite must be a Canvas");
		draw->begin(composite);
	});
	return 0;
}

int w_Draw_updateLayers(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		draw->updateLayers(L);
	});
	return 0;
}

int w_Draw_add(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
			throw love::Exception("draw.add layer name must be a string");
		size_t length = 0;
		const char *nameText = lua_tolstring(L, 2, &length);
		std::string name(nameText, length);

		double z = 0.0;
		int fnIdx = 0;
		int top = lua_gettop(L);
		if (top == 3 && lua_isfunction(L, 3))
		{
			z = 0.0;
			fnIdx = 3;
		}
		else if (top == 4 && lua_type(L, 3) == LUA_TNUMBER && lua_isfunction(L, 4))
		{
			z = lua_tonumber(L, 3);
			if (!std::isfinite(z))
				throw love::Exception("draw.add z must be a finite number");
			fnIdx = 4;
		}
		else
			throw love::Exception("draw.add expects (layerName, fn) or (layerName, z, fn)");

		draw->add(L, name.c_str(), z, fnIdx);
	});
	return 0;
}

int w_Draw_finish(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		StrongRef<graphics::Texture> composite = draw->finish(L);
		luax_pushtype(L, composite.get());
		resultCount = 1;
	});
	return resultCount;
}

int w_Draw_abort(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		draw->abort();
	});
	return 0;
}

int w_Draw_isActive(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		lua_pushboolean(L, draw->isActive() ? 1 : 0);
		resultCount = 1;
	});
	return resultCount;
}

int w_newDraw(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_isnoneornil(L, 1) && !lua_istable(L, 1))
			throw love::Exception("lovex.render.newDraw layers must be a table");

		std::shared_ptr<Draw> draw = std::make_shared<Draw>();
		bool hasLayers = lua_istable(L, 1);
		if (hasLayers)
			draw->setLayersTable(L, 1);
		else
		{
			lua_newtable(L);
			draw->setLayersTable(L, -1);
			lua_pop(L, 1);
		}
		if (hasLayers)
			draw->updateLayers(L);

		pushDraw(L, draw);
		resultCount = 1;
	});
	return resultCount;
}

int drawIndex(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		if (lua_type(L, 2) == LUA_TSTRING)
		{
			const char *key = lua_tostring(L, 2);
			if (strcmp(key, "layers") == 0)
			{
				draw->pushLayers(L);
				resultCount = 1;
				return;
			}
		}
		lua_pushvalue(L, 2);
		lua_rawget(L, lua_upvalueindex(1));
		resultCount = 1;
	});
	return resultCount;
}

int drawNewIndex(lua_State *L)
{
	Draw *draw = checkDraw(L, 1);
	const char *key = luaL_checkstring(L, 2);
	if (strcmp(key, "layers") == 0)
	{
		try
		{
			draw->setLayersTable(L, 3);
		}
		catch (const std::exception &e)
		{
			return luaL_error(L, "%s", e.what());
		}
		return 0;
	}
	return luaL_error(L, "Draw has no field '%s'", key);
}

int w_Draw_getPointerTransform(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		Draw *draw = checkDraw(L, 1);
		Matrix4 matrix;
		if (!draw->getPointerTransform(matrix))
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		math::Transform *transform = new math::Transform(matrix);
		luax_pushtype(L, transform);
		transform->release();
		resultCount = 1;
	});
	return resultCount;
}

const luaL_Reg methods[] = {
	{"begin", w_Draw_begin},
	{"add", w_Draw_add},
	{"finish", w_Draw_finish},
	{"abort", w_Draw_abort},
	{"isActive", w_Draw_isActive},
	{"getPointerTransform", w_Draw_getPointerTransform},
	{"updateLayers", w_Draw_updateLayers},
	{0, 0}
};

} // namespace

void pushDraw(lua_State *L, const std::shared_ptr<Draw> &draw)
{
	DrawUser *user = static_cast<DrawUser *>(lua_newuserdatauv(L, sizeof(DrawUser), 0));
	user->draw = new std::shared_ptr<Draw>(draw);
	user->magic = DRAW_MAGIC;
	luaL_setmetatable(L, DRAW_MT);
}

bool getLovexRenderDrawPointerTransform(lua_State *L, int idx, Matrix4 &out)
{
	Draw *draw = checkDraw(L, idx);
	return draw->getPointerTransform(out);
}

void initLovexRenderDraw(lua_State *L, int renderIdx)
{
	renderIdx = lua_absindex(L, renderIdx);
	if (luaL_newmetatable(L, DRAW_MT))
	{
		int metatableIdx = lua_gettop(L);
		lua_pushcfunction(L, drawGc);
		lua_setfield(L, metatableIdx, "__gc");

		lua_newtable(L);
		int methodsIdx = lua_gettop(L);
		luaL_setfuncs(L, methods, 0);

		lua_pushvalue(L, methodsIdx);
		lua_pushcclosure(L, drawIndex, 1);
		lua_setfield(L, metatableIdx, "__index");
		lua_pushcfunction(L, drawNewIndex);
		lua_setfield(L, metatableIdx, "__newindex");
		lua_pop(L, 1); // methods table
	}
	lua_pop(L, 1);

	lua_pushcfunction(L, w_newDraw);
	lua_setfield(L, renderIdx, "newDraw");
}

} // lovex
} // love
