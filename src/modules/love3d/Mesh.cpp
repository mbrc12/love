#include "Mesh.h"
#include "LuaProtect.h"

#include "common/Exception.h"
#include "common/Module.h"
#include "common/runtime.h"
#include "graphics/Graphics.h"
#include "graphics/Mesh.h"
#include "graphics/Texture.h"
#include "graphics/vertex.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace love
{
namespace love3d
{

struct MeshImpl
{
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;
	float bounds[6] = {0, 0, 0, 0, 0, 0};
	graphics::Graphics *gpuGraphics = nullptr;
	uint64_t gpuGeneration = 0;
	StrongRef<graphics::Mesh> gpuMesh;
};

struct MeshUser
{
	MeshImpl *impl = nullptr;
	uint32_t magic = 0;
};

namespace
{

constexpr const char *MESH_MT = "love3d.mesh.Mesh";
constexpr uint32_t MESH_MAGIC = 0x4d534833u;

static_assert(sizeof(MeshVertex) == 36, "MeshVertex must be tightly packed");
static_assert(offsetof(MeshVertex, x) == 0, "position offset");
static_assert(offsetof(MeshVertex, u) == 12, "texcoord offset");
static_assert(offsetof(MeshVertex, color) == 20, "color offset");
static_assert(offsetof(MeshVertex, nx) == 24, "normal offset");

const std::vector<graphics::Buffer::DataDeclaration> &vertexFormat()
{
	static const std::vector<graphics::Buffer::DataDeclaration> format = {
		{"VertexPosition", graphics::DATAFORMAT_FLOAT_VEC3, 0, 0},
		{"VertexTexCoord", graphics::DATAFORMAT_FLOAT_VEC2, 0, 1},
		{"VertexColor", graphics::DATAFORMAT_UNORM8_VEC4, 0, 2},
		{"VertexNormal", graphics::DATAFORMAT_FLOAT_VEC3, 0, 3},
	};
	return format;
}

void computeBounds(MeshImpl &impl)
{
	if (impl.vertices.empty())
		return;
	float minx = impl.vertices[0].x, miny = impl.vertices[0].y, minz = impl.vertices[0].z;
	float maxx = minx, maxy = miny, maxz = minz;
	for (const MeshVertex &v : impl.vertices)
	{
		minx = std::min(minx, v.x); maxx = std::max(maxx, v.x);
		miny = std::min(miny, v.y); maxy = std::max(maxy, v.y);
		minz = std::min(minz, v.z); maxz = std::max(maxz, v.z);
	}
	impl.bounds[0] = minx; impl.bounds[1] = miny; impl.bounds[2] = minz;
	impl.bounds[3] = maxx; impl.bounds[4] = maxy; impl.bounds[5] = maxz;
}

int pushMeshUser(lua_State *L, MeshImpl *impl)
{
	MeshUser *user = static_cast<MeshUser *>(lua_newuserdatauv(L, sizeof(MeshUser), 0));
	user->impl = impl;
	user->magic = MESH_MAGIC;
	luaL_setmetatable(L, MESH_MT);
	return 1;
}

MeshUser *testMeshUser(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(MeshUser)
		|| luaL_testudata(L, idx, MESH_MT) == nullptr)
		return nullptr;
	MeshUser *user = static_cast<MeshUser *>(memory);
	return user->magic == MESH_MAGIC && user->impl != nullptr ? user : nullptr;
}

int w_Mesh_gc(lua_State *L)
{
	MeshUser *user = testMeshUser(L, 1);
	if (user != nullptr)
	{
		delete user->impl;
		user->impl = nullptr;
		user->magic = 0;
	}
	return 0;
}

MeshVertex readVertex(lua_State *L, int vertexIdx)
{
	int table = lua_absindex(L, vertexIdx);
	auto read = [&](int idx, float fallback, bool required) -> float {
		if (idx > lua_rawlen(L, table))
		{
			if (required)
				throw love::Exception("mesh vertex is missing required components");
			return fallback;
		}
		lua_rawgeti(L, table, idx);
		if (!lua_isnumber(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("mesh vertex components must be finite numbers");
		}
		double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(value))
			throw love::Exception("mesh vertex components must be finite numbers");
		return (float) value;
	};

	MeshVertex v{};
	v.x = read(1, 0.0f, true);
	v.y = read(2, 0.0f, true);
	v.z = read(3, 0.0f, true);
	v.nx = read(4, 0.0f, false);
	v.ny = read(5, 0.0f, false);
	v.nz = read(6, 1.0f, false);
	v.u = read(7, 0.0f, false);
	v.v = read(8, 0.0f, false);
	v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
	return v;
}

void addBoxFace(MeshImpl &impl, const float p[4][3], const float n[3])
{
	static const float uv[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
	uint32_t base = (uint32_t) impl.vertices.size();
	for (int i = 0; i < 4; i++)
	{
		MeshVertex v{};
		v.x = p[i][0]; v.y = p[i][1]; v.z = p[i][2];
		v.nx = n[0]; v.ny = n[1]; v.nz = n[2];
		v.u = uv[i][0]; v.v = uv[i][1];
		v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
		impl.vertices.push_back(v);
	}
	uint32_t idx[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
	impl.indices.insert(impl.indices.end(), idx, idx + 6);
}

MeshImpl *makeBox(double width, double height, double depth)
{
	if (!(width > 0.0) || !(height > 0.0) || !(depth > 0.0)
		|| !std::isfinite(width) || !std::isfinite(height) || !std::isfinite(depth))
		throw love::Exception("box mesh dimensions must be positive finite numbers");

	float x = (float) (width * 0.5);
	float y = (float) (height * 0.5);
	float z = (float) (depth * 0.5);
	MeshImpl *impl = new MeshImpl();
	try
	{
		const float front[4][3] = {{-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}};
		const float back[4][3] = {{x, -y, -z}, {-x, -y, -z}, {-x, y, -z}, {x, y, -z}};
		const float right[4][3] = {{x, -y, z}, {x, -y, -z}, {x, y, -z}, {x, y, z}};
		const float left[4][3] = {{-x, -y, -z}, {-x, -y, z}, {-x, y, z}, {-x, y, -z}};
		const float top[4][3] = {{-x, y, z}, {x, y, z}, {x, y, -z}, {-x, y, -z}};
		const float bottom[4][3] = {{-x, -y, -z}, {x, -y, -z}, {x, -y, z}, {-x, -y, z}};
		const float nz[3] = {0, 0, 1};
		const float nbz[3] = {0, 0, -1};
		const float px[3] = {1, 0, 0};
		const float nx[3] = {-1, 0, 0};
		const float py[3] = {0, 1, 0};
		const float ny[3] = {0, -1, 0};
		addBoxFace(*impl, front, nz);
		addBoxFace(*impl, back, nbz);
		addBoxFace(*impl, right, px);
		addBoxFace(*impl, left, nx);
		addBoxFace(*impl, top, py);
		addBoxFace(*impl, bottom, ny);
		computeBounds(*impl);
	}
	catch (...)
	{
		delete impl;
		throw;
	}
	return impl;
}

int w_mesh_new(lua_State *L)
{
	if (!lua_istable(L, 1))
		throw love::Exception("love3d.mesh.new vertices must be an array of vertex tables");
	size_t count = lua_rawlen(L, 1);
	if (count == 0)
		throw love::Exception("love3d.mesh.new requires at least one vertex");

	MeshImpl *impl = new MeshImpl();
	try
	{
		impl->vertices.reserve(count);
		for (size_t i = 1; i <= count; i++)
		{
			lua_rawgeti(L, 1, (int) i);
			if (!lua_istable(L, -1))
				throw love::Exception("love3d.mesh.new vertex %d must be a table", (int) i);
			impl->vertices.push_back(readVertex(L, -1));
			lua_pop(L, 1);
		}

		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("love3d.mesh.new indices must be an array");
			size_t indexCount = lua_rawlen(L, 2);
			if (indexCount == 0 || indexCount % 3 != 0)
				throw love::Exception("love3d.mesh.new indices must be a non-empty triangle list");
			impl->indices.reserve(indexCount);
			for (size_t i = 1; i <= indexCount; i++)
			{
				lua_rawgeti(L, 2, (int) i);
				double value = 0.0;
				if (!lua_isnumber(L, -1) || std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1))
				{
					lua_pop(L, 1);
					throw love::Exception("love3d.mesh.new index %d must be an integer", (int) i);
				}
				value = lua_tonumber(L, -1);
				lua_pop(L, 1);
				if (!(value >= 1.0) || value > (double) count)
					throw love::Exception("love3d.mesh.new index %d is out of range", (int) i);
				impl->indices.push_back((uint32_t) (value - 1.0));
			}
		}
		else
		{
			if (count < 3 || count % 3 != 0)
				throw love::Exception("love3d.mesh.new requires at least 3 vertices in triangle list order");
			impl->indices.resize(count);
			for (size_t i = 0; i < count; i++)
				impl->indices[i] = (uint32_t) i;
		}
		computeBounds(*impl);
	}
	catch (...)
	{
		delete impl;
		throw;
	}
	return pushMeshUser(L, impl);
}

int w_mesh_newBox(lua_State *L)
{
	double width = 1.0, height = 1.0, depth = 1.0;
	if (!lua_isnoneornil(L, 1)) width = readFiniteNumber(L, 1, "love3d.mesh.newBox width");
	if (!lua_isnoneornil(L, 2)) height = readFiniteNumber(L, 2, "love3d.mesh.newBox height");
	if (!lua_isnoneornil(L, 3)) depth = readFiniteNumber(L, 3, "love3d.mesh.newBox depth");
	return pushMeshUser(L, makeBox(width, height, depth));
}

int w_Mesh_getVertexCount(lua_State *L)
{
	MeshUser *user = checkMeshUser(L, 1);
	lua_pushinteger(L, (lua_Integer) user->impl->vertices.size());
	return 1;
}

int w_Mesh_getIndexCount(lua_State *L)
{
	MeshUser *user = checkMeshUser(L, 1);
	lua_pushinteger(L, (lua_Integer) user->impl->indices.size());
	return 1;
}

int w_Mesh_getBounds(lua_State *L)
{
	MeshUser *user = checkMeshUser(L, 1);
	for (int i = 0; i < 6; i++)
		lua_pushnumber(L, user->impl->bounds[i]);
	return 6;
}

const luaL_Reg meshMethods[] = {
	{"getVertexCount", w_Mesh_getVertexCount},
	{"getIndexCount", w_Mesh_getIndexCount},
	{"getBounds", w_Mesh_getBounds},
	{0, 0}
};

} // namespace

MeshUser *checkMeshUser(lua_State *L, int idx)
{
	MeshUser *user = testMeshUser(L, idx);
	if (user == nullptr)
		throw love::Exception("bad argument #%d (love3d.mesh.Mesh expected)", idx);
	return user;
}

graphics::Mesh *ensureMeshGpu(MeshUser &mesh, graphics::Graphics *gfx)
{
	MeshImpl &impl = *mesh.impl;
	uint64_t generation = graphics::Graphics::getInstanceGeneration();
	if (!impl.gpuMesh || impl.gpuGraphics != gfx || impl.gpuGeneration != generation)
	{
		if (impl.vertices.empty() || (impl.vertices.size() % 3 != 0 && impl.indices.empty()))
			throw love::Exception("love3d.mesh.Mesh has invalid vertex data");
		if (impl.indices.size() > UINT32_MAX)
			throw love::Exception("love3d.mesh.Mesh has too many indices");
		graphics::Mesh *gpu = gfx->newMesh(vertexFormat(), impl.vertices.data(),
			impl.vertices.size() * sizeof(MeshVertex),
			graphics::PRIMITIVE_TRIANGLES, graphics::BUFFERDATAUSAGE_STATIC);
		if (gpu == nullptr)
			throw love::Exception("could not create GPU mesh for love3d.mesh");
		try
		{
			gpu->setVertexMap(impl.indices);
			gpu->flush();
		}
		catch (...)
		{
			gpu->release();
			throw;
		}
		impl.gpuMesh.set(gpu, Acquire::NORETAIN);
		impl.gpuGraphics = gfx;
		impl.gpuGeneration = generation;
	}
	return impl.gpuMesh.get();
}

void setMeshTexture(MeshUser &mesh, graphics::Texture *texture)
{
	if (mesh.impl != nullptr && mesh.impl->gpuMesh)
		mesh.impl->gpuMesh->setTexture(texture);
}

extern "C" int luaopen_love3d_mesh(lua_State *L)
{
	luaL_newmetatable(L, MESH_MT);
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "__index");
	setProtectedFunctions(L, meshMethods);
	pushProtected(L, w_Mesh_gc);
	lua_setfield(L, -2, "__gc");
	lua_pushstring(L, "love3d.mesh.Mesh");
	lua_setfield(L, -2, "__name");
	lua_pop(L, 1);

	luax_insistglobal(L, "love3d");
	int love3dIdx = lua_gettop(L);
	lua_newtable(L);
	int moduleIdx = lua_gettop(L);
	pushProtected(L, w_mesh_new);
	lua_setfield(L, moduleIdx, "new");
	pushProtected(L, w_mesh_newBox);
	lua_setfield(L, moduleIdx, "newBox");
	lua_pushvalue(L, moduleIdx);
	lua_setfield(L, love3dIdx, "mesh");
	lua_remove(L, love3dIdx);
	return 1;
}

} // love3d
} // love
