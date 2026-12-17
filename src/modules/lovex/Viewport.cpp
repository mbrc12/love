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

#include "Viewport.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "graphics/Graphics.h"

// STD
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace love
{
namespace lovex
{

love::Type Camera::type("ViewportCamera", &Object::type);
love::Type Viewport::type("Viewport", &Object::type);

namespace
{

inline bool finiteNumber(double value)
{
	return std::isfinite(value);
}

inline double clampValue(double value, double low, double high)
{
	return std::min(std::max(value, low), high);
}

} // namespace

Camera::Camera(Viewport *viewport_)
	: viewport(viewport_)
{
}

void Camera::invalidateMatrix() const
{
	cachedMatrixValid = false;
	cachedInverseMatrixValid = false;
}

void Camera::setX(double value)
{
	if (!finiteNumber(value))
		throw love::Exception("Camera x must be finite");
	x = value;
	invalidateMatrix();
	clamp();
}

void Camera::setY(double value)
{
	if (!finiteNumber(value))
		throw love::Exception("Camera y must be finite");
	y = value;
	invalidateMatrix();
	clamp();
}

void Camera::setPosition(double x_, double y_)
{
	if (!finiteNumber(x_) || !finiteNumber(y_))
		throw love::Exception("Camera position must be finite");
	x = x_;
	y = y_;
	invalidateMatrix();
	clamp();
}

void Camera::setZoom(double value)
{
	if (!(value > 0.0) || !finiteNumber(value))
		throw love::Exception("Camera zoom must be a positive finite number");

	zoom = value;
	invalidateMatrix();
	clamp();
}

void Camera::setRotation(double value)
{
	if (!finiteNumber(value))
		throw love::Exception("Camera rotation must be finite");

	rotation = value;
	cosRotation = std::cos(rotation);
	sinRotation = std::sin(rotation);
	invalidateMatrix();
	clamp();
}

void Camera::setLimits(double left, double top, double right, double bottom)
{
	if (!finiteNumber(left) || !finiteNumber(top) || !finiteNumber(right) || !finiteNumber(bottom))
		throw love::Exception("Camera limits must be finite");
	if (left > right || top > bottom)
		throw love::Exception("Camera limits must satisfy left <= right and top <= bottom");

	limited = true;
	limitLeft = left;
	limitTop = top;
	limitRight = right;
	limitBottom = bottom;
	invalidateMatrix();
	clamp();
}

void Camera::clearLimits()
{
	limited = false;
	invalidateMatrix();
}

void Camera::clamp()
{
	if (viewport == nullptr || !limited)
		return;

	const double anchorX = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getWidth() * 0.5 : 0.0;
	const double anchorY = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getHeight() * 0.5 : 0.0;

	const double c = cosRotation;
	const double s = sinRotation;

	double minDx = std::numeric_limits<double>::infinity();
	double maxDx = -std::numeric_limits<double>::infinity();
	double minDy = std::numeric_limits<double>::infinity();
	double maxDy = -std::numeric_limits<double>::infinity();

	const double corners[4][2] = {
		{0.0, 0.0},
		{(double) viewport->getWidth(), 0.0},
		{0.0, (double) viewport->getHeight()},
		{(double) viewport->getWidth(), (double) viewport->getHeight()},
	};

	for (const auto &corner : corners)
	{
		// Inverse of: screen = anchor + zoom * rotate(world - camera).
		double px = (corner[0] - anchorX) / zoom;
		double py = (corner[1] - anchorY) / zoom;
		double dx = px * c + py * s;
		double dy = -px * s + py * c;

		minDx = std::min(minDx, dx);
		maxDx = std::max(maxDx, dx);
		minDy = std::min(minDy, dy);
		maxDy = std::max(maxDy, dy);
	}

	double lowX = limitLeft - minDx;
	double highX = limitRight - maxDx;
	if (lowX > highX)
		x = (limitLeft + limitRight) * 0.5 - (minDx + maxDx) * 0.5;
	else
		x = clampValue(x, lowX, highX);

	double lowY = limitTop - minDy;
	double highY = limitBottom - maxDy;
	if (lowY > highY)
		y = (limitTop + limitBottom) * 0.5 - (minDy + maxDy) * 0.5;
	else
		y = clampValue(y, lowY, highY);
}

Vector2 Camera::worldToViewport(double wx, double wy) const
{
	if (viewport == nullptr)
		throw love::Exception("Camera's Viewport has been destroyed");
	const double anchorX = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getWidth() * 0.5 : 0.0;
	const double anchorY = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getHeight() * 0.5 : 0.0;
	const double c = cosRotation;
	const double s = sinRotation;
	const double dx = wx - x;
	const double dy = wy - y;

	return Vector2(
		(float) (anchorX + zoom * (dx * c - dy * s)),
		(float) (anchorY + zoom * (dx * s + dy * c)));
}

Vector2 Camera::viewportToWorld(double vx, double vy) const
{
	if (viewport == nullptr)
		throw love::Exception("Camera's Viewport has been destroyed");
	const double anchorX = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getWidth() * 0.5 : 0.0;
	const double anchorY = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getHeight() * 0.5 : 0.0;
	const double c = cosRotation;
	const double s = sinRotation;
	const double px = (vx - anchorX) / zoom;
	const double py = (vy - anchorY) / zoom;

	return Vector2(
		(float) (x + px * c + py * s),
		(float) (y - px * s + py * c));
}

Matrix4 Camera::getMatrix() const
{
	if (viewport == nullptr)
		throw love::Exception("Camera's Viewport has been destroyed");
	if (!cachedMatrixValid)
	{
		const double anchorX = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getWidth() * 0.5 : 0.0;
		const double anchorY = viewport->getCameraMode() == CameraMode::CENTER ? viewport->getHeight() * 0.5 : 0.0;
		cachedMatrix.setTransformation((float) anchorX, (float) anchorY, (float) rotation,
			(float) zoom, (float) zoom, (float) x, (float) y, 0.0f, 0.0f);
		cachedMatrixValid = true;
	}
	return cachedMatrix;
}

Matrix4 Camera::getInverseMatrix() const
{
	if (viewport == nullptr)
		throw love::Exception("Camera's Viewport has been destroyed");
	if (!cachedInverseMatrixValid)
	{
		cachedInverseMatrix = getMatrix().inverse();
		cachedInverseMatrixValid = true;
	}
	return cachedInverseMatrix;
}

Viewport::Viewport(int width_, int height_, int msaa_, PixelFormat format_, CameraMode mode)
	: width(width_), height(height_), msaa(msaa_), format(format_), cameraMode(mode)
{
	if (width <= 0 || height <= 0)
		throw love::Exception("Viewport width and height must be positive");
	if (msaa < 0)
		throw love::Exception("Viewport MSAA must be non-negative");

	camera.set(new Camera(this), Acquire::NORETAIN);
	graphicsGeneration = graphics::Graphics::getInstanceGeneration();
	canvas.set(createCanvas(), Acquire::NORETAIN);
}

Viewport::~Viewport()
{
	if (camera.get() != nullptr)
		camera->invalidate();
}

void Viewport::setSize(int width_, int height_)
{
	if (width_ <= 0 || height_ <= 0)
		throw love::Exception("Viewport width and height must be positive");
	if (activeCount > 0)
		throw love::Exception("Viewport:setSize cannot be called while the viewport is active");

	int oldW = width;
	int oldH = height;
	width = width_;
	height = height_;
	graphics::Texture *newCanvas = nullptr;
	try
	{
		newCanvas = createCanvas();
	}
	catch (...)
	{
		width = oldW;
		height = oldH;
		throw;
	}
	canvas.set(newCanvas, Acquire::NORETAIN);
	graphicsGeneration = graphics::Graphics::getInstanceGeneration();
	camera->invalidateMatrix();
	camera->clamp();
}

graphics::Texture *Viewport::createCanvas() const
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before a Viewport");

	graphics::Texture::Settings settings;
	settings.width = width;
	settings.height = height;
	settings.renderTarget = true;
	settings.format = format;
	settings.msaa = msaa;
	settings.dpiScale = 1.0f;

	graphics::Texture *texture = gfx->newTexture(settings);
	if (texture == nullptr)
		throw love::Exception("Could not create a Viewport canvas");
	return texture;
}

void Viewport::ensureGraphics(graphics::Graphics *gfx)
{
	uint64_t generation = graphics::Graphics::getInstanceGeneration();
	if (canvas && graphicsGeneration == generation)
		return;
	if (activeCount > 0)
		throw love::Exception("Viewport canvas cannot be recreated while the viewport is active");
	canvas.set(createCanvas(), Acquire::NORETAIN);
	graphicsGeneration = generation;
}


namespace
{

constexpr const char *VIEWPORT_STATE_MT = "lovex.viewport.state";
char VIEWPORT_STATE_MARKER;

struct ActiveViewport
{
	StrongRef<Viewport> viewport;
	size_t graphicsDepth = 0;
};

struct ViewportStack
{
	std::vector<ActiveViewport> stack;
};

struct ViewportStateHolder
{
	ViewportStack *state = nullptr;
};

int viewportStateGc(lua_State *L)
{
	ViewportStateHolder *holder = static_cast<ViewportStateHolder *>(lua_touserdata(L, 1));
	if (holder != nullptr && holder->state != nullptr)
	{
		delete holder->state;
		holder->state = nullptr;
	}
	return 0;
}

ViewportStack *findViewportStack(lua_State *L)
{
	if (L == nullptr)
		return nullptr;
	lua_rawgetp(L, LUA_REGISTRYINDEX, &VIEWPORT_STATE_MARKER);
	ViewportStateHolder *holder = static_cast<ViewportStateHolder *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	return holder != nullptr ? holder->state : nullptr;
}

} // namespace

void initViewportState(lua_State *L)
{
	if (L == nullptr)
		return;
	lua_rawgetp(L, LUA_REGISTRYINDEX, &VIEWPORT_STATE_MARKER);
	bool exists = lua_touserdata(L, -1) != nullptr;
	lua_pop(L, 1);
	if (exists)
		return;

	if (luaL_newmetatable(L, VIEWPORT_STATE_MT))
	{
		lua_pushcfunction(L, viewportStateGc);
		lua_setfield(L, -2, "__gc");
		lua_pushliteral(L, "lovex.viewport.state");
		lua_setfield(L, -2, "__name");
	}
	lua_pop(L, 1);

	ViewportStateHolder *holder = static_cast<ViewportStateHolder *>(lua_newuserdatauv(L, sizeof(ViewportStateHolder), 0));
	holder->state = new ViewportStack();
	luaL_setmetatable(L, VIEWPORT_STATE_MT);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &VIEWPORT_STATE_MARKER);
}

void pushActiveViewport(lua_State *L, Viewport *viewport)
{
	initViewportState(L);
	ViewportStack *state = findViewportStack(L);
	if (state == nullptr)
		throw love::Exception("lovex.viewport is not initialized");

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before pushing a viewport");
	viewport->ensureGraphics(gfx);

	bool gfxPushed = false;
	bool entryAdded = false;
	try
	{
		gfx->push(graphics::Graphics::STACK_ALL);
		gfxPushed = true;

		state->stack.push_back({ StrongRef<Viewport>(viewport), gfx->getStackDepth() });
		entryAdded = true;
		viewport->addActive();

		gfx->setRenderTarget(graphics::Graphics::RenderTarget(viewport->getCanvas()), 0);
		gfx->replaceTransform(viewport->getCamera()->getMatrix());
	}
	catch (...)
	{
		if (entryAdded)
		{
			state->stack.back().viewport->removeActive();
			state->stack.pop_back();
		}
		if (gfxPushed)
			gfx->pop();
		throw;
	}
}

void popActiveViewport(lua_State *L, Viewport *viewport)
{
	ViewportStack *state = findViewportStack(L);
	if (state == nullptr || state->stack.empty())
		throw love::Exception("cannot pop viewport: no active viewport");

	ActiveViewport &top = state->stack.back();
	if (top.viewport.get() != viewport)
		throw love::Exception("cannot pop viewport: viewport is not the active viewport");

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before popping a viewport");
	if (gfx->getStackDepth() != top.graphicsDepth)
		throw love::Exception("cannot pop viewport: graphics stack was changed while the viewport was active");

	gfx->pop();
	state->stack.back().viewport->removeActive();
	state->stack.pop_back();
}

size_t getActiveViewportDepth(lua_State *L)
{
	ViewportStack *state = findViewportStack(L);
	return state != nullptr ? state->stack.size() : 0;
}

void truncateActiveViewportStack(lua_State *L, size_t depth)
{
	ViewportStack *state = findViewportStack(L);
	if (state == nullptr)
		return;
	while (state->stack.size() > depth)
	{
		if (state->stack.back().viewport)
			state->stack.back().viewport->removeActive();
		state->stack.pop_back();
	}
}

} // lovex
} // love
