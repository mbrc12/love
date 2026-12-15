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

#include <cmath>
#include <cstddef>

namespace love
{
namespace lovex
{

// Shared arithmetic for every vector width. A specialization only stores the components
// and adds the operations that need named axes (cross products, bounds).
template <typename Derived, size_t N>
struct VecOps
{
	Derived &self() { return *static_cast<Derived *>(this); }
	const Derived &self() const { return *static_cast<const Derived *>(this); }

	double lengthSquared() const
	{
		const Derived &v = self();
		double sum = 0.0;
		for (size_t i = 0; i < N; i++)
			sum += v[i] * v[i];
		return sum;
	}

	double length() const { return std::sqrt(lengthSquared()); }

	double dot(const Derived &o) const
	{
		const Derived &v = self();
		double sum = 0.0;
		for (size_t i = 0; i < N; i++)
			sum += v[i] * o[i];
		return sum;
	}

	double distanceSquared(const Derived &o) const
	{
		const Derived &v = self();
		double sum = 0.0;
		for (size_t i = 0; i < N; i++)
		{
			double d = v[i] - o[i];
			sum += d * d;
		}
		return sum;
	}

	double distance(const Derived &o) const { return std::sqrt(distanceSquared(o)); }

	Derived operator+(const Derived &o) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] + o[i];
		return r;
	}

	Derived operator-(const Derived &o) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] - o[i];
		return r;
	}

	Derived operator-() const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = -v[i];
		return r;
	}

	Derived operator*(double s) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] * s;
		return r;
	}

	Derived operator/(double s) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] / s;
		return r;
	}

	Derived mulComponents(const Derived &o) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] * o[i];
		return r;
	}

	Derived divComponents(const Derived &o) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] / o[i];
		return r;
	}

	Derived &operator+=(const Derived &o)
	{
		Derived &v = self();
		for (size_t i = 0; i < N; i++)
			v[i] += o[i];
		return v;
	}

	Derived &operator-=(const Derived &o)
	{
		Derived &v = self();
		for (size_t i = 0; i < N; i++)
			v[i] -= o[i];
		return v;
	}

	Derived &operator*=(double s)
	{
		Derived &v = self();
		for (size_t i = 0; i < N; i++)
			v[i] *= s;
		return v;
	}

	Derived &addScaled(const Derived &o, double s)
	{
		Derived &v = self();
		for (size_t i = 0; i < N; i++)
			v[i] += o[i] * s;
		return v;
	}

	Derived normalized() const
	{
		const Derived &v = self();
		double len = v.length();
		if (len == 0.0)
			return Derived();
		return v * (1.0 / len);
	}

	Derived lerp(const Derived &o, double t) const
	{
		const Derived &v = self();
		Derived r;
		for (size_t i = 0; i < N; i++)
			r[i] = v[i] + (o[i] - v[i]) * t;
		return r;
	}

	Derived clampLength(double maxLength) const
	{
		const Derived &v = self();
		double len = v.length();
		if (maxLength < 0.0 || len <= maxLength || len == 0.0)
			return v;
		return v * (maxLength / len);
	}

	Derived project(const Derived &onto) const
	{
		const Derived &v = self();
		double denom = onto.lengthSquared();
		if (denom == 0.0)
			return Derived();
		return onto * (v.dot(onto) / denom);
	}

	Derived reflect(const Derived &normal) const
	{
		const Derived &v = self();
		double denom = normal.lengthSquared();
		if (denom == 0.0)
			return v;
		return v - normal * (2.0 * v.dot(normal) / denom);
	}

	bool equals(const Derived &o) const
	{
		const Derived &v = self();
		for (size_t i = 0; i < N; i++)
			if (v[i] != o[i])
				return false;
		return true;
	}
};

// Primary template: fixed-width storage for any N.
template <size_t N>
struct Vec : VecOps<Vec<N>, N>
{
	double v[N] {};

	double &operator[](size_t i) { return v[i]; }
	const double &operator[](size_t i) const { return v[i]; }
};

// Named field specializations for the widths the module exposes.
template <>
struct Vec<2> : VecOps<Vec<2>, 2>
{
	double x = 0.0, y = 0.0;

	Vec() = default;
	Vec(double x_, double y_) : x(x_), y(y_) {}

	double &operator[](size_t i) { return i == 0 ? x : y; }
	const double &operator[](size_t i) const { return i == 0 ? x : y; }

	double cross(const Vec<2> &o) const { return x * o.y - y * o.x; }

	double angle() const { return std::atan2(y, x); }

	Vec<2> perp() const { return Vec<2>(-y, x); }

	Vec<2> rotated(double radians) const
	{
		double c = std::cos(radians);
		double s = std::sin(radians);
		return Vec<2>(x * c - y * s, x * s + y * c);
	}

	Vec<2> &rotate(double radians)
	{
		double c = std::cos(radians);
		double s = std::sin(radians);
		double oldX = x;
		double oldY = y;
		x = oldX * c - oldY * s;
		y = oldX * s + oldY * c;
		return *this;
	}

	double angleTo(const Vec<2> &o) const
	{
		return std::atan2(cross(o), dot(o));
	}
};

template <>
struct Vec<3> : VecOps<Vec<3>, 3>
{
	double x = 0.0, y = 0.0, z = 0.0;

	Vec() = default;
	Vec(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

	double &operator[](size_t i) { return i == 0 ? x : (i == 1 ? y : z); }
	const double &operator[](size_t i) const { return i == 0 ? x : (i == 1 ? y : z); }

	Vec<3> cross(const Vec<3> &o) const
	{
		return Vec<3>(
			y * o.z - z * o.y,
			z * o.x - x * o.z,
			x * o.y - y * o.x
		);
	}
};

template <>
struct Vec<4> : VecOps<Vec<4>, 4>
{
	double x = 0.0, y = 0.0, z = 0.0, w = 0.0;

	Vec() = default;
	Vec(double x_, double y_, double z_, double w_) : x(x_), y(y_), z(z_), w(w_) {}

	double &operator[](size_t i)
	{
		double *fields[4] = {&x, &y, &z, &w};
		return *fields[i];
	}

	const double &operator[](size_t i) const
	{
		const double *fields[4] = {&x, &y, &z, &w};
		return *fields[i];
	}
};

using Vec2 = Vec<2>;
using Vec3 = Vec<3>;
using Vec4 = Vec<4>;

} // lovex
} // love
