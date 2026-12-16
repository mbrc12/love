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

#include "wrap_Viewport.h"
#include "wrap_Math.h"
#include "Viewport.h"

// LOVE
#include "common/Module.h"
#include "graphics/Graphics.h"
#include "math/Transform.h"

// STD
#include <cmath>
#include <cstring>

namespace love
{
namespace lovex
{

namespace
{

Camera *checkCamera(lua_State *L, int idx)
{
	return luax_checktype<Camera>(L, idx);
}

Viewport *checkViewport(lua_State *L, int idx)
{
	return luax_checktype<Viewport>(L, idx);
}

CameraMode readCameraMode(lua_State *L, int idx)
{
	if (lua_type(L, idx) == LUA_TSTRING)
	{
		const char *mode = lua_tostring(L, idx);
		if (strcmp(mode, "center") == 0)
			return CameraMode::CENTER;
		if (strcmp(mode, "topleft") == 0)
			return CameraMode::TOPLEFT;
	}

	luaL_error(L, "cameraMode must be 'center' or 'topleft'");
	return CameraMode::CENTER;
}

PixelFormat readFormat(lua_State *L, int idx)
{
	PixelFormat format = PIXELFORMAT_NORMAL;
	if (!lua_isnil(L, idx))
	{
		const char *name = luaL_checkstring(L, idx);
		if (!getConstant(name, format))
			luaL_error(L, "unknown viewport format '%s'", name);
	}
	return format;
}

int w_new(lua_State *L)
{
	int width = (int) luaL_checkinteger(L, 1);
	int height = (int) luaL_checkinteger(L, 2);
	int msaa = 0;
	PixelFormat format = PIXELFORMAT_NORMAL;
	CameraMode cameraMode = CameraMode::CENTER;

	if (!lua_isnoneornil(L, 3))
	{
		luaL_checktype(L, 3, LUA_TTABLE);

		lua_getfield(L, 3, "msaa");
		if (!lua_isnil(L, -1))
			msaa = (int) luaL_checkinteger(L, -1);
		lua_pop(L, 1);

		lua_getfield(L, 3, "format");
		format = readFormat(L, -1);
		lua_pop(L, 1);

		lua_getfield(L, 3, "cameraMode");
		if (!lua_isnil(L, -1))
			cameraMode = readCameraMode(L, -1);
		lua_pop(L, 1);
	}

	Viewport *viewport = nullptr;
	luax_catchexcept(L, [&]() {
		viewport = new Viewport(width, height, msaa, format, cameraMode);
	});
	luax_pushtype(L, viewport);
	viewport->release();
	return 1;
}

int w_Viewport_getWidth(lua_State *L)
{
	lua_pushinteger(L, checkViewport(L, 1)->getWidth());
	return 1;
}

int w_Viewport_getHeight(lua_State *L)
{
	lua_pushinteger(L, checkViewport(L, 1)->getHeight());
	return 1;
}

int w_Viewport_setSize(lua_State *L)
{
	Viewport *viewport = checkViewport(L, 1);
	int width = (int) luaL_checkinteger(L, 2);
	int height = (int) luaL_checkinteger(L, 3);
	luax_catchexcept(L, [&]() { viewport->setSize(width, height); });
	lua_pushvalue(L, 1);
	return 1;
}

int w_Viewport_getCanvas(lua_State *L)
{
	luax_pushtype(L, checkViewport(L, 1)->getCanvas());
	return 1;
}

int w_Viewport_getCamera(lua_State *L)
{
	luax_pushtype(L, checkViewport(L, 1)->getCamera());
	return 1;
}

int w_Viewport_getCameraMode(lua_State *L)
{
	CameraMode mode = checkViewport(L, 1)->getCameraMode();
	lua_pushstring(L, mode == CameraMode::TOPLEFT ? "topleft" : "center");
	return 1;
}

int w_Viewport_push(lua_State *L)
{
	Viewport *viewport = checkViewport(L, 1);
	luax_catchexcept(L, [&]() { pushActiveViewport(L, viewport); });
	return 0;
}

int w_Viewport_pop(lua_State *L)
{
	Viewport *viewport = checkViewport(L, 1);
	luax_catchexcept(L, [&]() { popActiveViewport(L, viewport); });
	return 0;
}

int cameraIndex(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	const char *key = luaL_checkstring(L, 2);

	if (strcmp(key, "x") == 0)
		lua_pushnumber(L, camera->getX());
	else if (strcmp(key, "y") == 0)
		lua_pushnumber(L, camera->getY());
	else if (strcmp(key, "zoom") == 0)
		lua_pushnumber(L, camera->getZoom());
	else if (strcmp(key, "rotation") == 0)
		lua_pushnumber(L, camera->getRotation());
	else
	{
		lua_pushvalue(L, 2);
		lua_rawget(L, lua_upvalueindex(1));
	}

	return 1;
}

int cameraNewIndex(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	const char *key = luaL_checkstring(L, 2);
	double value = luaL_checknumber(L, 3);

	if (strcmp(key, "x") == 0)
		camera->setX(value);
	else if (strcmp(key, "y") == 0)
		camera->setY(value);
	else if (strcmp(key, "zoom") == 0)
		camera->setZoom(value);
	else if (strcmp(key, "rotation") == 0)
		camera->setRotation(value);
	else
		return luaL_error(L, "Camera has no field '%s'", key);

	return 0;
}

int w_Camera_getPosition(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	pushVec2(L, Vec2((double) camera->getX(), (double) camera->getY()));
	return 1;
}

int w_Camera_setPosition(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	if (isVec2(L, 2))
	{
		const Vec2 *pos = checkVec2(L, 2);
		camera->setPosition(pos->x, pos->y);
	}
	else
	{
		camera->setPosition(luaL_checknumber(L, 2), luaL_checknumber(L, 3));
	}
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_getZoom(lua_State *L)
{
	lua_pushnumber(L, checkCamera(L, 1)->getZoom());
	return 1;
}

int w_Camera_setZoom(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	luax_catchexcept(L, [&]() { camera->setZoom(luaL_checknumber(L, 2)); });
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_getRotation(lua_State *L)
{
	lua_pushnumber(L, checkCamera(L, 1)->getRotation());
	return 1;
}

int w_Camera_setRotation(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	luax_catchexcept(L, [&]() { camera->setRotation(luaL_checknumber(L, 2)); });
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_setLimits(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	double left = luaL_checknumber(L, 2);
	double top = luaL_checknumber(L, 3);
	double right = luaL_checknumber(L, 4);
	double bottom = luaL_checknumber(L, 5);
	luax_catchexcept(L, [&]() { camera->setLimits(left, top, right, bottom); });
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_clearLimits(lua_State *L)
{
	checkCamera(L, 1)->clearLimits();
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_getLimits(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	if (!camera->hasLimits())
	{
		lua_pushnil(L);
		return 1;
	}
	lua_pushnumber(L, camera->getLimitLeft());
	lua_pushnumber(L, camera->getLimitTop());
	lua_pushnumber(L, camera->getLimitRight());
	lua_pushnumber(L, camera->getLimitBottom());
	return 4;
}

int w_Camera_worldToViewport(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	Vector2 result;
	luax_catchexcept(L, [&]() {
		result = camera->worldToViewport(luaL_checknumber(L, 2), luaL_checknumber(L, 3));
	});
	pushVec2(L, Vec2((double) result.x, (double) result.y));
	return 1;
}

int w_Camera_viewportToWorld(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	Vector2 result;
	luax_catchexcept(L, [&]() {
		result = camera->viewportToWorld(luaL_checknumber(L, 2), luaL_checknumber(L, 3));
	});
	pushVec2(L, Vec2((double) result.x, (double) result.y));
	return 1;
}

int w_Camera_getTransform(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	math::Transform *transform = nullptr;
	luax_catchexcept(L, [&]() { transform = new math::Transform(camera->getMatrix()); });
	luax_pushtype(L, transform);
	transform->release();
	return 1;
}

int w_Camera_getInverseTransform(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	math::Transform *transform = nullptr;
	luax_catchexcept(L, [&]() { transform = new math::Transform(camera->getInverseMatrix()); });
	luax_pushtype(L, transform);
	transform->release();
	return 1;
}

int w_Camera_push(lua_State *L)
{
	Camera *camera = checkCamera(L, 1);
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		return luaL_error(L, "love.graphics must be created before pushing a camera");

	luax_catchexcept(L, [&]() {
		gfx->push(graphics::Graphics::STACK_TRANSFORM);
		gfx->applyTransform(camera->getMatrix());
	});
	return 0;
}

int w_Camera_pop(lua_State *L)
{
	checkCamera(L, 1);
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		return luaL_error(L, "love.graphics must be created before popping a camera");

	gfx->pop();
	return 0;
}

const luaL_Reg viewportFunctions[] = {
	{"getWidth", w_Viewport_getWidth},
	{"getHeight", w_Viewport_getHeight},
	{"setSize", w_Viewport_setSize},
	{"getCanvas", w_Viewport_getCanvas},
	{"getCamera", w_Viewport_getCamera},
	{"getCameraMode", w_Viewport_getCameraMode},
	{"push", w_Viewport_push},
	{"pop", w_Viewport_pop},
	{0, 0}
};

const luaL_Reg cameraFunctions[] = {
	{"getPosition", w_Camera_getPosition},
	{"setPosition", w_Camera_setPosition},
	{"getZoom", w_Camera_getZoom},
	{"setZoom", w_Camera_setZoom},
	{"getRotation", w_Camera_getRotation},
	{"setRotation", w_Camera_setRotation},
	{"setLimits", w_Camera_setLimits},
	{"clearLimits", w_Camera_clearLimits},
	{"getLimits", w_Camera_getLimits},
	{"worldToViewport", w_Camera_worldToViewport},
	{"viewportToWorld", w_Camera_viewportToWorld},
	{"getTransform", w_Camera_getTransform},
	{"getInverseTransform", w_Camera_getInverseTransform},
	{"push", w_Camera_push},
	{"pop", w_Camera_pop},
	{0, 0}
};

const luaL_Reg moduleFunctions[] = {
	{"new", w_new},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_viewport(lua_State *L)
{
	luax_register_type(L, &Viewport::type, viewportFunctions, nullptr);
	luax_register_type(L, &Camera::type, cameraFunctions, nullptr);

	initViewportState(L);

	// Camera exposes x, y, zoom and rotation as writable fields.
	luax_gettypemetatable(L, Camera::type);
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, cameraIndex, 1);
	lua_setfield(L, -2, "__index");
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, cameraNewIndex, 1);
	lua_setfield(L, -2, "__newindex");
	lua_pop(L, 1);

	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIdx = lua_gettop(L);
	luaL_setfuncs(L, moduleFunctions, 0);

	lua_pushvalue(L, moduleIdx);
	lua_setfield(L, lovexIndex, "viewport");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
