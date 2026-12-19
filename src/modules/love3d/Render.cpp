#include "Camera.h"
#include "LuaProtect.h"
#include "Mesh.h"

#include "common/Exception.h"
#include "common/Module.h"
#include "common/runtime.h"
#include "graphics/Graphics.h"
#include "graphics/Shader.h"
#include "graphics/Texture.h"
#include "graphics/renderstate.h"

#include <cmath>
#include <string>
#include <vector>

namespace love
{
namespace love3d
{

namespace
{

const char *STANDARD_SHADER = R"GLSL(
#ifdef VERTEX
layout(location = 3) in vec3 VertexNormal;
varying vec3 vNormal;

vec4 position(mat4 clipSpaceFromLocal, vec4 localPosition)
{
	vNormal = mat3(TransformMatrix) * VertexNormal;
	return clipSpaceFromLocal * localPosition;
}
#endif

#ifdef PIXEL
uniform vec3 uLightDirection;
uniform float uAmbient;
uniform float uLit;
varying vec3 vNormal;

vec4 effect(vec4 color, Image tex, vec2 texcoord, vec2 pixcoord)
{
	vec4 base = Texel(tex, texcoord) * color;
	float ndl = max(dot(normalize(vNormal), normalize(uLightDirection)), 0.0);
	float shade = mix(1.0, uAmbient + (1.0 - uAmbient) * ndl, uLit);
	return vec4(base.rgb * shade, base.a);
}
#endif
)GLSL";

struct StandardShaderCache
{
	graphics::Graphics *gfx = nullptr;
	uint64_t generation = 0;
	StrongRef<graphics::Shader> shader;
};

StandardShaderCache &getShaderCache()
{
	// Keep cached GPU resources alive past static teardown, like other lovex caches.
	static StandardShaderCache *cache = new StandardShaderCache();
	return *cache;
}

graphics::Shader *ensureStandardShader(graphics::Graphics *gfx)
{
	StandardShaderCache &cache = getShaderCache();
	uint64_t generation = graphics::Graphics::getInstanceGeneration();
	if (cache.gfx != gfx || cache.generation != generation)
	{
		cache.shader.set(nullptr);
		cache.gfx = gfx;
		cache.generation = generation;
	}
	if (!cache.shader)
	{
		std::vector<std::string> stages;
		stages.emplace_back(STANDARD_SHADER);
		graphics::Shader::CompileOptions options;
		options.debugName = "love3d.render.standard";
		graphics::Shader *shader = gfx->newShader(stages, options);
		if (shader == nullptr)
			throw love::Exception("could not create love3d standard shader");
		cache.shader.set(shader, Acquire::NORETAIN);
	}
	return cache.shader.get();
}

void setFloatUniform(graphics::Shader *shader, const char *name, float value)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active)
		throw love::Exception("love3d standard shader has no active uniform '%s'", name);
	if (info->baseType != graphics::Shader::UNIFORM_FLOAT || info->count != 1 || info->components != 1)
		throw love::Exception("love3d standard shader uniform '%s' must be a float", name);
	info->floats[0] = value;
	shader->updateUniform(info, 1);
}

void setVec3Uniform(graphics::Shader *shader, const char *name, const lovex::Vec3 &value)
{
	const graphics::Shader::UniformInfo *info = shader->getUniformInfo(name);
	if (info == nullptr || !info->active)
		throw love::Exception("love3d standard shader has no active uniform '%s'", name);
	if (info->baseType != graphics::Shader::UNIFORM_FLOAT || info->count != 1 || info->components != 3)
		throw love::Exception("love3d standard shader uniform '%s' must be a vec3", name);
	info->floats[0] = (float) value.x;
	info->floats[1] = (float) value.y;
	info->floats[2] = (float) value.z;
	shader->updateUniform(info, 1);
}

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
			throw love::Exception("love3d.render.draw options keys must be strings");
		}
		std::string key(lua_tostring(L, -2));
		if (!keyAllowed(key, allowed, count))
		{
			lua_pop(L, 2);
			throw love::Exception("unknown love3d.render.draw option '%s'", key.c_str());
		}
		lua_pop(L, 1);
	}
}

struct DrawOptions
{
	Matrix4 transform;
	graphics::Texture *texture = nullptr;
	graphics::Shader *shader = nullptr;
	bool lit = true;
	lovex::Vec3 lightDirection = lovex::Vec3(0.5, 0.8, 0.6);
	double ambient = 0.25;
	Colorf color = Colorf(1.0f, 1.0f, 1.0f, 1.0f);
	bool depthWrite = true;
	graphics::CullMode cullMode = graphics::CULL_BACK;
};

DrawOptions readOptions(lua_State *L, int idx)
{
	DrawOptions options;
	if (lua_isnoneornil(L, idx))
		return options;
	if (lua_type(L, idx) != LUA_TTABLE)
		throw love::Exception("love3d.render.draw options must be a table");
	idx = lua_absindex(L, idx);

	static const char *const allowed[] = {
		"transform", "texture", "color", "shader", "lit", "lightDirection",
		"ambient", "depthWrite", "cullMode"
	};
	validateKeys(L, idx, allowed, sizeof(allowed) / sizeof(allowed[0]));

	lua_getfield(L, idx, "transform");
	if (!lua_isnil(L, -1))
	{
		if (!isMat4(L, -1))
			throw love::Exception("love3d.render.draw transform must be a love3d.math.Mat4");
		options.transform = checkMat4(L, -1);
		if (!finiteMatrix(options.transform))
			throw love::Exception("love3d.render.draw transform must be finite");
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "texture");
	if (!lua_isnil(L, -1))
	{
		options.texture = luax_totype<graphics::Texture>(L, -1);
		if (options.texture == nullptr)
			throw love::Exception("love3d.render.draw texture must be a love.graphics.Texture");
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "shader");
	if (!lua_isnil(L, -1))
	{
		options.shader = luax_totype<graphics::Shader>(L, -1);
		if (options.shader == nullptr)
			throw love::Exception("love3d.render.draw shader must be a love.graphics.Shader");
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "lit");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TBOOLEAN)
			throw love::Exception("love3d.render.draw lit must be a boolean");
		options.lit = lua_toboolean(L, -1) != 0;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "lightDirection");
	if (!lua_isnil(L, -1))
		readVec3(L, lua_gettop(L), options.lightDirection, "love3d.render.draw lightDirection");
	lua_pop(L, 1);
	if (options.lightDirection.lengthSquared() <= 1e-24)
		throw love::Exception("love3d.render.draw lightDirection must be non-zero");
	options.lightDirection = options.lightDirection / options.lightDirection.length();

	lua_getfield(L, idx, "ambient");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TNUMBER)
		{
			lua_pop(L, 1);
			throw love::Exception("love3d.render.draw ambient must be a finite number");
		}
		double ambient = lua_tonumber(L, -1);
		if (!std::isfinite(ambient) || ambient < 0.0 || ambient > 1.0)
		{
			lua_pop(L, 1);
			throw love::Exception("love3d.render.draw ambient must be in [0, 1]");
		}
		options.ambient = ambient;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "depthWrite");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TBOOLEAN)
		{
			lua_pop(L, 1);
			throw love::Exception("love3d.render.draw depthWrite must be a boolean");
		}
		options.depthWrite = lua_toboolean(L, -1) != 0;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "cullMode");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("love3d.render.draw cullMode must be 'none', 'back' or 'front'");
		}
		std::string mode = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (mode == "back")
			options.cullMode = graphics::CULL_BACK;
		else if (mode == "front")
			options.cullMode = graphics::CULL_FRONT;
		else if (mode == "none")
			options.cullMode = graphics::CULL_NONE;
		else
			throw love::Exception("love3d.render.draw cullMode must be 'none', 'back' or 'front'");
	}
	else
		lua_pop(L, 1);

	lua_getfield(L, idx, "color");
	if (!lua_isnil(L, -1))
	{
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("love3d.render.draw color must be a table of 3 or 4 numbers");
		}
		int table = lua_gettop(L);
		size_t count = lua_rawlen(L, table);
		if (count < 3 || count > 4)
		{
			lua_pop(L, 1);
			throw love::Exception("love3d.render.draw color must have 3 or 4 components");
		}
		float components[4] = {1.0f, 1.0f, 1.0f, 1.0f};
		for (size_t i = 0; i < count; i++)
		{
			lua_rawgeti(L, table, (int) i + 1);
			if (lua_type(L, -1) != LUA_TNUMBER)
			{
				lua_pop(L, 2);
				throw love::Exception("love3d.render.draw color components must be finite numbers in [0, 1]");
			}
			double value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(value) || value < 0.0 || value > 1.0)
			{
				lua_pop(L, 1);
				throw love::Exception("love3d.render.draw color components must be finite numbers in [0, 1]");
			}
			components[i] = (float) value;
		}
		options.color = Colorf(components[0], components[1], components[2], components[3]);
	}
	lua_pop(L, 1);

	return options;
}

int w_render_draw(lua_State *L)
{
	MeshUser *mesh = checkMeshUser(L, 1);
	CameraUser *camera = checkCamera(L, 2);
	DrawOptions options = readOptions(L, 3);

	graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr || !gfx->isCreated())
		throw love::Exception("love.graphics must be created before love3d.render.draw");

	graphics::Mesh *gpuMesh = ensureMeshGpu(*mesh, gfx);
	updateCamera(*camera);
	graphics::Shader *shader = options.shader != nullptr ? options.shader : ensureStandardShader(gfx);

	gfx->push(graphics::Graphics::STACK_ALL);
	try
	{
		gfx->setScissor();
		gfx->setStencilMode();
		gfx->setWireframe(false);
		gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_MULTIPLY);
		gfx->setColor(options.color);
		gfx->setMeshCullMode(options.cullMode);
		gfx->setFrontFaceWinding(graphics::WINDING_CCW);
		gfx->setDepthMode(graphics::COMPARE_LEQUAL, options.depthWrite);
		gfx->setProjection(camera->projection);
		gfx->replaceTransform(camera->view);
		gfx->setShader(shader);

		if (options.shader == nullptr)
		{
			setVec3Uniform(shader, "uLightDirection", options.lightDirection);
			setFloatUniform(shader, "uAmbient", (float) options.ambient);
			setFloatUniform(shader, "uLit", options.lit ? 1.0f : 0.0f);
		}

		setMeshTexture(*mesh, options.texture);
		gfx->draw(gpuMesh, options.transform);
		setMeshTexture(*mesh, nullptr);
		gfx->pop();
	}
	catch (...)
	{
		setMeshTexture(*mesh, nullptr);
		gfx->pop();
		throw;
	}
	return 0;
}

} // namespace

extern "C" int luaopen_love3d_render(lua_State *L)
{
	luax_insistglobal(L, "love3d");
	int love3dIdx = lua_gettop(L);
	lua_newtable(L);
	int moduleIdx = lua_gettop(L);
	pushProtected(L, w_render_draw);
	lua_setfield(L, moduleIdx, "draw");
	lua_pushvalue(L, moduleIdx);
	lua_setfield(L, love3dIdx, "render");
	lua_remove(L, love3dIdx);
	return 1;
}

} // love3d
} // love
