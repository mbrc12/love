#pragma once

#include "Vec.h"

// STD
#include <algorithm>
#include <cmath>
#include <limits>

namespace love
{
namespace lovex
{

// Axis-aligned rectangle. Coordinates are top-left plus size; width and height are
// non-negative by construction.
struct Aabb
{
	double x = 0.0, y = 0.0, w = 0.0, h = 0.0;

	Aabb() = default;
	Aabb(double x_, double y_, double w_, double h_)
		: x(x_), y(y_), w(w_ < 0.0 ? 0.0 : w_), h(h_ < 0.0 ? 0.0 : h_)
	{
	}

	double minX() const { return x; }
	double minY() const { return y; }
	double maxX() const { return x + w; }
	double maxY() const { return y + h; }

	void setSize(double w_, double h_)
	{
		w = w_ < 0.0 ? 0.0 : w_;
		h = h_ < 0.0 ? 0.0 : h_;
	}

	// Inclusive: boxes that touch on an edge count as touching.
	bool intersects(const Aabb &o) const
	{
		return x <= o.x + o.w && o.x <= x + w && y <= o.y + o.h && o.y <= y + h;
	}

	// Strictly positive overlap area.
	bool overlaps(const Aabb &o) const
	{
		return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h;
	}

	bool containsPoint(double px, double py) const
	{
		return px >= x && px <= x + w && py >= y && py <= y + h;
	}

	bool containsBox(const Aabb &o) const
	{
		return o.x >= x && o.y >= y && o.x + o.w <= x + w && o.y + o.h <= y + h;
	}

	bool intersection(const Aabb &o, Aabb &out) const
	{
		double x1 = std::max(x, o.x);
		double y1 = std::max(y, o.y);
		double x2 = std::min(x + w, o.x + o.w);
		double y2 = std::min(y + h, o.y + o.h);
		if (x2 <= x1 || y2 <= y1)
			return false;
		out = Aabb(x1, y1, x2 - x1, y2 - y1);
		return true;
	}

	Aabb unionWith(const Aabb &o) const
	{
		double x1 = std::min(x, o.x);
		double y1 = std::min(y, o.y);
		double x2 = std::max(x + w, o.x + o.w);
		double y2 = std::max(y + h, o.y + o.h);
		return Aabb(x1, y1, x2 - x1, y2 - y1);
	}

	void closestPoint(double px, double py, double &ox, double &oy) const
	{
		ox = std::min(std::max(px, x), x + w);
		oy = std::min(std::max(py, y), y + h);
	}

	double distanceSquared(double px, double py) const
	{
		double cx, cy;
		closestPoint(px, py, cx, cy);
		double dx = px - cx;
		double dy = py - cy;
		return dx * dx + dy * dy;
	}

	// Expands the box to include a point.
	void includePoint(double px, double py)
	{
		if (px < x)
		{
			w += x - px;
			x = px;
		}
		else if (px > x + w)
		{
			w = px - x;
		}
		if (py < y)
		{
			h += y - py;
			y = py;
		}
		else if (py > y + h)
		{
			h = py - y;
		}
	}

	void includeBox(const Aabb &o)
	{
		*this = unionWith(o);
	}
};

inline Aabb aabbFromPoints(double ax, double ay, double bx, double by)
{
	double x1 = std::min(ax, bx);
	double y1 = std::min(ay, by);
	double x2 = std::max(ax, bx);
	double y2 = std::max(ay, by);
	return Aabb(x1, y1, x2 - x1, y2 - y1);
}

inline Aabb aabbFromCenter(double cx, double cy, double w, double h)
{
	if (w < 0.0) w = 0.0;
	if (h < 0.0) h = 0.0;
	return Aabb(cx - w * 0.5, cy - h * 0.5, w, h);
}

inline Aabb aabbFromVecs(const Vec2 &pos, const Vec2 &size)
{
	return Aabb(pos.x, pos.y, size.x, size.y);
}

// Swept AABB result. Coordinates of the moving box at the hit time are
// (moving.x + vx * time, moving.y + vy * time). Overlaps are non-negative
// interval intersection lengths at that time. hasNormal is false for corner
// contacts and started overlaps, where there is no unique face normal.
struct AabbSweepResult
{
	bool hit = false;
	bool hasNormal = false;
	bool startedOverlapping = false;
	double time = 0.0;
	double nx = 0.0;
	double ny = 0.0;
	double overlapX = 0.0;
	double overlapY = 0.0;
	double overlapMinX = 0.0;
	double overlapMaxX = 0.0;
	double overlapMinY = 0.0;
	double overlapMaxY = 0.0;
};

inline double aabbOverlapX(const Aabb &a, const Aabb &b)
{
	return std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
}

inline double aabbOverlapY(const Aabb &a, const Aabb &b)
{
	return std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
}

// Earliest time in [0, 1] at which the closed boxes intersect, including a
// touching or already-overlapping start at time 0. Returns false when no such
// time exists. A face normal is reported only for a unique face contact; corner
// contacts and started overlaps report no normal. overlapX/overlapY are the
// intersection lengths at the reported time (0 for a face boundary or corner).
inline bool aabbSweepDetailed(const Aabb &moving, const Aabb &stationary,
	double vx, double vy, AabbSweepResult &out)
{
	out = AabbSweepResult();

	// Closed intersection at t = 0: overlap or boundary contact.
	double ox0 = aabbOverlapX(moving, stationary);
	double oy0 = aabbOverlapY(moving, stationary);
	if (ox0 >= 0.0 && oy0 >= 0.0)
	{
		out.hit = true;
		out.time = 0.0;
		out.overlapX = std::max(0.0, ox0);
		out.overlapY = std::max(0.0, oy0);
		if (out.overlapX > 0.0)
		{
			out.overlapMinX = std::max(moving.x, stationary.x);
			out.overlapMaxX = std::min(moving.x + moving.w, stationary.x + stationary.w);
		}
		if (out.overlapY > 0.0)
		{
			out.overlapMinY = std::max(moving.y, stationary.y);
			out.overlapMaxY = std::min(moving.y + moving.h, stationary.y + stationary.h);
		}
		out.startedOverlapping = (ox0 > 0.0 && oy0 > 0.0);
		if (!out.startedOverlapping)
		{
			if (ox0 > 0.0 && oy0 <= 0.0)
			{
				double ac = moving.y + moving.h * 0.5;
				double bc = stationary.y + stationary.h * 0.5;
				out.hasNormal = true;
				out.nx = 0.0;
				out.ny = ac < bc ? -1.0 : 1.0;
			}
			else if (oy0 > 0.0 && ox0 <= 0.0)
			{
				double ac = moving.x + moving.w * 0.5;
				double bc = stationary.x + stationary.w * 0.5;
				out.hasNormal = true;
				out.nx = ac < bc ? -1.0 : 1.0;
				out.ny = 0.0;
			}
		}
		return true;
	}

	if (vx == 0.0 && vy == 0.0)
		return false;

	// Minkowski difference: grow the stationary box by the moving box and sweep
	// the moving box's top-left point through the resulting closed box.
	double ex1 = stationary.x - moving.w;
	double ex2 = stationary.x + stationary.w;
	double ey1 = stationary.y - moving.h;
	double ey2 = stationary.y + stationary.h;

	const double INF = std::numeric_limits<double>::infinity();
	double tEnterX = -INF, tEnterY = -INF;
	double tExitX = INF, tExitY = INF;
	double normalX = 0.0, normalY = 0.0;

	if (vx == 0.0)
	{
		if (moving.x < ex1 || moving.x > ex2)
			return false;
	}
	else
	{
		double t1 = (ex1 - moving.x) / vx;
		double t2 = (ex2 - moving.x) / vx;
		if (t1 > t2)
			std::swap(t1, t2);
		tEnterX = t1;
		tExitX = t2;
		normalX = vx > 0.0 ? -1.0 : 1.0;
	}

	if (vy == 0.0)
	{
		if (moving.y < ey1 || moving.y > ey2)
			return false;
	}
	else
	{
		double t1 = (ey1 - moving.y) / vy;
		double t2 = (ey2 - moving.y) / vy;
		if (t1 > t2)
			std::swap(t1, t2);
		tEnterY = t1;
		tExitY = t2;
		normalY = vy > 0.0 ? -1.0 : 1.0;
	}

	double tEnter = std::max(tEnterX, tEnterY);
	double tExit = std::min(tExitX, tExitY);
	if (tEnter > tExit || tExit < 0.0 || tEnter > 1.0)
		return false;
	if (tEnter < 0.0)
		tEnter = 0.0;

	double ax = moving.x + vx * tEnter;
	double ay = moving.y + vy * tEnter;
	Aabb at{ax, ay, moving.w, moving.h};
	double ox = aabbOverlapX(at, stationary);
	double oy = aabbOverlapY(at, stationary);

	out.hit = true;
	out.time = tEnter;
	out.overlapX = std::max(0.0, ox);
	out.overlapY = std::max(0.0, oy);
	if (out.overlapX > 0.0)
	{
		out.overlapMinX = std::max(ax, stationary.x);
		out.overlapMaxX = std::min(ax + moving.w, stationary.x + stationary.w);
	}
	if (out.overlapY > 0.0)
	{
		out.overlapMinY = std::max(ay, stationary.y);
		out.overlapMaxY = std::min(ay + moving.h, stationary.y + stationary.h);
	}

	// A unique face normal exists only when exactly one axis is the entering
	// axis and there is positive perpendicular overlap. Equal entry times are a
	// corner contact; if the perpendicular axis was already inside (entry time
	// lower), the face normal comes from the later axis.
	if (vx != 0.0 && vy != 0.0)
	{
		if (tEnterX > tEnterY && oy > 0.0)
		{
			out.hasNormal = true;
			out.nx = normalX;
			out.ny = 0.0;
		}
		else if (tEnterY > tEnterX && ox > 0.0)
		{
			out.hasNormal = true;
			out.nx = 0.0;
			out.ny = normalY;
		}
	}
	else if (vx != 0.0 && oy > 0.0 && tEnterY == -INF)
	{
		out.hasNormal = true;
		out.nx = normalX;
		out.ny = 0.0;
	}
	else if (vy != 0.0 && ox > 0.0 && tEnterX == -INF)
	{
		out.hasNormal = true;
		out.nx = 0.0;
		out.ny = normalY;
	}

	return true;
}

inline bool aabbSweep(const Aabb &moving, const Aabb &stationary, double vx, double vy,
	double &time, double &nx, double &ny)
{
	AabbSweepResult result;
	if (!aabbSweepDetailed(moving, stationary, vx, vy, result))
		return false;
	time = result.time;
	nx = result.nx;
	ny = result.ny;
	return true;
}

// Ray against an AABB. maxTime bounds the ray in units of the direction. The normal points
// back toward the ray origin; a ray that starts strictly inside returns time 0 and a zero
// normal.
inline bool aabbRaycast(const Aabb &box, double ox, double oy, double dx, double dy,
	double maxTime, double &time, double &nx, double &ny)
{
	if (ox > box.x && ox < box.x + box.w && oy > box.y && oy < box.y + box.h)
	{
		time = 0.0;
		nx = 0.0;
		ny = 0.0;
		return true;
	}

	if (dx == 0.0 && dy == 0.0)
		return false;

	const double INF = std::numeric_limits<double>::infinity();
	double tEnter = -INF;
	double tExit = INF;
	double entryX = 0.0, entryY = 0.0;

	if (dx == 0.0)
	{
		if (ox < box.x || ox > box.x + box.w)
			return false;
	}
	else
	{
		double t1 = (box.x - ox) / dx;
		double t2 = (box.x + box.w - ox) / dx;
		double axisNormal = dx > 0.0 ? -1.0 : 1.0;
		if (t1 > t2)
			std::swap(t1, t2);
		if (t1 > tEnter)
		{
			tEnter = t1;
			entryX = axisNormal;
			entryY = 0.0;
		}
		if (t2 < tExit)
			tExit = t2;
		if (tEnter > tExit)
			return false;
	}

	if (dy == 0.0)
	{
		if (oy < box.y || oy > box.y + box.h)
			return false;
	}
	else
	{
		double t1 = (box.y - oy) / dy;
		double t2 = (box.y + box.h - oy) / dy;
		double axisNormal = dy > 0.0 ? -1.0 : 1.0;
		if (t1 > t2)
			std::swap(t1, t2);
		if (t1 > tEnter)
		{
			tEnter = t1;
			entryX = 0.0;
			entryY = axisNormal;
		}
		if (t2 < tExit)
			tExit = t2;
		if (tEnter > tExit)
			return false;
	}

	if (tEnter > tExit || tExit < 0.0 || tEnter < 0.0 || tEnter > maxTime)
		return false;
	if (entryX == 0.0 && entryY == 0.0)
		return false;

	time = tEnter;
	nx = entryX;
	ny = entryY;
	return true;
}

} // lovex
} // love
