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

// LOVE
#include "common/Object.h"
#include "common/Matrix.h"
#include "common/Vector.h"
#include "common/pixelformat.h"
#include "graphics/Texture.h"
#include "common/runtime.h"

namespace love
{
namespace lovex
{

class Viewport;

enum class CameraMode
{
	CENTER,
	TOPLEFT
};

class Camera : public Object
{
public:

	static love::Type type;

	explicit Camera(Viewport *viewport);

	Viewport *getViewport() const { return viewport; }

	double getX() const { return x; }
	double getY() const { return y; }
	double getZoom() const { return zoom; }
	double getRotation() const { return rotation; }

	void setX(double value);
	void setY(double value);
	void setPosition(double x, double y);
	void setZoom(double value);
	void setRotation(double value);

	void setLimits(double left, double top, double right, double bottom);
	void clearLimits();
	bool hasLimits() const { return limited; }
	double getLimitLeft() const { return limitLeft; }
	double getLimitTop() const { return limitTop; }
	double getLimitRight() const { return limitRight; }
	double getLimitBottom() const { return limitBottom; }

	Vector2 worldToViewport(double x, double y) const;
	Vector2 viewportToWorld(double x, double y) const;

	Matrix4 getMatrix() const;
	Matrix4 getInverseMatrix() const;

private:

	friend class Viewport;

	void invalidate() { viewport = nullptr; }
	void invalidateMatrix() const;
	void clamp();

	Viewport *viewport;
	double x = 0.0;
	double y = 0.0;
	double zoom = 1.0;
	double rotation = 0.0;
	double cosRotation = 1.0;
	double sinRotation = 0.0;
	mutable Matrix4 cachedMatrix;
	mutable Matrix4 cachedInverseMatrix;
	mutable bool cachedMatrixValid = false;
	mutable bool cachedInverseMatrixValid = false;

	bool limited = false;
	double limitLeft = 0.0;
	double limitTop = 0.0;
	double limitRight = 0.0;
	double limitBottom = 0.0;
};

class Viewport : public Object
{
public:

	static love::Type type;

	Viewport(int width, int height, int msaa, PixelFormat format, CameraMode mode);
	~Viewport() override;

	int getWidth() const { return width; }
	int getHeight() const { return height; }
	int getMSAA() const { return msaa; }
	PixelFormat getFormat() const { return format; }
	CameraMode getCameraMode() const { return cameraMode; }

	void setSize(int width, int height);
	void ensureGraphics(graphics::Graphics *gfx);
	void addActive() { activeCount++; }
	void removeActive() { if (activeCount > 0) activeCount--; }

	Camera *getCamera() const { return camera.get(); }
	graphics::Texture *getCanvas() const { return canvas.get(); }

private:

	graphics::Texture *createCanvas() const;

	int width;
	int height;
	int msaa;
	PixelFormat format;
	CameraMode cameraMode;

	StrongRef<Camera> camera;
	StrongRef<graphics::Texture> canvas;
	int activeCount = 0;
	uint64_t graphicsGeneration = 0;
};

void initViewportState(lua_State *L);
void pushActiveViewport(lua_State *L, Viewport *viewport);
void popActiveViewport(lua_State *L, Viewport *viewport);
size_t getActiveViewportDepth(lua_State *L);
void truncateActiveViewportStack(lua_State *L, size_t depth);

} // lovex
} // love
