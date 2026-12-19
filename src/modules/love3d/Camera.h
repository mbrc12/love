#pragma once

#include "Math.h"

namespace love
{
namespace love3d
{

struct CameraUser
{
	uint32_t magic = 0;
	bool orthographic = false;
	double fov = 0.0;
	double aspect = 1.0;
	double nearClip = 0.1;
	double farClip = 1000.0;
	double left = -1.0;
	double right = 1.0;
	double bottom = -1.0;
	double top = 1.0;
	lovex::Vec3 position;
	lovex::Vec3 target;
	lovex::Vec3 up = lovex::Vec3(0.0, 1.0, 0.0);
	Matrix4 view;
	Matrix4 projection;
	Matrix4 viewProjection;
};

CameraUser *checkCamera(lua_State *L, int idx);
void updateCamera(CameraUser &camera);

} // love3d
} // love
