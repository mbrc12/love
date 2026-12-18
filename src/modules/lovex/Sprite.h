#pragma once

#include "common/runtime.h"

namespace love
{
namespace graphics
{
class Graphics;
class Texture;
class Quad;
}

namespace lovex
{

struct SpriteDrawSettingsData
{
	double x = 0.0;
	double y = 0.0;
	double centerX = 0.5;
	double centerY = 0.5;
	double rotation = 0.0;
	double scaleX = 1.0;
	double scaleY = 1.0;
	bool flipX = false;
	bool flipY = false;
};

void initLovexGraphicsSprite(lua_State *L, int moduleIndex);
void applySpriteDrawSettings(lua_State *L, int idx, SpriteDrawSettingsData &settings, const char *context);
void drawSpriteQuad(graphics::Graphics *gfx, graphics::Texture *texture, graphics::Quad *quad,
	const SpriteDrawSettingsData &settings, double frameWidth, double frameHeight);

} // lovex
} // love
