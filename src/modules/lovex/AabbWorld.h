#pragma once

// LOVE
#include "common/runtime.h"
#include "common/Color.h"
#include "common/Matrix.h"
#include "common/Object.h"
#include "common/Reference.h"
#include "Aabb.h"

// STD
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace love
{

class Matrix4;
namespace graphics { class Graphics; }

namespace lovex
{

enum class Broadphase
{
	Grid,
	Bvh
};

class World;

struct DebugDrawColors
{
	Colorf grid = Colorf(0.25f, 0.75f, 1.0f, 0.25f);
	Colorf enabled = Colorf(0.2f, 1.0f, 0.4f, 0.9f);
	Colorf disabled = Colorf(0.6f, 0.6f, 0.6f, 0.5f);
	Colorf large = Colorf(1.0f, 0.6f, 0.1f, 0.9f);
	Colorf largeDisabled = Colorf(0.6f, 0.4f, 0.2f, 0.5f);
};

class Body : public Object
{
public:

	static love::Type type;

	Body(World *world, const Aabb &box, uint32_t layer, uint32_t mask, bool enabled);
	~Body() override;

	bool isDestroyed() const { return destroyed; }
	void destroy();

	World *getWorld() const { return world.get(); }

	const Aabb &getBox() const { return box; }

	void setBox(const Aabb &newBox);
	void setPosition(double x, double y);

	uint32_t getLayer() const { return layer; }
	uint32_t getMask() const { return mask; }
	void setLayer(uint32_t value) { layer = value; }
	void setMask(uint32_t value) { mask = value; }

	bool isEnabled() const { return enabled; }
	void setEnabled(bool value) { enabled = value; }

	void setUserdata(lua_State *L, int idx);
	void pushUserdata(lua_State *L);

	// Broadphase bookkeeping, driven by World.
	bool large = false;
	bool attached = false;
	uint32_t visitStamp = 0;
	uint64_t serial = 0;
	int bvhIndex = -1;
	std::vector<uint64_t> cellKeys;

private:

	friend class World;

	StrongRef<World> world;
	Aabb box;
	uint32_t layer = 1;
	uint32_t mask = 0xFFFFFFFFu;
	bool enabled = true;
	bool destroyed = false;
	Reference userdata;
};

class World : public Object
{
public:

	static love::Type type;

	World(Broadphase broadphase, int cellSize, int largeBodyMinCells, int longPathMinCells);
	~World() override;

	Body *newBody(const Aabb &box, uint32_t layer, uint32_t mask, bool enabled);

	void remove(Body *body);
	void clear();
	int getBodyCount() const { return (int) bodies.size(); }

	bool owns(const Body *body) const;

	struct Hit
	{
		Body *body = nullptr;
		double time = 0.0;
		double nx = 0.0, ny = 0.0;
	};

	struct SweepHit
	{
		Body *body = nullptr;
		double time = 0.0;
		double nx = 0.0, ny = 0.0;
		double x = 0.0, y = 0.0;
		double overlapX = 0.0, overlapY = 0.0;
		double overlapMinX = 0.0, overlapMaxX = 0.0;
		double overlapMinY = 0.0, overlapMaxY = 0.0;
		bool hasNormal = false;
		bool startedOverlapping = false;
	};

	// Non-mutating swept queries against the world. sweepBody uses the body's own
	// box and moving mask; sweep uses an arbitrary box and the supplied mask.
	// Both test the moving mask against other bodies' layers and return every
	// closed swept intersection in [0, 1], sorted by (time, creation serial).
	void sweepBody(Body *body, double dx, double dy, bool useMask, uint32_t mask,
		std::vector<SweepHit> &out);
	void sweep(const Aabb &box, double dx, double dy, uint32_t mask,
		std::vector<SweepHit> &out);

	void query(const Aabb &box, uint32_t mask, std::vector<Body *> &out);

	bool raycast(double ox, double oy, double dx, double dy, double limit, uint32_t mask, Hit &out);

	// Draws the occupied grid cells and every body box with love.graphics rectangles.
	// The optional transform applies on top of the current graphics transform.
	void debugDraw(graphics::Graphics *gfx, const Matrix4 *transform, const DebugDrawColors &colors);

private:

	friend class Body;

	struct BvhNode
	{
		Aabb aabb;
		int parent = -1;
		int child1 = -1;
		int child2 = -1;
		int height = -1;
		Body *body = nullptr;

		bool isLeaf() const { return child1 < 0; }
	};

	Broadphase broadphase;

	void sweepBox(const Aabb &box, double dx, double dy, uint32_t mask, const Body *ignore,
		std::vector<SweepHit> &out);

	void attach(Body *body);
	void detach(Body *body);
	void reindex(Body *body);
	void insertBody(Body *body);
	void removeFromGrid(Body *body);

	int cellSize;
	int largeBodyMinCells;
	int longPathMinCells;

	std::vector<Body *> bodies;
	uint64_t nextSerial = 1;
	std::vector<Body *> large;
	std::unordered_map<uint64_t, std::vector<Body *>> cells;

	uint32_t stamp = 0;
	std::vector<Body *> scratch;

	void beginQuery();
	bool visit(Body *body);
	void gather(const Aabb &box, std::vector<Body *> &out);

	// Dynamic AABB tree.
	std::vector<BvhNode> bvhNodes;
	std::vector<int> bvhFree;
	std::vector<int> bvhStack;
	int bvhRoot = -1;
	// Leaves keep a fat AABB so small moves do not reinsert every frame.
	double bvhFatMargin = 16.0;

	int bvhAllocate();
	void bvhRelease(int index);
	void bvhRefit(int index);
	void bvhRefitUp(int index);
	int bvhBalance(int index);
	int bvhFindBestSibling(const Aabb &leafAabb);
	void bvhInsertLeaf(Body *body);
	void bvhRemoveLeaf(Body *body);
	void bvhUpdateLeaf(Body *body);
	void bvhGather(const Aabb &box, std::vector<Body *> &out);
	void bvhGatherSwept(const Aabb &box, double dx, double dy, std::vector<Body *> &out);
	bool bvhRaycast(double ox, double oy, double dx, double dy, double limit, uint32_t mask, Hit &out);
};

} // lovex
} // love
