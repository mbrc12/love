#include "Math.h"
#include "LuaProtect.h"
#include "common/Exception.h"
#include "math/Transform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>

namespace love
{
namespace love3d
{

namespace
{

constexpr const char *MAT4_MT = "love3d.math.Mat4";
constexpr uint32_t MAT4_MAGIC = 0x4d413434u;

struct Mat4User
{
	Matrix4 m;
	uint32_t magic = MAT4_MAGIC;
};

void pushMat4Raw(lua_State *L, const Matrix4 &m)
{
	Mat4User *user = static_cast<Mat4User *>(lua_newuserdatauv(L, sizeof(Mat4User), 0));
	user->m = m;
	user->magic = MAT4_MAGIC;
	luaL_setmetatable(L, MAT4_MT);
}

double requireFinite(lua_State *L, int idx, const char *what)
{
	double value = luaL_checknumber(L, idx);
	if (!std::isfinite(value))
		throw love::Exception("%s must be a finite number", what);
	return value;
}

bool tableVec3(lua_State *L, int idx, lovex::Vec3 &out)
{
	idx = lua_absindex(L, idx);
	if (lua_type(L, idx) != LUA_TTABLE)
		return false;

	lua_getfield(L, idx, "x");
	lua_getfield(L, idx, "y");
	lua_getfield(L, idx, "z");
	bool hasFields = lua_type(L, -3) == LUA_TNUMBER
		&& lua_type(L, -2) == LUA_TNUMBER
		&& lua_type(L, -1) == LUA_TNUMBER;
	if (hasFields)
	{
		double x = lua_tonumber(L, -3);
		double y = lua_tonumber(L, -2);
		double z = lua_tonumber(L, -1);
		lua_pop(L, 3);
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
			throw love::Exception("vector components must be finite numbers");
		out = lovex::Vec3(x, y, z);
		return true;
	}
	lua_pop(L, 3);

	lua_rawgeti(L, idx, 1);
	lua_rawgeti(L, idx, 2);
	lua_rawgeti(L, idx, 3);
	if (lua_type(L, -3) != LUA_TNUMBER || lua_type(L, -2) != LUA_TNUMBER
		|| lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 3);
		return false;
	}
	double x = lua_tonumber(L, -3);
	double y = lua_tonumber(L, -2);
	double z = lua_tonumber(L, -1);
	lua_pop(L, 3);
	if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
		throw love::Exception("vector components must be finite numbers");
	out = lovex::Vec3(x, y, z);
	return true;
}

int w_identity(lua_State *L)
{
	pushMat4Raw(L, Matrix4());
	return 1;
}

int w_translation(lua_State *L)
{
	lovex::Vec3 v;
	readVec3Args(L, 1, v, "Mat4.translation");
	Matrix4 m;
	m.setColumn(3, Vector4((float) v.x, (float) v.y, (float) v.z, 1.0f));
	pushMat4Raw(L, m);
	return 1;
}

int w_scale(lua_State *L)
{
	double sx = 1.0, sy = 1.0, sz = 1.0;
	if (lua_gettop(L) == 1)
	{
		sx = sy = sz = requireFinite(L, 1, "Mat4.scale scale");
	}
	else
	{
		sx = requireFinite(L, 1, "Mat4.scale x");
		sy = requireFinite(L, 2, "Mat4.scale y");
		sz = requireFinite(L, 3, "Mat4.scale z");
	}
	Matrix4 m;
	m.setColumn(0, Vector4((float) sx, 0.0f, 0.0f, 0.0f));
	m.setColumn(1, Vector4(0.0f, (float) sy, 0.0f, 0.0f));
	m.setColumn(2, Vector4(0.0f, 0.0f, (float) sz, 0.0f));
	pushMat4Raw(L, m);
	return 1;
}

int w_rotationX(lua_State *L)
{
	double a = requireFinite(L, 1, "Mat4.rotationX angle");
	float c = (float) std::cos(a);
	float s = (float) std::sin(a);
	Matrix4 m;
	m.setColumn(1, Vector4(0.0f, c, s, 0.0f));
	m.setColumn(2, Vector4(0.0f, -s, c, 0.0f));
	pushMat4Raw(L, m);
	return 1;
}

int w_rotationY(lua_State *L)
{
	double a = requireFinite(L, 1, "Mat4.rotationY angle");
	float c = (float) std::cos(a);
	float s = (float) std::sin(a);
	Matrix4 m;
	m.setColumn(0, Vector4(c, 0.0f, -s, 0.0f));
	m.setColumn(2, Vector4(s, 0.0f, c, 0.0f));
	pushMat4Raw(L, m);
	return 1;
}

int w_rotationZ(lua_State *L)
{
	double a = requireFinite(L, 1, "Mat4.rotationZ angle");
	float c = (float) std::cos(a);
	float s = (float) std::sin(a);
	Matrix4 m;
	m.setColumn(0, Vector4(c, s, 0.0f, 0.0f));
	m.setColumn(1, Vector4(-s, c, 0.0f, 0.0f));
	pushMat4Raw(L, m);
	return 1;
}

int w_axisAngle(lua_State *L)
{
	lovex::Vec3 axis;
	readVec3(L, 1, axis, "Mat4.axisAngle axis");
	double angle = requireFinite(L, 2, "Mat4.axisAngle angle");
	double len = axis.length();
	if (len <= 1e-12)
		throw love::Exception("Mat4.axisAngle axis must be non-zero");
	double x = axis.x / len, y = axis.y / len, z = axis.z / len;
	double c = std::cos(angle), s = std::sin(angle), t = 1.0 - c;
	Matrix4 m;
	m.setColumn(0, Vector4((float) (t * x * x + c), (float) (t * x * y + s * z), (float) (t * x * z - s * y), 0.0f));
	m.setColumn(1, Vector4((float) (t * x * y - s * z), (float) (t * y * y + c), (float) (t * y * z + s * x), 0.0f));
	m.setColumn(2, Vector4((float) (t * x * z + s * y), (float) (t * y * z - s * x), (float) (t * z * z + c), 0.0f));
	pushMat4Raw(L, m);
	return 1;
}

int w_perspective(lua_State *L)
{
	double fov = requireFinite(L, 1, "Mat4.perspective fov");
	double aspect = requireFinite(L, 2, "Mat4.perspective aspect");
	double nearClip = requireFinite(L, 3, "Mat4.perspective near");
	double farClip = requireFinite(L, 4, "Mat4.perspective far");
	validatePerspective(fov, aspect, nearClip, farClip);
	pushMat4Raw(L, Matrix4::perspective((float) fov, (float) aspect, (float) nearClip, (float) farClip));
	return 1;
}

int w_orthographic(lua_State *L)
{
	double left = requireFinite(L, 1, "Mat4.orthographic left");
	double right = requireFinite(L, 2, "Mat4.orthographic right");
	double bottom = requireFinite(L, 3, "Mat4.orthographic bottom");
	double top = requireFinite(L, 4, "Mat4.orthographic top");
	double nearClip = requireFinite(L, 5, "Mat4.orthographic near");
	double farClip = requireFinite(L, 6, "Mat4.orthographic far");
	validateOrthographic(left, right, bottom, top, nearClip, farClip);
	pushMat4Raw(L, Matrix4::ortho((float) left, (float) right, (float) bottom, (float) top,
		(float) nearClip, (float) farClip));
	return 1;
}

int w_lookAt(lua_State *L)
{
	lovex::Vec3 eye, target, up;
	readVec3(L, 1, eye, "Mat4.lookAt eye");
	readVec3(L, 2, target, "Mat4.lookAt target");
	readVec3(L, 3, up, "Mat4.lookAt up");
	pushMat4Raw(L, makeLookAt(eye, target, up));
	return 1;
}

int w_Mat4_clone(lua_State *L)
{
	pushMat4Raw(L, checkMat4(L, 1));
	return 1;
}

int w_Mat4_inverse(lua_State *L)
{
	Matrix4 inv = checkMat4(L, 1).inverse();
	if (!finiteMatrix(inv))
		throw love::Exception("Mat4 is not invertible");
	pushMat4Raw(L, inv);
	return 1;
}

int w_Mat4_mul(lua_State *L)
{
	const Matrix4 &a = checkMat4(L, 1);
	if (isMat4(L, 2))
	{
		pushMat4Raw(L, a * checkMat4(L, 2));
		return 1;
	}
	lovex::Vec3 p;
	if (!readVec3(L, 2, p, "Mat4 multiplication"))
		throw love::Exception("Mat4 multiplication expects a Mat4 or Vec3");
	pushVec3(L, transformPoint(a, p));
	return 1;
}

int w_Mat4_transformPoint(lua_State *L)
{
	lovex::Vec3 p;
	readVec3(L, 2, p, "Mat4.transformPoint point");
	pushVec3(L, transformPoint(checkMat4(L, 1), p));
	return 1;
}

int w_Mat4_transformDirection(lua_State *L)
{
	lovex::Vec3 p;
	readVec3(L, 2, p, "Mat4.transformDirection direction");
	pushVec3(L, transformDirection(checkMat4(L, 1), p));
	return 1;
}

int w_Mat4_getMatrix(lua_State *L)
{
	const Matrix4 &m = checkMat4(L, 1);
	const float *e = m.getElements();
	int pushed = 0;
	for (int row = 0; row < 4; row++)
	{
		for (int column = 0; column < 4; column++)
		{
			lua_pushnumber(L, e[column * 4 + row]);
			pushed++;
		}
	}
	return pushed;
}

int w_Mat4_toTransform(lua_State *L)
{
	math::Transform *t = new math::Transform(checkMat4(L, 1));
	luax_pushtype(L, t);
	t->release();
	return 1;
}

int w_Mat4_eq(lua_State *L)
{
	if (!isMat4(L, 1) || !isMat4(L, 2))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, std::memcmp(checkMat4(L, 1).getElements(), checkMat4(L, 2).getElements(), sizeof(float) * 16) == 0);
	return 1;
}

int w_Mat4_tostring(lua_State *L)
{
	const float *e = checkMat4(L, 1).getElements();
	std::string out = "Mat4(";
	char number[48];
	for (int row = 0; row < 4; row++)
	{
		for (int column = 0; column < 4; column++)
		{
			snprintf(number, sizeof(number), "%s%.14g",
				(row == 0 && column == 0) ? "" : ", ", e[column * 4 + row]);
			out += number;
		}
	}
	out += ")";
	lua_pushlstring(L, out.data(), out.size());
	return 1;
}

} // namespace

void pushMat4(lua_State *L, const Matrix4 &m)
{
	pushMat4Raw(L, m);
}

bool isMat4(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(Mat4User))
		return false;
	Mat4User *user = static_cast<Mat4User *>(memory);
	return user->magic == MAT4_MAGIC && luaL_testudata(L, idx, MAT4_MT) != nullptr;
}

const Matrix4 &checkMat4(lua_State *L, int idx)
{
	if (!isMat4(L, idx))
		throw love::Exception("bad argument #%d (love3d.math.Mat4 expected)", idx);
	return static_cast<Mat4User *>(lua_touserdata(L, idx))->m;
}

bool readFiniteNumber(lua_State *L, int idx, double &out, const char *what)
{
	if (lua_isnoneornil(L, idx))
		return false;
	if (lua_type(L, idx) != LUA_TNUMBER)
		throw love::Exception("%s must be a number", what);
	double v = lua_tonumber(L, idx);
	if (!std::isfinite(v))
		throw love::Exception("%s must be finite", what);
	out = v;
	return true;
}

double readFiniteNumber(lua_State *L, int idx, const char *what)
{
	double out = 0.0;
	if (!readFiniteNumber(L, idx, out, what))
		throw love::Exception("%s must be a number", what);
	return out;
}

bool readVec3(lua_State *L, int idx, lovex::Vec3 &out, const char *context)
{
	if (idx > lua_gettop(L) || lua_isnil(L, idx))
		return false;
	if (lovex::isVec3(L, idx))
	{
		out = *lovex::checkVec3(L, idx);
		if (!std::isfinite(out.x) || !std::isfinite(out.y) || !std::isfinite(out.z))
			throw love::Exception("%s must contain finite numbers", context);
		return true;
	}
	if (tableVec3(L, idx, out))
		return true;
	throw love::Exception("%s must be a Vec3 or a table of three numbers", context);
}

bool readVec3Args(lua_State *L, int start, lovex::Vec3 &out, const char *context)
{
	if (lua_gettop(L) < start)
		throw love::Exception("%s needs a vector or three numbers", context);
	if (lovex::isVec3(L, start) || lua_type(L, start) == LUA_TTABLE)
		return readVec3(L, start, out, context);
	double x = readFiniteNumber(L, start, context);
	double y = readFiniteNumber(L, start + 1, context);
	double z = readFiniteNumber(L, start + 2, context);
	out = lovex::Vec3(x, y, z);
	return true;
}

void validatePerspective(double fov, double aspect, double nearClip, double farClip)
{
	if (!(fov > 0.0 && fov < 3.14159265358979323846))
		throw love::Exception("perspective fov must be in (0, pi) radians");
	if (!(aspect > 0.0))
		throw love::Exception("perspective aspect must be positive");
	if (!(nearClip > 0.0))
		throw love::Exception("perspective near must be positive");
	if (!(farClip > nearClip))
		throw love::Exception("perspective far must be greater than near");
}

void validateOrthographic(double left, double right, double bottom, double top,
	double nearClip, double farClip)
{
	if (!(right > left))
		throw love::Exception("orthographic right must be greater than left");
	if (!(top > bottom))
		throw love::Exception("orthographic top must be greater than bottom");
	if (!(farClip > nearClip))
		throw love::Exception("orthographic far must be greater than near");
}

Matrix4 makeLookAt(const lovex::Vec3 &eye, const lovex::Vec3 &target, const lovex::Vec3 &up)
{
	lovex::Vec3 f = target - eye;
	double flen = f.length();
	if (flen <= 1e-12)
		throw love::Exception("lookAt eye and target must be different");
	f = f / flen;
	if (up.lengthSquared() <= 1e-24)
		throw love::Exception("lookAt up must be non-zero");
	lovex::Vec3 s = f.cross(up);
	double slen = s.length();
	if (slen <= 1e-12)
		throw love::Exception("lookAt up must not be parallel to view direction");
	s = s / slen;
	lovex::Vec3 u = s.cross(f);

	Matrix4 m;
	m.setColumn(0, Vector4((float) s.x, (float) u.x, (float) -f.x, 0.0f));
	m.setColumn(1, Vector4((float) s.y, (float) u.y, (float) -f.y, 0.0f));
	m.setColumn(2, Vector4((float) s.z, (float) u.z, (float) -f.z, 0.0f));
	m.setColumn(3, Vector4((float) -s.dot(eye), (float) -u.dot(eye), (float) f.dot(eye), 1.0f));
	return m;
}

Matrix4 makePerspective(double fov, double aspect, double nearClip, double farClip)
{
	validatePerspective(fov, aspect, nearClip, farClip);
	return Matrix4::perspective((float) fov, (float) aspect, (float) nearClip, (float) farClip);
}

Matrix4 makeOrthographic(double left, double right, double bottom, double top,
	double nearClip, double farClip)
{
	validateOrthographic(left, right, bottom, top, nearClip, farClip);
	return Matrix4::ortho((float) left, (float) right, (float) bottom, (float) top,
		(float) nearClip, (float) farClip);
}

Vector4 transformVec4(const Matrix4 &m, const lovex::Vec3 &p, double w)
{
	const float *e = m.getElements();
	return Vector4(
		(float) (e[0] * p.x + e[4] * p.y + e[8] * p.z + e[12] * w),
		(float) (e[1] * p.x + e[5] * p.y + e[9] * p.z + e[13] * w),
		(float) (e[2] * p.x + e[6] * p.y + e[10] * p.z + e[14] * w),
		(float) (e[3] * p.x + e[7] * p.y + e[11] * p.z + e[15] * w));
}

lovex::Vec3 transformPoint(const Matrix4 &m, const lovex::Vec3 &p)
{
	Vector4 r = transformVec4(m, p, 1.0);
	if (std::fabs(r.w) > 1e-12f)
		return lovex::Vec3(r.x / r.w, r.y / r.w, r.z / r.w);
	return lovex::Vec3(r.x, r.y, r.z);
}

lovex::Vec3 transformDirection(const Matrix4 &m, const lovex::Vec3 &p)
{
	Vector4 r = transformVec4(m, p, 0.0);
	return lovex::Vec3(r.x, r.y, r.z);
}

bool finiteMatrix(const Matrix4 &m)
{
	const float *e = m.getElements();
	for (int i = 0; i < 16; i++)
		if (!std::isfinite(e[i]))
			return false;
	return true;
}

extern "C" int luaopen_love3d_math(lua_State *L)
{
	luax_insistglobal(L, "love3d");
	int love3dIdx = lua_gettop(L);
	lua_newtable(L);
	int moduleIdx = lua_gettop(L);

	luaL_newmetatable(L, MAT4_MT);
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "__index");
	pushProtected(L, w_Mat4_clone); lua_setfield(L, -2, "clone");
	pushProtected(L, w_Mat4_inverse); lua_setfield(L, -2, "inverse");
	pushProtected(L, w_Mat4_transformPoint); lua_setfield(L, -2, "transformPoint");
	pushProtected(L, w_Mat4_transformDirection); lua_setfield(L, -2, "transformDirection");
	pushProtected(L, w_Mat4_getMatrix); lua_setfield(L, -2, "getMatrix");
	pushProtected(L, w_Mat4_toTransform); lua_setfield(L, -2, "toTransform");
	pushProtected(L, w_Mat4_mul); lua_setfield(L, -2, "__mul");
	pushProtected(L, w_Mat4_eq); lua_setfield(L, -2, "__eq");
	pushProtected(L, w_Mat4_tostring); lua_setfield(L, -2, "__tostring");
	lua_pushstring(L, "love3d.math.Mat4");
	lua_setfield(L, -2, "__name");
	lua_pop(L, 1);

	static const luaL_Reg functions[] = {
		{"identity", w_identity},
		{"translation", w_translation},
		{"scale", w_scale},
		{"rotationX", w_rotationX},
		{"rotationY", w_rotationY},
		{"rotationZ", w_rotationZ},
		{"axisAngle", w_axisAngle},
		{"perspective", w_perspective},
		{"orthographic", w_orthographic},
		{"lookAt", w_lookAt},
		{0, 0}
	};
	setProtectedFunctions(L, functions);

	lua_newtable(L);
	setProtectedFunctions(L, functions);
	lua_setfield(L, moduleIdx, "Mat4");

	// Expose the existing native Vec3/Vec4 types under love3d.math too.
	luax_require(L, "lovex.math");
	lua_getfield(L, -1, "Vec3");
	lua_setfield(L, moduleIdx, "Vec3");
	lua_getfield(L, -1, "Vec4");
	lua_setfield(L, moduleIdx, "Vec4");
	lua_pop(L, 1);

	lua_pushvalue(L, moduleIdx);
	lua_setfield(L, love3dIdx, "math");
	lua_remove(L, love3dIdx);
	return 1;
}

} // love3d
} // love
