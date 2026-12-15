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

#pragma once

#include "common/runtime.h"
#include "common/Matrix.h"
#include "common/Object.h"

#include <memory>

namespace love
{
namespace graphics
{
class Texture;
}

namespace lovex
{

class Viewport;

class Draw
{
public:

	Draw();
	~Draw();

	void begin(lua_State *L, graphics::Texture *composite, int layersIdx);
	void add(lua_State *L, const char *layerName, double z, int fnIdx);
	graphics::Texture *finish(lua_State *L);
	void abort();

	bool isActive() const;

	bool hasPointerLayer() const;
	Viewport *getPointerViewport() const;
	const Matrix4 &getPointerPlacement() const;
	const Matrix4 &getPointerPlacementInverse() const;

	static void validateLayers(lua_State *L, int layersIdx, int targetWidth, int targetHeight);
	static void inspectPointerLayer(lua_State *L, int layersIdx, int targetWidth, int targetHeight,
		StrongRef<Viewport> &viewport, bool &hasPointer, Matrix4 &placement, Matrix4 &placementInverse);

private:

	struct Impl;
	std::unique_ptr<Impl> impl;
};

void pushDraw(lua_State *L, const std::shared_ptr<Draw> &draw);

extern "C" int luaopen_lovex_draw(lua_State *L);

} // lovex
} // love
