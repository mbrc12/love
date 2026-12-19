#pragma once

#include "Math.h"
#include <cstdint>
#include <vector>

namespace love
{
namespace graphics
{
class Graphics;
class Mesh;
class Texture;
}

namespace love3d
{

struct MeshVertex
{
	float x, y, z;
	float u, v;
	uint8_t color[4];
	float nx, ny, nz;
};

struct MeshUser;
MeshUser *checkMeshUser(lua_State *L, int idx);
graphics::Mesh *ensureMeshGpu(MeshUser &mesh, graphics::Graphics *gfx);
void setMeshTexture(MeshUser &mesh, graphics::Texture *texture);

} // love3d
} // love
