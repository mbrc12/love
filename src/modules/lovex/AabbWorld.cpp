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

#include "AabbWorld.h"
#include "graphics/Graphics.h"

// STD
#include <algorithm>
#include <cmath>
#include <limits>

namespace love
{
namespace lovex
{

love::Type World::type("AabbWorld", &Object::type);
love::Type Body::type("AabbBody", &Object::type);

namespace
{

inline uint64_t cellKey(int64_t cx, int64_t cy)
{
	return (uint64_t)(uint32_t)cx << 32 | (uint64_t)(uint32_t)cy;
}

// Cell range covered by a box, plus the cell count computed without enumerating.
inline double boxCells(const Aabb &box, int cellSize, int64_t &x1, int64_t &y1, int64_t &x2, int64_t &y2)
{
	double inv = 1.0 / (double) cellSize;
	x1 = (int64_t) std::floor(box.x * inv);
	y1 = (int64_t) std::floor(box.y * inv);
	x2 = (int64_t) std::floor((box.x + box.w) * inv);
	y2 = (int64_t) std::floor((box.y + box.h) * inv);
	if (x2 < x1) x2 = x1;
	if (y2 < y1) y2 = y1;
	return (double) (x2 - x1 + 1) * (double) (y2 - y1 + 1);
}

inline Aabb sweptBounds(const Aabb &box, double dx, double dy)
{
	double x1 = std::min(box.x, box.x + dx);
	double y1 = std::min(box.y, box.y + dy);
	double x2 = std::max(box.x + box.w, box.x + box.w + dx);
	double y2 = std::max(box.y + box.h, box.y + box.h + dy);
	return Aabb(x1, y1, x2 - x1, y2 - y1);
}

} // namespace

// --- Body ---------------------------------------------------------------------------------

Body::Body(World *world_, const Aabb &box_, uint32_t layer_, uint32_t mask_, bool enabled_)
	: world(world_), box(box_), layer(layer_), mask(mask_), enabled(enabled_)
{
}

Body::~Body()
{
	if (!destroyed)
	{
		destroyed = true;
		if (World *w = world.get())
			w->detach(this);
	}
}

void Body::destroy()
{
	if (destroyed)
		return;
	destroyed = true;
	if (World *w = world.get())
		w->detach(this);
	world.set(nullptr);
}

void Body::setBox(const Aabb &newBox)
{
	box = newBox;
	if (World *w = world.get())
		w->reindex(this);
}

void Body::setPosition(double x, double y)
{
	box.x = x;
	box.y = y;
	if (World *w = world.get())
		w->reindex(this);
}

void Body::setUserdata(lua_State *L, int idx)
{
	if (lua_isnil(L, idx))
	{
		userdata.unref();
		return;
	}
	lua_pushvalue(L, idx);
	userdata.ref(L);
}

void Body::pushUserdata(lua_State *L)
{
	userdata.push(L);
}

// --- World --------------------------------------------------------------------------------

World::World(int cellSize_, int largeBodyMinCells_, int longPathMinCells_)
	: cellSize(cellSize_), largeBodyMinCells(largeBodyMinCells_), longPathMinCells(longPathMinCells_)
{
}

World::~World()
{
	// A live body retains its world, so every body has already detached before this runs.
	bodies.clear();
	large.clear();
	cells.clear();
}

Body *World::newBody(const Aabb &box, uint32_t layer, uint32_t mask, bool enabled)
{
	Body *body = new Body(this, box, layer, mask, enabled);
	attach(body);
	return body;
}

bool World::owns(const Body *body) const
{
	if (body == nullptr || body->isDestroyed())
		return false;
	return std::find(bodies.begin(), bodies.end(), body) != bodies.end();
}

void World::attach(Body *body)
{
	body->attached = true;
	bodies.push_back(body);
	insertBody(body);
}

void World::remove(Body *body)
{
	if (body == nullptr)
		return;
	body->destroy();
}

void World::clear()
{
	std::vector<Body *> copy = bodies;
	for (Body *body : copy)
		body->destroy();
}

void World::detach(Body *body)
{
	if (!body->attached)
		return;
	removeFromGrid(body);
	auto it = std::find(bodies.begin(), bodies.end(), body);
	if (it != bodies.end())
		bodies.erase(it);
	body->attached = false;
}

void World::insertBody(Body *body)
{
	int64_t x1, y1, x2, y2;
	double count = boxCells(body->box, cellSize, x1, y1, x2, y2);
	if (count >= (double) largeBodyMinCells)
	{
		body->large = true;
		body->cellKeys.clear();
		large.push_back(body);
		return;
	}

	body->large = false;
	body->cellKeys.clear();
	for (int64_t cy = y1; cy <= y2; cy++)
	{
		for (int64_t cx = x1; cx <= x2; cx++)
		{
			uint64_t key = cellKey(cx, cy);
			cells[key].push_back(body);
			body->cellKeys.push_back(key);
		}
	}
}

void World::removeFromGrid(Body *body)
{
	if (body->large)
	{
		auto it = std::find(large.begin(), large.end(), body);
		if (it != large.end())
			large.erase(it);
		body->large = false;
		return;
	}

	for (uint64_t key : body->cellKeys)
	{
		auto it = cells.find(key);
		if (it == cells.end())
			continue;
		std::vector<Body *> &list = it->second;
		auto pos = std::find(list.begin(), list.end(), body);
		if (pos != list.end())
		{
			*pos = list.back();
			list.pop_back();
		}
		if (list.empty())
			cells.erase(it);
	}
	body->cellKeys.clear();
}

void World::reindex(Body *body)
{
	if (!body->attached)
		return;
	removeFromGrid(body);
	insertBody(body);
}

void World::beginQuery()
{
	stamp++;
	if (stamp == 0)
	{
		for (Body *body : bodies)
			body->visitStamp = 0;
		stamp = 1;
	}
}

bool World::visit(Body *body)
{
	if (body->visitStamp == stamp)
		return false;
	body->visitStamp = stamp;
	return true;
}

void World::gather(const Aabb &box, std::vector<Body *> &out)
{
	int64_t x1, y1, x2, y2;
	double count = boxCells(box, cellSize, x1, y1, x2, y2);

	if (count >= (double) longPathMinCells)
	{
		for (Body *body : bodies)
		{
			if (body->destroyed || !body->enabled)
				continue;
			if (visit(body))
				out.push_back(body);
		}
		return;
	}

	for (int64_t cy = y1; cy <= y2; cy++)
	{
		for (int64_t cx = x1; cx <= x2; cx++)
		{
			auto it = cells.find(cellKey(cx, cy));
			if (it == cells.end())
				continue;
			for (Body *body : it->second)
			{
				if (body->destroyed || !body->enabled)
					continue;
				if (visit(body))
					out.push_back(body);
			}
		}
	}

	for (Body *body : large)
	{
		if (body->destroyed || !body->enabled)
			continue;
		if (visit(body))
			out.push_back(body);
	}
}

World::MoveResult World::move(Body *body, double dx, double dy)
{
	MoveResult result;
	double startX = body->box.x;
	double startY = body->box.y;

	if (body->isDestroyed() || !body->attached)
		return result;

	double remX = dx;
	double remY = dy;
	bool movingEnabled = body->enabled;

	for (int iteration = 0; iteration < 8; iteration++)
	{
		if (remX == 0.0 && remY == 0.0)
			break;

		Aabb path = sweptBounds(body->box, remX, remY);
		beginQuery();
		scratch.clear();
		gather(path, scratch);

		bool found = false;
		double bestT = 2.0;
		double bestNx = 0.0, bestNy = 0.0;
		Body *bestBody = nullptr;

		if (movingEnabled)
		{
			for (Body *other : scratch)
			{
				if (other == body)
					continue;
				if ((body->mask & other->layer) == 0 || (other->mask & body->layer) == 0)
					continue;
				double t, nx, ny;
				if (!aabbSweep(body->box, other->box, remX, remY, t, nx, ny))
					continue;
				if (!found || t < bestT)
				{
					found = true;
					bestT = t;
					bestNx = nx;
					bestNy = ny;
					bestBody = other;
				}
			}
		}

		if (!found)
		{
			body->box.x += remX;
			body->box.y += remY;
			remX = remY = 0.0;
			break;
		}

		if (bestT == 0.0 && bestNx == 0.0 && bestNy == 0.0)
		{
			// Already overlapping: report the overlap and leave the body where it is.
			result.hits.push_back({bestBody, 0.0, 0.0, 0.0});
			remX = remY = 0.0;
			break;
		}

		body->box.x += remX * bestT;
		body->box.y += remY * bestT;
		result.hits.push_back({bestBody, bestT, bestNx, bestNy});

		double leftX = remX * (1.0 - bestT);
		double leftY = remY * (1.0 - bestT);
		double into = leftX * bestNx + leftY * bestNy;
		remX = leftX - bestNx * into;
		remY = leftY - bestNy * into;

		if (std::fabs(remX) < 1e-12) remX = 0.0;
		if (std::fabs(remY) < 1e-12) remY = 0.0;
	}

	if (body->box.x != startX || body->box.y != startY)
		reindex(body);

	result.movedX = body->box.x - startX;
	result.movedY = body->box.y - startY;
	return result;
}

void World::query(const Aabb &box, uint32_t mask, std::vector<Body *> &out)
{
	out.clear();
	beginQuery();
	scratch.clear();
	gather(box, scratch);
	for (Body *body : scratch)
	{
		if ((body->layer & mask) == 0)
			continue;
		if (box.intersects(body->box))
			out.push_back(body);
	}
}

bool World::raycast(double ox, double oy, double dx, double dy, double limit, uint32_t mask, Hit &out)
{
	double ex = ox + dx * limit;
	double ey = oy + dy * limit;
	Aabb path(std::min(ox, ex), std::min(oy, ey), std::fabs(ex - ox), std::fabs(ey - oy));

	beginQuery();
	scratch.clear();
	gather(path, scratch);

	bool found = false;
	double bestT = std::numeric_limits<double>::infinity();
	Body *bestBody = nullptr;
	double bestNx = 0.0, bestNy = 0.0;

	for (Body *body : scratch)
	{
		if ((body->layer & mask) == 0)
			continue;
		double t, nx, ny;
		if (!aabbRaycast(body->box, ox, oy, dx, dy, limit, t, nx, ny))
			continue;
		if (!found || t < bestT)
		{
			found = true;
			bestT = t;
			bestNx = nx;
			bestNy = ny;
			bestBody = body;
		}
	}

	if (!found)
		return false;

	out.body = bestBody;
	out.time = bestT;
	out.nx = bestNx;
	out.ny = bestNy;
	return true;
}

void World::debugDraw(graphics::Graphics *gfx, const Matrix4 *transform, const DebugDrawColors &colors)
{
	gfx->push(graphics::Graphics::STACK_ALL);
	if (transform != nullptr)
		gfx->applyTransform(*transform);
	gfx->setLineWidth(1.0f);

	// Occupied hull cells.
	gfx->setColor(colors.grid);
	for (const auto &entry : cells)
	{
		uint64_t key = entry.first;
		int32_t cx = (int32_t) (key >> 32);
		int32_t cy = (int32_t) (key & 0xFFFFFFFFu);
		float x = (float) ((double) cx * (double) cellSize);
		float y = (float) ((double) cy * (double) cellSize);
		gfx->rectangle(graphics::Graphics::DRAW_LINE, x, y, (float) cellSize, (float) cellSize);
	}

	// Bodies: small bodies in their enabled/disabled colour, large bodies in the large colour.
	for (Body *body : bodies)
	{
		if (body->destroyed)
			continue;
		if (body->large)
			gfx->setColor(body->enabled ? colors.large : colors.largeDisabled);
		else
			gfx->setColor(body->enabled ? colors.enabled : colors.disabled);
		gfx->rectangle(graphics::Graphics::DRAW_LINE,
			(float) body->box.x, (float) body->box.y,
			(float) body->box.w, (float) body->box.h);
	}

	gfx->pop();
}

} // lovex
} // love
