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

	void begin(graphics::Texture *composite);
	void add(lua_State *L, const char *layerName, double z, int fnIdx);

	void setLayersTable(lua_State *L, int idx);
	void pushLayers(lua_State *L) const;
	void updateLayers(lua_State *L);
	StrongRef<graphics::Texture> finish(lua_State *L);
	void abort();

	bool isActive() const;
	bool getPointerTransform(Matrix4 &out) const;

private:

	struct Impl;
	std::unique_ptr<Impl> impl;
};

void pushDraw(lua_State *L, const std::shared_ptr<Draw> &draw);

void initLovexRenderDraw(lua_State *L, int renderIdx);
bool getLovexRenderDrawPointerTransform(lua_State *L, int idx, Matrix4 &out);

} // lovex
} // love
