#pragma once

#include "common/runtime.h"
#include "common/Matrix.h"
#include "common/Vector.h"
#include "lovex/wrap_Math.h"

namespace love
{
namespace love3d
{

void pushMat4(lua_State *L, const Matrix4 &m);
bool isMat4(lua_State *L, int idx);
const Matrix4 &checkMat4(lua_State *L, int idx);

bool readVec3(lua_State *L, int idx, lovex::Vec3 &out, const char *context);
bool readVec3Args(lua_State *L, int start, lovex::Vec3 &out, const char *context);
bool readFiniteNumber(lua_State *L, int idx, double &out, const char *what);
double readFiniteNumber(lua_State *L, int idx, const char *what);

Matrix4 makeLookAt(const lovex::Vec3 &eye, const lovex::Vec3 &target, const lovex::Vec3 &up);
Matrix4 makePerspective(double fov, double aspect, double nearClip, double farClip);
Matrix4 makeOrthographic(double left, double right, double bottom, double top,
	double nearClip, double farClip);
void validatePerspective(double fov, double aspect, double nearClip, double farClip);
void validateOrthographic(double left, double right, double bottom, double top,
	double nearClip, double farClip);

Vector4 transformVec4(const Matrix4 &m, const lovex::Vec3 &p, double w);
lovex::Vec3 transformPoint(const Matrix4 &m, const lovex::Vec3 &p);
lovex::Vec3 transformDirection(const Matrix4 &m, const lovex::Vec3 &p);
bool finiteMatrix(const Matrix4 &m);

} // love3d
} // love
