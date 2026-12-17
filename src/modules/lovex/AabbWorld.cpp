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
#include "common/Exception.h"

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
void validateBox(const Aabb &box, const char *context)
{
	if (!std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.w) || !std::isfinite(box.h))
		throw love::Exception("%s AABB coordinates must be finite", context);
	if (box.w < 0.0 || box.h < 0.0)
		throw love::Exception("%s AABB size must be non-negative", context);
}

inline double boxCells(const Aabb &box, int cellSize, int64_t &x1, int64_t &y1, int64_t &x2, int64_t &y2)
{
	validateBox(box, "grid");
	double inv = 1.0 / (double) cellSize;
	double fx1 = std::floor(box.x * inv);
	double fy1 = std::floor(box.y * inv);
	double fx2 = std::floor((box.x + box.w) * inv);
	double fy2 = std::floor((box.y + box.h) * inv);
	if (fx1 < (double) INT32_MIN || fx1 > (double) INT32_MAX ||
		fy1 < (double) INT32_MIN || fy1 > (double) INT32_MAX ||
		fx2 < (double) INT32_MIN || fx2 > (double) INT32_MAX ||
		fy2 < (double) INT32_MIN || fy2 > (double) INT32_MAX)
		throw love::Exception("AABB coordinates exceed the grid range");
	x1 = (int64_t) fx1;
	y1 = (int64_t) fy1;
	x2 = (int64_t) fx2;
	y2 = (int64_t) fy2;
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

inline double perimeter(const Aabb &box)
{
	return 2.0 * (box.w + box.h);
}

inline Aabb fatten(const Aabb &box, double margin)
{
	return Aabb(box.x - margin, box.y - margin, box.w + margin * 2.0, box.h + margin * 2.0);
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
	validateBox(newBox, "Body");
	box = newBox;
	if (World *w = world.get())
		w->reindex(this);
}

void Body::setPosition(double x, double y)
{
	if (!std::isfinite(x) || !std::isfinite(y))
		throw love::Exception("Body position must be finite");
	double oldX = box.x;
	double oldY = box.y;
	box.x = x;
	box.y = y;
	if (World *w = world.get())
	{
		try
		{
			w->reindex(this);
		}
		catch (...)
		{
			box.x = oldX;
			box.y = oldY;
			throw;
		}
	}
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

World::World(Broadphase broadphase_, int cellSize_, int largeBodyMinCells_, int longPathMinCells_)
	: broadphase(broadphase_), cellSize(cellSize_), largeBodyMinCells(largeBodyMinCells_), longPathMinCells(longPathMinCells_)
{
}

World::~World()
{
	// A live body retains its world, so every body has already detached before this runs.
	bodies.clear();
	large.clear();
	cells.clear();
	bvhNodes.clear();
	bvhFree.clear();
	bvhStack.clear();
}

Body *World::newBody(const Aabb &box, uint32_t layer, uint32_t mask, bool enabled)
{
	validateBox(box, "newBody");
	Body *body = new Body(this, box, layer, mask, enabled);
	body->serial = nextSerial++;
	attach(body);
	return body;
}

bool World::owns(const Body *body) const
{
	return body != nullptr
		&& !body->isDestroyed()
		&& body->attached
		&& body->getWorld() == this;
}

void World::attach(Body *body)
{
	body->attached = true;
	bodies.push_back(body);
	if (broadphase == Broadphase::Grid)
		insertBody(body);
	else
		bvhInsertLeaf(body);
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
	if (broadphase == Broadphase::Grid)
		removeFromGrid(body);
	else
		bvhRemoveLeaf(body);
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
	if (broadphase == Broadphase::Grid)
	{
		int64_t x1, y1, x2, y2;
		double count = boxCells(body->box, cellSize, x1, y1, x2, y2);
		bool large = count >= (double) largeBodyMinCells;

		if (large && body->large)
			return;

		if (!large && !body->large)
		{
			size_t expected = static_cast<size_t>(x2 - x1 + 1) * static_cast<size_t>(y2 - y1 + 1);
			if (body->cellKeys.size() == expected)
			{
				bool same = true;
				size_t index = 0;
				for (int64_t cy = y1; cy <= y2 && same; cy++)
				{
					for (int64_t cx = x1; cx <= x2; cx++)
					{
						if (body->cellKeys[index++] != cellKey(cx, cy))
						{
							same = false;
							break;
						}
					}
				}
				if (same)
					return;
			}
		}

		removeFromGrid(body);
		insertBody(body);
	}
	else
	{
		bvhUpdateLeaf(body);
	}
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

int World::bvhAllocate()
{
	int index;
	if (!bvhFree.empty())
	{
		index = bvhFree.back();
		bvhFree.pop_back();
	}
	else
	{
		index = (int) bvhNodes.size();
		bvhNodes.emplace_back();
	}

	BvhNode &node = bvhNodes[index];
	node.aabb = Aabb();
	node.parent = -1;
	node.child1 = -1;
	node.child2 = -1;
	node.height = 0;
	node.body = nullptr;
	return index;
}

void World::bvhRelease(int index)
{
	BvhNode &node = bvhNodes[index];
	node.aabb = Aabb();
	node.parent = -1;
	node.child1 = -1;
	node.child2 = -1;
	node.height = -1;
	node.body = nullptr;
	bvhFree.push_back(index);
}

void World::bvhRefit(int index)
{
	BvhNode &node = bvhNodes[index];
	if (node.isLeaf() || node.height < 0)
		return;

	const BvhNode &left = bvhNodes[node.child1];
	const BvhNode &right = bvhNodes[node.child2];
	node.aabb = left.aabb.unionWith(right.aabb);
	node.height = 1 + std::max(left.height, right.height);
}

int World::bvhBalance(int iA)
{
	BvhNode &a = bvhNodes[iA];
	if (a.isLeaf() || a.height < 2)
		return iA;

	int iB = a.child1;
	int iC = a.child2;
	int balance = bvhNodes[iC].height - bvhNodes[iB].height;

	if (balance > 1)
	{
		int iF = bvhNodes[iC].child1;
		int iG = bvhNodes[iC].child2;
		int iOldParent = a.parent;

		bvhNodes[iC].child1 = iA;
		bvhNodes[iC].parent = iOldParent;
		a.parent = iC;

		if (iOldParent >= 0)
		{
			if (bvhNodes[iOldParent].child1 == iA)
				bvhNodes[iOldParent].child1 = iC;
			else
				bvhNodes[iOldParent].child2 = iC;
		}
		else
		{
			bvhRoot = iC;
		}

		if (bvhNodes[iF].height > bvhNodes[iG].height)
		{
			bvhNodes[iC].child2 = iF;
			a.child2 = iG;
			bvhNodes[iG].parent = iA;

			a.aabb = bvhNodes[iB].aabb.unionWith(bvhNodes[iG].aabb);
			bvhNodes[iC].aabb = a.aabb.unionWith(bvhNodes[iF].aabb);
			a.height = 1 + std::max(bvhNodes[iB].height, bvhNodes[iG].height);
			bvhNodes[iC].height = 1 + std::max(a.height, bvhNodes[iF].height);
		}
		else
		{
			bvhNodes[iC].child2 = iG;
			a.child2 = iF;
			bvhNodes[iF].parent = iA;

			a.aabb = bvhNodes[iB].aabb.unionWith(bvhNodes[iF].aabb);
			bvhNodes[iC].aabb = a.aabb.unionWith(bvhNodes[iG].aabb);
			a.height = 1 + std::max(bvhNodes[iB].height, bvhNodes[iF].height);
			bvhNodes[iC].height = 1 + std::max(a.height, bvhNodes[iG].height);
		}

		return iC;
	}

	if (balance < -1)
	{
		int iD = bvhNodes[iB].child1;
		int iE = bvhNodes[iB].child2;
		int iOldParent = a.parent;

		bvhNodes[iB].child1 = iA;
		bvhNodes[iB].parent = iOldParent;
		a.parent = iB;

		if (iOldParent >= 0)
		{
			if (bvhNodes[iOldParent].child1 == iA)
				bvhNodes[iOldParent].child1 = iB;
			else
				bvhNodes[iOldParent].child2 = iB;
		}
		else
		{
			bvhRoot = iB;
		}

		if (bvhNodes[iD].height > bvhNodes[iE].height)
		{
			bvhNodes[iB].child2 = iD;
			a.child1 = iE;
			bvhNodes[iE].parent = iA;

			a.aabb = bvhNodes[iE].aabb.unionWith(bvhNodes[iC].aabb);
			bvhNodes[iB].aabb = a.aabb.unionWith(bvhNodes[iD].aabb);
			a.height = 1 + std::max(bvhNodes[iE].height, bvhNodes[iC].height);
			bvhNodes[iB].height = 1 + std::max(a.height, bvhNodes[iD].height);
		}
		else
		{
			bvhNodes[iB].child2 = iE;
			a.child1 = iD;
			bvhNodes[iD].parent = iA;

			a.aabb = bvhNodes[iD].aabb.unionWith(bvhNodes[iC].aabb);
			bvhNodes[iB].aabb = a.aabb.unionWith(bvhNodes[iE].aabb);
			a.height = 1 + std::max(bvhNodes[iD].height, bvhNodes[iC].height);
			bvhNodes[iB].height = 1 + std::max(a.height, bvhNodes[iE].height);
		}

		return iB;
	}

	return iA;
}

void World::bvhRefitUp(int index)
{
	while (index >= 0)
	{
		index = bvhBalance(index);
		bvhRefit(index);
		index = bvhNodes[index].parent;
	}
}

int World::bvhFindBestSibling(const Aabb &leafAabb)
{
	int index = bvhRoot;
	while (index >= 0)
	{
		const BvhNode &node = bvhNodes[index];
		if (node.isLeaf())
			break;

		double area = perimeter(node.aabb);
		double combinedArea = perimeter(node.aabb.unionWith(leafAabb));
		double directCost = 2.0 * combinedArea;
		double inheritCost = 2.0 * (combinedArea - area);

		int child1 = node.child1;
		int child2 = node.child2;
		double newArea1 = perimeter(bvhNodes[child1].aabb.unionWith(leafAabb));
		double newArea2 = perimeter(bvhNodes[child2].aabb.unionWith(leafAabb));
		double cost1 = (bvhNodes[child1].isLeaf() ? newArea1 : newArea1 - perimeter(bvhNodes[child1].aabb)) + inheritCost;
		double cost2 = (bvhNodes[child2].isLeaf() ? newArea2 : newArea2 - perimeter(bvhNodes[child2].aabb)) + inheritCost;

		if (directCost < cost1 && directCost < cost2)
			break;

		index = cost1 < cost2 ? child1 : child2;
	}
	return index;
}

void World::bvhInsertLeaf(Body *body)
{
	int leaf = bvhAllocate();
	bvhNodes[leaf].aabb = fatten(body->box, bvhFatMargin);
	bvhNodes[leaf].body = body;
	bvhNodes[leaf].height = 0;
	body->bvhIndex = leaf;

	if (bvhRoot < 0)
	{
		bvhNodes[leaf].parent = -1;
		bvhRoot = leaf;
		return;
	}

	int sibling = bvhFindBestSibling(bvhNodes[leaf].aabb);
	int oldParent = bvhNodes[sibling].parent;
	int newParent = bvhAllocate();

	// bvhAllocate may reallocate the node vector, so index everything here.
	const Aabb leafAabb = bvhNodes[leaf].aabb;
	bvhNodes[newParent].aabb = bvhNodes[sibling].aabb.unionWith(leafAabb);
	bvhNodes[newParent].height = bvhNodes[sibling].height + 1;
	bvhNodes[newParent].child1 = sibling;
	bvhNodes[newParent].child2 = leaf;
	bvhNodes[newParent].parent = oldParent;

	bvhNodes[sibling].parent = newParent;
	bvhNodes[leaf].parent = newParent;

	if (oldParent >= 0)
	{
		if (bvhNodes[oldParent].child1 == sibling)
			bvhNodes[oldParent].child1 = newParent;
		else
			bvhNodes[oldParent].child2 = newParent;
	}
	else
	{
		bvhRoot = newParent;
	}

	bvhRefitUp(newParent);
}

void World::bvhRemoveLeaf(Body *body)
{
	int leaf = body->bvhIndex;
	if (leaf < 0)
		return;

	body->bvhIndex = -1;

	if (leaf == bvhRoot)
	{
		bvhRoot = -1;
		bvhRelease(leaf);
		return;
	}

	int parent = bvhNodes[leaf].parent;
	int grandParent = bvhNodes[parent].parent;
	int sibling = bvhNodes[parent].child1 == leaf ? bvhNodes[parent].child2 : bvhNodes[parent].child1;

	if (grandParent >= 0)
	{
		if (bvhNodes[grandParent].child1 == parent)
			bvhNodes[grandParent].child1 = sibling;
		else
			bvhNodes[grandParent].child2 = sibling;
		bvhNodes[sibling].parent = grandParent;
		bvhRelease(parent);
		bvhRelease(leaf);
		bvhRefitUp(grandParent);
	}
	else
	{
		bvhRoot = sibling;
		bvhNodes[sibling].parent = -1;
		bvhRelease(parent);
		bvhRelease(leaf);
	}
}

void World::bvhUpdateLeaf(Body *body)
{
	int index = body->bvhIndex;
	if (index < 0)
		return;

	if (bvhNodes[index].aabb.containsBox(body->box))
		return;

	bvhRemoveLeaf(body);
	bvhInsertLeaf(body);
}

void World::bvhGather(const Aabb &box, std::vector<Body *> &out)
{
	if (bvhRoot < 0)
		return;

	bvhStack.clear();
	bvhStack.push_back(bvhRoot);
	while (!bvhStack.empty())
	{
		int index = bvhStack.back();
		bvhStack.pop_back();
		BvhNode &node = bvhNodes[index];
		if (!node.aabb.intersects(box))
			continue;

		if (node.isLeaf())
		{
			Body *body = node.body;
			if (body != nullptr && !body->destroyed && body->enabled && visit(body))
				out.push_back(body);
		}
		else
		{
			bvhStack.push_back(node.child1);
			bvhStack.push_back(node.child2);
		}
	}
}

void World::bvhGatherSwept(const Aabb &box, double dx, double dy, std::vector<Body *> &out)
{
	if (bvhRoot < 0)
		return;

	bvhStack.clear();
	bvhStack.push_back(bvhRoot);
	while (!bvhStack.empty())
	{
		int index = bvhStack.back();
		bvhStack.pop_back();
		BvhNode &node = bvhNodes[index];

		double t, nx, ny;
		if (!aabbSweep(box, node.aabb, dx, dy, t, nx, ny))
			continue;

		if (node.isLeaf())
		{
			Body *body = node.body;
			if (body != nullptr && !body->destroyed && body->enabled && visit(body))
				out.push_back(body);
		}
		else
		{
			bvhStack.push_back(node.child1);
			bvhStack.push_back(node.child2);
		}
	}
}

bool World::bvhRaycast(double ox, double oy, double dx, double dy, double limit, uint32_t mask, Hit &out)
{
	if (bvhRoot < 0)
		return false;

	bool found = false;
	double bestT = std::numeric_limits<double>::infinity();
	Body *bestBody = nullptr;
	double bestNx = 0.0, bestNy = 0.0;

	bvhStack.clear();
	bvhStack.push_back(bvhRoot);
	while (!bvhStack.empty())
	{
		int index = bvhStack.back();
		bvhStack.pop_back();
		BvhNode &node = bvhNodes[index];

		double nt, nnx, nny;
		if (!aabbRaycast(node.aabb, ox, oy, dx, dy, limit, nt, nnx, nny))
			continue;
		if (found && nt > bestT)
			continue;

		if (node.isLeaf())
		{
			Body *body = node.body;
			if (body == nullptr || body->destroyed || !body->enabled || (body->layer & mask) == 0)
				continue;

			double t, nx, ny;
			if (!aabbRaycast(body->box, ox, oy, dx, dy, limit, t, nx, ny))
				continue;
			if (!found || t < bestT || (t == bestT && body->serial < bestBody->serial))
			{
				found = true;
				bestT = t;
				bestNx = nx;
				bestNy = ny;
				bestBody = body;
			}
		}
		else
		{
			bvhStack.push_back(node.child2);
			bvhStack.push_back(node.child1);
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

World::MoveResult World::move(Body *body, double dx, double dy, bool slide)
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

		beginQuery();
		scratch.clear();
		if (broadphase == Broadphase::Grid)
			gather(sweptBounds(body->box, remX, remY), scratch);
		else
			bvhGatherSwept(body->box, remX, remY, scratch);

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
				if (body->box.overlaps(other->box))
				{
					double bx = body->box.x + body->box.w * 0.5;
					double by = body->box.y + body->box.h * 0.5;
					double ox = other->box.x + other->box.w * 0.5;
					double oy = other->box.y + other->box.h * 0.5;
					if (remX * (ox - bx) + remY * (oy - by) <= 0.0)
						continue;
				}
				double t, nx, ny;
				if (!aabbSweep(body->box, other->box, remX, remY, t, nx, ny))
					continue;
				if (!found || t < bestT || (t == bestT && other->serial < bestBody->serial))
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

		if (!slide)
		{
			remX = remY = 0.0;
			break;
		}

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

void World::queryBody(Body *body, double dx, double dy, bool useMask, uint32_t mask,
	std::vector<SweepHit> &out)
{
	out.clear();
	if (body->isDestroyed() || !body->attached || !body->enabled)
		return;

	uint32_t movingMask = useMask ? mask : body->mask;

	beginQuery();
	scratch.clear();
	if (broadphase == Broadphase::Grid)
		gather(sweptBounds(body->box, dx, dy), scratch);
	else
		bvhGatherSwept(body->box, dx, dy, scratch);

	for (Body *other : scratch)
	{
		if (other == body || other->destroyed || !other->enabled)
			continue;
		if ((movingMask & other->layer) == 0)
			continue;

		double t, nx, ny;
		if (!aabbSweep(body->box, other->box, dx, dy, t, nx, ny))
			continue;

		bool intersect = t == 0.0 && nx == 0.0 && ny == 0.0;
		double px = body->box.x;
		double py = body->box.y;
		if (!intersect)
		{
			if (nx < 0.0)
				px = other->box.x - body->box.w;
			else if (nx > 0.0)
				px = other->box.x + other->box.w;
			else
				px = body->box.x + dx * t;

			if (ny < 0.0)
				py = other->box.y - body->box.h;
			else if (ny > 0.0)
				py = other->box.y + other->box.h;
			else
				py = body->box.y + dy * t;
		}

		out.push_back({other, t, nx, ny, px, py, intersect});
	}

	std::sort(out.begin(), out.end(), [](const SweepHit &a, const SweepHit &b)
	{
		if (a.time != b.time)
			return a.time < b.time;
		return a.body->serial < b.body->serial;
	});
}

void World::query(const Aabb &box, uint32_t mask, std::vector<Body *> &out)
{
	out.clear();
	beginQuery();
	scratch.clear();
	if (broadphase == Broadphase::Grid)
		gather(box, scratch);
	else
		bvhGather(box, scratch);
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
	if (broadphase == Broadphase::Bvh)
		return bvhRaycast(ox, oy, dx, dy, limit, mask, out);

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
		if (!found || t < bestT || (t == bestT && body->serial < bestBody->serial))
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
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before AabbWorld:debugDraw");
	gfx->push(graphics::Graphics::STACK_ALL);
	bool pushed = true;
	try
	{
	if (transform != nullptr)
		gfx->applyTransform(*transform);
	gfx->setLineWidth(1.0f);

	gfx->setColor(colors.grid);
	if (broadphase == Broadphase::Grid)
	{
		// Occupied hull cells.
		for (const auto &entry : cells)
		{
			uint64_t key = entry.first;
			int32_t cx = (int32_t) (key >> 32);
			int32_t cy = (int32_t) (key & 0xFFFFFFFFu);
			float x = (float) ((double) cx * (double) cellSize);
			float y = (float) ((double) cy * (double) cellSize);
			gfx->rectangle(graphics::Graphics::DRAW_LINE, x, y, (float) cellSize, (float) cellSize);
		}
	}
	else
	{
		// Internal BVH node bounds, not leaf fat boxes.
		for (const BvhNode &node : bvhNodes)
		{
			if (node.height < 0 || node.isLeaf())
				continue;
			gfx->rectangle(graphics::Graphics::DRAW_LINE,
				(float) node.aabb.x, (float) node.aabb.y,
				(float) node.aabb.w, (float) node.aabb.h);
		}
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
	pushed = false;
	}
	catch (...)
	{
		if (pushed)
			gfx->pop();
		throw;
	}
}

} // lovex
} // love
