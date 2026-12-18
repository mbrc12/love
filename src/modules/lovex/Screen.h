#pragma once

#include "common/runtime.h"
#include "common/Matrix.h"

namespace love
{
namespace lovex
{

void initLovexRenderScreenManager(lua_State *L, int renderIdx);
bool getLovexRenderScreenManagerPointerTransform(lua_State *L, int idx, Matrix4 &out);

} // lovex
} // love
