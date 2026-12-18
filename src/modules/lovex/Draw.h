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
