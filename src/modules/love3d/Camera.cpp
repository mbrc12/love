#include "Camera.h"
#include "LuaProtect.h"

#include "common/Exception.h"
#include "common/Module.h"
#include "graphics/Graphics.h"

#include <cmath>
#include <cstring>
#include <string>

namespace love
{
namespace love3d
{

namespace
{

constexpr const char *CAMERA_MT = "love3d.camera.Camera";
constexpr uint32_t CAMERA_MAGIC = 0x43414d33u;

bool keyAllowed(const std::string &key, const char *const *allowed, size_t count)
{
	for (size_t i = 0; i < count; i++)
		if (key == allowed[i])
			return true;
	return false;
}

void validateKeys(lua_State *L, int table, const char *const *allowed, size_t count)
{
	table = lua_absindex(L, table);
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("camera options keys must be strings");
		}
		std::string key(lua_tostring(L, -2));
		if (!keyAllowed(key, allowed, count))
		{
			lua_pop(L, 2);
			throw love::Exception("unknown camera option '%s'", key.c_str());
		}
		lua_pop(L, 1);
	}
}

double optionNumber(lua_State *L, int table, const char *name, double fallback)
{
	lua_getfield(L, table, name);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return fallback;
	}
	if (lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 1);
		throw love::Exception("camera option '%s' must be a finite number", name);
	}
	double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(value))
		throw love::Exception("camera option '%s' must be a finite number", name);
	return value;
}

bool optionVec3(lua_State *L, int table, const char *name, lovex::Vec3 &out)
{
	lua_getfield(L, table, name);
	int idx = lua_gettop(L);
	if (lua_isnil(L, idx))
	{
		lua_pop(L, 1);
		return false;
	}
	std::string context = std::string("camera option '") + name + "'";
	readVec3(L, idx, out, context.c_str());
	lua_pop(L, 1);
	return true;
}

lua_Number defaultAspect(lua_State *L)
{
	lua_Number aspect = 1.0;
	graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx != nullptr && gfx->isCreated() && gfx->getPixelHeight() > 0)
		aspect = (lua_Number) gfx->getPixelWidth() / (lua_Number) gfx->getPixelHeight();
	return aspect;
}

void pushCamera(lua_State *L, CameraUser *camera)
{
	CameraUser *user = static_cast<CameraUser *>(lua_newuserdatauv(L, sizeof(CameraUser), 0));
	*user = *camera;
	user->magic = CAMERA_MAGIC;
	luaL_setmetatable(L, CAMERA_MT);
}

int w_newPerspective(lua_State *L)
{
	if (!lua_isnoneornil(L, 1) && lua_type(L, 1) != LUA_TTABLE)
		throw love::Exception("love3d.camera.newPerspective options must be a table");

	CameraUser camera;
	camera.orthographic = false;
	camera.fov = 3.14159265358979323846 / 3.0;
	camera.aspect = defaultAspect(L);
	camera.nearClip = 0.1;
	camera.farClip = 1000.0;
	camera.position = lovex::Vec3(0.0, 0.0, 3.0);
	camera.target = lovex::Vec3(0.0, 0.0, 0.0);
	camera.up = lovex::Vec3(0.0, 1.0, 0.0);

	if (lua_type(L, 1) == LUA_TTABLE)
	{
		int table = lua_absindex(L, 1);
		static const char *const allowed[] = {
			"fov", "aspect", "near", "far", "position", "target", "up"
		};
		validateKeys(L, table, allowed, sizeof(allowed) / sizeof(allowed[0]));
		camera.fov = optionNumber(L, table, "fov", camera.fov);
		camera.aspect = optionNumber(L, table, "aspect", camera.aspect);
		camera.nearClip = optionNumber(L, table, "near", camera.nearClip);
		camera.farClip = optionNumber(L, table, "far", camera.farClip);
		optionVec3(L, table, "position", camera.position);
		optionVec3(L, table, "target", camera.target);
		optionVec3(L, table, "up", camera.up);
	}

	validatePerspective(camera.fov, camera.aspect, camera.nearClip, camera.farClip);
	makeLookAt(camera.position, camera.target, camera.up);
	updateCamera(camera);
	pushCamera(L, &camera);
	return 1;
}

int w_newOrthographic(lua_State *L)
{
	if (!lua_isnoneornil(L, 1) && lua_type(L, 1) != LUA_TTABLE)
		throw love::Exception("love3d.camera.newOrthographic options must be a table");

	CameraUser camera;
	camera.orthographic = true;
	camera.left = -2.0;
	camera.right = 2.0;
	camera.bottom = -1.5;
	camera.top = 1.5;
	camera.nearClip = 0.1;
	camera.farClip = 100.0;
	camera.position = lovex::Vec3(0.0, 0.0, 3.0);
	camera.target = lovex::Vec3(0.0, 0.0, 0.0);
	camera.up = lovex::Vec3(0.0, 1.0, 0.0);

	if (lua_type(L, 1) == LUA_TTABLE)
	{
		int table = lua_absindex(L, 1);
		static const char *const allowed[] = {
			"left", "right", "bottom", "top", "near", "far", "position", "target", "up"
		};
		validateKeys(L, table, allowed, sizeof(allowed) / sizeof(allowed[0]));
		camera.left = optionNumber(L, table, "left", camera.left);
		camera.right = optionNumber(L, table, "right", camera.right);
		camera.bottom = optionNumber(L, table, "bottom", camera.bottom);
		camera.top = optionNumber(L, table, "top", camera.top);
		camera.nearClip = optionNumber(L, table, "near", camera.nearClip);
		camera.farClip = optionNumber(L, table, "far", camera.farClip);
		optionVec3(L, table, "position", camera.position);
		optionVec3(L, table, "target", camera.target);
		optionVec3(L, table, "up", camera.up);
	}

	validateOrthographic(camera.left, camera.right, camera.bottom, camera.top,
		camera.nearClip, camera.farClip);
	makeLookAt(camera.position, camera.target, camera.up);
	updateCamera(camera);
	pushCamera(L, &camera);
	return 1;
}

CameraUser *requireCamera(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory == nullptr || lua_rawlen(L, 1) != sizeof(CameraUser)
		|| luaL_testudata(L, 1, CAMERA_MT) == nullptr)
		throw love::Exception("bad argument #1 (love3d.camera.Camera expected)");
	CameraUser *camera = static_cast<CameraUser *>(memory);
	if (camera->magic != CAMERA_MAGIC)
		throw love::Exception("invalid love3d.camera.Camera");
	return camera;
}

int w_Camera_getView(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	updateCamera(*camera);
	pushMat4(L, camera->view);
	return 1;
}

int w_Camera_getProjection(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	updateCamera(*camera);
	pushMat4(L, camera->projection);
	return 1;
}

int w_Camera_getViewProjection(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	updateCamera(*camera);
	pushMat4(L, camera->viewProjection);
	return 1;
}

int w_Camera_getPosition(lua_State *L)
{
	pushVec3(L, requireCamera(L)->position);
	return 1;
}

int w_Camera_getTarget(lua_State *L)
{
	pushVec3(L, requireCamera(L)->target);
	return 1;
}

int w_Camera_getUp(lua_State *L)
{
	pushVec3(L, requireCamera(L)->up);
	return 1;
}

int w_Camera_getFov(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	if (camera->orthographic)
		throw love::Exception("orthographic camera has no fov");
	lua_pushnumber(L, camera->fov);
	return 1;
}

int w_Camera_getAspect(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	if (camera->orthographic)
	{
		double h = camera->top - camera->bottom;
		lua_pushnumber(L, h != 0.0 ? (camera->right - camera->left) / h : 1.0);
	}
	else
		lua_pushnumber(L, camera->aspect);
	return 1;
}

int w_Camera_getNear(lua_State *L)
{
	lua_pushnumber(L, requireCamera(L)->nearClip);
	return 1;
}

int w_Camera_getFar(lua_State *L)
{
	lua_pushnumber(L, requireCamera(L)->farClip);
	return 1;
}

int w_Camera_lookAt(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	lovex::Vec3 eye, target, up = camera->up;
	readVec3(L, 2, eye, "camera:lookAt eye");
	readVec3(L, 3, target, "camera:lookAt target");
	if (!lua_isnoneornil(L, 4))
		readVec3(L, 4, up, "camera:lookAt up");
	makeLookAt(eye, target, up);
	camera->position = eye;
	camera->target = target;
	camera->up = up;
	updateCamera(*camera);
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_setPosition(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	lovex::Vec3 position;
	readVec3(L, 2, position, "camera:setPosition position");
	if ((position - camera->target).lengthSquared() <= 1e-24)
		throw love::Exception("camera position must differ from target");
	makeLookAt(position, camera->target, camera->up);
	camera->position = position;
	updateCamera(*camera);
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_setTarget(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	lovex::Vec3 target;
	readVec3(L, 2, target, "camera:setTarget target");
	if ((camera->position - target).lengthSquared() <= 1e-24)
		throw love::Exception("camera target must differ from position");
	makeLookAt(camera->position, target, camera->up);
	camera->target = target;
	updateCamera(*camera);
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_setPerspective(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	double fov = readFiniteNumber(L, 2, "camera:setPerspective fov");
	double aspect = readFiniteNumber(L, 3, "camera:setPerspective aspect");
	double nearClip = readFiniteNumber(L, 4, "camera:setPerspective near");
	double farClip = readFiniteNumber(L, 5, "camera:setPerspective far");
	validatePerspective(fov, aspect, nearClip, farClip);
	camera->orthographic = false;
	camera->fov = fov;
	camera->aspect = aspect;
	camera->nearClip = nearClip;
	camera->farClip = farClip;
	updateCamera(*camera);
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_setOrthographic(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	double left = readFiniteNumber(L, 2, "camera:setOrthographic left");
	double right = readFiniteNumber(L, 3, "camera:setOrthographic right");
	double bottom = readFiniteNumber(L, 4, "camera:setOrthographic bottom");
	double top = readFiniteNumber(L, 5, "camera:setOrthographic top");
	double nearClip = readFiniteNumber(L, 6, "camera:setOrthographic near");
	double farClip = readFiniteNumber(L, 7, "camera:setOrthographic far");
	validateOrthographic(left, right, bottom, top, nearClip, farClip);
	camera->orthographic = true;
	camera->left = left;
	camera->right = right;
	camera->bottom = bottom;
	camera->top = top;
	camera->nearClip = nearClip;
	camera->farClip = farClip;
	updateCamera(*camera);
	lua_pushvalue(L, 1);
	return 1;
}

int w_Camera_setAspect(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	if (camera->orthographic)
		throw love::Exception("aspect cannot be set directly on an orthographic camera");
	double aspect = readFiniteNumber(L, 2, "camera:setAspect aspect");
	if (!(aspect > 0.0))
		throw love::Exception("camera aspect must be positive");
	camera->aspect = aspect;
	updateCamera(*camera);
	lua_pushvalue(L, 1);
	return 1;
}

void viewportSize(lua_State *L, int widthIdx, int heightIdx, double &width, double &height)
{
	bool hasWidth = !lua_isnoneornil(L, widthIdx);
	bool hasHeight = !lua_isnoneornil(L, heightIdx);
	if (hasWidth != hasHeight)
		throw love::Exception("camera viewport width and height must be supplied together");
	if (hasWidth)
	{
		width = readFiniteNumber(L, widthIdx, "camera viewport width");
		height = readFiniteNumber(L, heightIdx, "camera viewport height");
	}
	else
	{
		graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
		if (gfx == nullptr || !gfx->isCreated())
			throw love::Exception("camera viewport requires love.graphics or explicit width and height");
		width = (double) gfx->getPixelWidth();
		height = (double) gfx->getPixelHeight();
	}
	if (!(width > 0.0) || !(height > 0.0))
		throw love::Exception("camera viewport width and height must be positive");
}

int w_Camera_worldToScreen(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	lovex::Vec3 point;
	readVec3(L, 2, point, "camera:worldToScreen point");
	double width, height;
	viewportSize(L, 3, 4, width, height);
	updateCamera(*camera);
	Vector4 clip = transformVec4(camera->viewProjection, point, 1.0);
	if (clip.w <= 1e-9f)
	{
		lua_pushnil(L);
		return 1;
	}
	double ndcX = (double) clip.x / (double) clip.w;
	double ndcY = (double) clip.y / (double) clip.w;
	double ndcZ = (double) clip.z / (double) clip.w;
	lua_pushnumber(L, (ndcX * 0.5 + 0.5) * width);
	lua_pushnumber(L, (0.5 - ndcY * 0.5) * height);
	lua_pushnumber(L, ndcZ);
	return 3;
}

int w_Camera_screenToRay(lua_State *L)
{
	CameraUser *camera = requireCamera(L);
	double x = readFiniteNumber(L, 2, "camera:screenToRay x");
	double y = readFiniteNumber(L, 3, "camera:screenToRay y");
	double width, height;
	viewportSize(L, 4, 5, width, height);
	if (x < 0.0 || x > width || y < 0.0 || y > height)
		throw love::Exception("camera:screenToRay point is outside the viewport");
	updateCamera(*camera);

	Matrix4 inverse = camera->viewProjection.inverse();
	if (!finiteMatrix(inverse))
		throw love::Exception("camera view-projection is not invertible");

	double ndcX = 2.0 * x / width - 1.0;
	double ndcY = 1.0 - 2.0 * y / height;
	const float *e = inverse.getElements();
	auto unproject = [&](double z, lovex::Vec3 &out) {
		double cx = ndcX, cy = ndcY, cz = z;
		double ox = e[0] * cx + e[4] * cy + e[8] * cz + e[12];
		double oy = e[1] * cx + e[5] * cy + e[9] * cz + e[13];
		double oz = e[2] * cx + e[6] * cy + e[10] * cz + e[14];
		double ow = e[3] * cx + e[7] * cy + e[11] * cz + e[15];
		if (std::fabs(ow) <= 1e-12)
			throw love::Exception("camera screen ray cannot be unprojected");
		out = lovex::Vec3(ox / ow, oy / ow, oz / ow);
	};
	lovex::Vec3 nearPoint, farPoint;
	unproject(-1.0, nearPoint);
	unproject(1.0, farPoint);
	lovex::Vec3 direction = farPoint - nearPoint;
	if (direction.lengthSquared() <= 1e-24)
		throw love::Exception("camera screen ray has zero length");
	direction = direction / direction.length();
	pushVec3(L, nearPoint);
	pushVec3(L, direction);
	return 2;
}

const luaL_Reg cameraMethods[] = {
	{"getView", w_Camera_getView},
	{"getProjection", w_Camera_getProjection},
	{"getViewProjection", w_Camera_getViewProjection},
	{"getPosition", w_Camera_getPosition},
	{"getTarget", w_Camera_getTarget},
	{"getUp", w_Camera_getUp},
	{"getFov", w_Camera_getFov},
	{"getAspect", w_Camera_getAspect},
	{"getNear", w_Camera_getNear},
	{"getFar", w_Camera_getFar},
	{"lookAt", w_Camera_lookAt},
	{"setPosition", w_Camera_setPosition},
	{"setTarget", w_Camera_setTarget},
	{"setPerspective", w_Camera_setPerspective},
	{"setOrthographic", w_Camera_setOrthographic},
	{"setAspect", w_Camera_setAspect},
	{"worldToScreen", w_Camera_worldToScreen},
	{"screenToRay", w_Camera_screenToRay},
	{0, 0}
};

} // namespace

void updateCamera(CameraUser &camera)
{
	camera.view = makeLookAt(camera.position, camera.target, camera.up);
	if (camera.orthographic)
		camera.projection = Matrix4::ortho((float) camera.left, (float) camera.right,
			(float) camera.bottom, (float) camera.top, (float) camera.nearClip,
			(float) camera.farClip);
	else
		camera.projection = Matrix4::perspective((float) camera.fov, (float) camera.aspect,
			(float) camera.nearClip, (float) camera.farClip);
	camera.viewProjection = camera.projection * camera.view;
}

CameraUser *checkCamera(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(CameraUser)
		|| luaL_testudata(L, idx, CAMERA_MT) == nullptr)
		throw love::Exception("bad argument #%d (love3d.camera.Camera expected)", idx);
	CameraUser *camera = static_cast<CameraUser *>(memory);
	if (camera->magic != CAMERA_MAGIC)
		throw love::Exception("invalid love3d.camera.Camera");
	return camera;
}

extern "C" int luaopen_love3d_camera(lua_State *L)
{
	luaL_newmetatable(L, CAMERA_MT);
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "__index");
	setProtectedFunctions(L, cameraMethods);
	lua_pushstring(L, "love3d.camera.Camera");
	lua_setfield(L, -2, "__name");
	lua_pop(L, 1);

	luax_insistglobal(L, "love3d");
	int love3dIdx = lua_gettop(L);
	lua_newtable(L);
	int moduleIdx = lua_gettop(L);
	pushProtected(L, w_newPerspective);
	lua_setfield(L, moduleIdx, "newPerspective");
	pushProtected(L, w_newOrthographic);
	lua_setfield(L, moduleIdx, "newOrthographic");
	lua_pushvalue(L, moduleIdx);
	lua_setfield(L, love3dIdx, "camera");
	lua_remove(L, love3dIdx);
	return 1;
}

} // love3d
} // love
