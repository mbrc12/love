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

// LOVE
#include "wrap_Tiled.h"
#include "TiledImageLoader.h"
#include "common/Module.h"
#include "common/StringMap.h"
#include "graphics/Graphics.h"
#include "math/Transform.h"

#include <new>

namespace love
{
namespace lovex
{

TiledMap *luax_checktiledmap(lua_State *L, int idx)
{
	return luax_checktype<TiledMap>(L, idx);
}

TiledTileLayer *luax_checktiledtilelayer(lua_State *L, int idx)
{
	return luax_checktype<TiledTileLayer>(L, idx);
}

TiledObjectLayer *luax_checktiledobjectlayer(lua_State *L, int idx)
{
	return luax_checktype<TiledObjectLayer>(L, idx);
}

TiledTileset *luax_checktiledtileset(lua_State *L, int idx)
{
	return luax_checktype<TiledTileset>(L, idx);
}

// --- helpers ---

// Layers are stored as Objects, so their dynamic type decides which userdata the
// Lua side sees. There are exactly two layer types.
static void pushLayer(lua_State *L, TiledLayer *layer)
{
	if (layer->isTileLayer())
		luax_pushtype(L, static_cast<TiledTileLayer *>(layer));
	else
		luax_pushtype(L, static_cast<TiledObjectLayer *>(layer));
}

static void buildProperties(lua_State *L, const std::vector<TiledProperty> &properties)
{
	lua_createtable(L, 0, static_cast<int>(properties.size()));
	for (const auto &property : properties)
	{
		switch (property.kind)
		{
			case TiledProperty::BOOL: luax_pushboolean(L, property.b); break;
			case TiledProperty::INT: lua_pushinteger(L, property.i); break;
			case TiledProperty::FLOAT: lua_pushnumber(L, property.d); break;
			case TiledProperty::STRING: lua_pushlstring(L, property.s.data(), property.s.size()); break;
		}
		lua_setfield(L, -2, property.name.c_str());
	}
}

void Properties::push(lua_State *L)
{
	table.push(L, [&]() { buildProperties(L, values); });
}

static void pushTileData(lua_State *L, TiledTileLayer *layer)
{
	layer->dataTable.push(L, [&]() {
		const auto &data = layer->getData();
		lua_createtable(L, static_cast<int>(data.size()), 0);
		for (size_t i = 0; i < data.size(); i++)
		{
			lua_pushinteger(L, static_cast<lua_Integer>(data[i]));
			lua_rawseti(L, -2, static_cast<int>(i + 1));
		}
	});
}

static void pushTilesets(lua_State *L, TiledMap *map)
{
	map->getTilesetsTable().push(L, [&]() {
		const auto &tilesets = map->getTilesets();
		lua_createtable(L, static_cast<int>(tilesets.size()), 0);
		for (size_t i = 0; i < tilesets.size(); i++)
		{
			luax_pushtype(L, tilesets[i].get());
			lua_rawseti(L, -2, static_cast<int>(i + 1));
		}
	});
}

static void pushLayers(lua_State *L, TiledMap *map)
{
	map->getLayersTable().push(L, [&]() {
		const auto &layers = map->getLayers();
		lua_createtable(L, static_cast<int>(layers.size()), 0);
		for (size_t i = 0; i < layers.size(); i++)
		{
			pushLayer(L, layers[i].get());
			lua_rawseti(L, -2, static_cast<int>(i + 1));
		}
	});
}

template <typename T>
static void pushPoints(lua_State *L, const std::vector<T> &points, const char *key)
{
	if (points.empty())
		return;

	lua_createtable(L, static_cast<int>(points.size()), 0);
	for (size_t i = 0; i < points.size(); i++)
	{
		lua_createtable(L, 0, 2);
		lua_pushnumber(L, points[i].first);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, points[i].second);
		lua_setfield(L, -2, "y");
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, -2, key);
}

static void buildObject(lua_State *L, TiledObject &object);

static void pushObjects(lua_State *L, TiledObjectLayer *layer)
{
	layer->objectTable.push(L, [&]() {
		auto &objects = layer->getObjects();
		lua_createtable(L, static_cast<int>(objects.size()), 0);
		for (size_t i = 0; i < objects.size(); i++)
		{
			objects[i].table.push(L, [&]() { buildObject(L, objects[i]); });
			lua_rawseti(L, -2, static_cast<int>(i + 1));
		}
	});
}

static void buildObject(lua_State *L, TiledObject &object)
{
	{
		lua_createtable(L, 0, 10);
		lua_pushinteger(L, object.id);
		lua_setfield(L, -2, "id");
		lua_pushlstring(L, object.name.data(), object.name.size());
		lua_setfield(L, -2, "name");
		lua_pushlstring(L, object.type.data(), object.type.size());
		lua_setfield(L, -2, "class");
		lua_pushnumber(L, object.x);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, object.y);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, object.width);
		lua_setfield(L, -2, "width");
		lua_pushnumber(L, object.height);
		lua_setfield(L, -2, "height");
		lua_pushnumber(L, object.rotation);
		lua_setfield(L, -2, "rotation");
		luax_pushboolean(L, object.visible);
		lua_setfield(L, -2, "visible");
		luax_pushboolean(L, object.point);
		lua_setfield(L, -2, "point");
		luax_pushboolean(L, object.ellipse);
		lua_setfield(L, -2, "ellipse");
		lua_pushinteger(L, object.gid);
		lua_setfield(L, -2, "gid");

		pushPoints(L, object.polygon, "polygon");
		pushPoints(L, object.polyline, "polyline");

		if (object.hasText)
		{
			lua_createtable(L, 0, 13);
			lua_pushlstring(L, object.text.text.data(), object.text.text.size());
			lua_setfield(L, -2, "text");
			lua_pushlstring(L, object.text.fontfamily.data(), object.text.fontfamily.size());
			lua_setfield(L, -2, "fontfamily");
			lua_pushinteger(L, object.text.pixelsize);
			lua_setfield(L, -2, "pixelsize");
			luax_pushboolean(L, object.text.wrap);
			lua_setfield(L, -2, "wrap");
			luax_pushboolean(L, object.text.bold);
			lua_setfield(L, -2, "bold");
			luax_pushboolean(L, object.text.italic);
			lua_setfield(L, -2, "italic");
			luax_pushboolean(L, object.text.underline);
			lua_setfield(L, -2, "underline");
			luax_pushboolean(L, object.text.strikeout);
			lua_setfield(L, -2, "strikeout");
			luax_pushboolean(L, object.text.kerning);
			lua_setfield(L, -2, "kerning");
			lua_pushlstring(L, object.text.halign.data(), object.text.halign.size());
			lua_setfield(L, -2, "halign");
			lua_pushlstring(L, object.text.valign.data(), object.text.valign.size());
			lua_setfield(L, -2, "valign");
			if (object.text.hasColor)
			{
				lua_pushinteger(L, object.text.color);
				lua_setfield(L, -2, "color");
			}
			lua_setfield(L, -2, "text");
		}

		object.properties.push(L);
		lua_setfield(L, -2, "properties");
	}
}

static graphics::Graphics *getGraphics(lua_State *L)
{
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr || !gfx->isCreated())
		luaL_error(L, "Drawing a Tiled layer requires a created love.graphics module");
	return gfx;
}

// --- field access -------------------------------------------------------------------------

// The documented API is field based (map.width, layer.opacity, tileset.image). The type's
// metatable still holds the methods, so __index checks the field names first and falls back
// to a raw lookup on that metatable for everything else.
typedef bool (*FieldPush)(lua_State *L, Object *object, const char *key);

static int fieldIndex(lua_State *L)
{
	FieldPush push = (FieldPush) lua_touserdata(L, lua_upvalueindex(1));
	Object *object = luax_totype<Object>(L, 1);

	if (object != nullptr && push(L, object, luaL_checkstring(L, 2)))
		return 1;

	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(2));
	return 1;
}

static void installFields(lua_State *L, love::Type &type, FieldPush push)
{
	luax_gettypemetatable(L, type);
	lua_pushlightuserdata(L, (void *) push);
	lua_pushvalue(L, -2);
	lua_pushcclosure(L, fieldIndex, 2);
	lua_setfield(L, -2, "__index");
	lua_pop(L, 1);
}

static bool pushMapField(lua_State *L, Object *object, const char *key)
{
	TiledMap *map = static_cast<TiledMap *>(object);

	if (strcmp(key, "width") == 0) lua_pushinteger(L, map->getWidth());
	else if (strcmp(key, "height") == 0) lua_pushinteger(L, map->getHeight());
	else if (strcmp(key, "tilewidth") == 0) lua_pushinteger(L, map->getTileWidth());
	else if (strcmp(key, "tileheight") == 0) lua_pushinteger(L, map->getTileHeight());
	else if (strcmp(key, "layers") == 0) pushLayers(L, map);
	else if (strcmp(key, "tilesets") == 0) pushTilesets(L, map);
	else if (strcmp(key, "properties") == 0) map->getProperties().push(L);
	else return false;

	return true;
}

static bool pushTileLayerField(lua_State *L, Object *object, const char *key)
{
	TiledTileLayer *layer = static_cast<TiledTileLayer *>(object);

	if (strcmp(key, "name") == 0) lua_pushstring(L, layer->getName());
	else if (strcmp(key, "type") == 0) lua_pushliteral(L, "tilelayer");
	else if (strcmp(key, "class") == 0) lua_pushstring(L, layer->getClassName());
	else if (strcmp(key, "visible") == 0) luax_pushboolean(L, layer->isVisible());
	else if (strcmp(key, "opacity") == 0) lua_pushnumber(L, layer->getOpacity());
	else if (strcmp(key, "offsetx") == 0) lua_pushnumber(L, layer->getOffsetX());
	else if (strcmp(key, "offsety") == 0) lua_pushnumber(L, layer->getOffsetY());
	else if (strcmp(key, "width") == 0) lua_pushinteger(L, layer->getMap()->getWidth());
	else if (strcmp(key, "height") == 0) lua_pushinteger(L, layer->getMap()->getHeight());
	else if (strcmp(key, "data") == 0) pushTileData(L, layer);
	else if (strcmp(key, "properties") == 0) layer->getProperties().push(L);
	else return false;

	return true;
}

static bool pushObjectLayerField(lua_State *L, Object *object, const char *key)
{
	TiledObjectLayer *layer = static_cast<TiledObjectLayer *>(object);

	if (strcmp(key, "name") == 0) lua_pushstring(L, layer->getName());
	else if (strcmp(key, "type") == 0) lua_pushliteral(L, "objectgroup");
	else if (strcmp(key, "class") == 0) lua_pushstring(L, layer->getClassName());
	else if (strcmp(key, "visible") == 0) luax_pushboolean(L, layer->isVisible());
	else if (strcmp(key, "opacity") == 0) lua_pushnumber(L, layer->getOpacity());
	else if (strcmp(key, "offsetx") == 0) lua_pushnumber(L, layer->getOffsetX());
	else if (strcmp(key, "offsety") == 0) lua_pushnumber(L, layer->getOffsetY());
	else if (strcmp(key, "objects") == 0) pushObjects(L, layer);
	else if (strcmp(key, "properties") == 0) layer->getProperties().push(L);
	else return false;

	return true;
}

static bool pushTilesetField(lua_State *L, Object *object, const char *key)
{
	TiledTileset *set = static_cast<TiledTileset *>(object);

	if (strcmp(key, "name") == 0) lua_pushstring(L, set->getName());
	else if (strcmp(key, "firstgid") == 0) lua_pushinteger(L, set->getFirstGid());
	else if (strcmp(key, "tilewidth") == 0) lua_pushinteger(L, set->getTileWidth());
	else if (strcmp(key, "tileheight") == 0) lua_pushinteger(L, set->getTileHeight());
	else if (strcmp(key, "tilecount") == 0) lua_pushinteger(L, set->getTileCount());
	else if (strcmp(key, "image") == 0) luax_pushtype(L, set->getImage());
	else return false;

	return true;
}

// --- lovex.tiled --------------------------------------------------------------------------


namespace
{

char TEXTURE_CACHE_REGISTRY_KEY = 0;

int textureCacheGC(lua_State *L)
{
	TiledTextureCache *cache = static_cast<TiledTextureCache *>(lua_touserdata(L, 1));
	if (cache != nullptr)
		cache->~TiledTextureCache();
	return 0;
}

TiledTextureCache *getTextureCache(lua_State *L)
{
	lua_rawgetp(L, LUA_REGISTRYINDEX, &TEXTURE_CACHE_REGISTRY_KEY);
	TiledTextureCache *cache = static_cast<TiledTextureCache *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	return cache;
}

void createTextureCache(lua_State *L)
{
	void *mem = lua_newuserdatauv(L, sizeof(TiledTextureCache), 0);
	new (mem) TiledTextureCache();
	luaL_newmetatable(L, "lovex.TiledTextureCache");
	lua_pushcfunction(L, textureCacheGC);
	lua_setfield(L, -2, "__gc");
	lua_setmetatable(L, -2);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &TEXTURE_CACHE_REGISTRY_KEY);
}

} // namespace

int w_tiled_load(lua_State *L)
{
	const char *filename = luaL_checkstring(L, 1);

	TiledMap *map = nullptr;
	TiledTextureCache *cache = getTextureCache(L);
	luax_catchexcept(L, [&]() { map = TiledMap::load(filename, cache); });

	luax_pushtype(L, map);
	map->release();
	return 1;
}

// --- lovex.TiledMap -----------------------------------------------------------------------

int w_TiledMap_getWidth(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledmap(L, 1)->getWidth());
	return 1;
}

int w_TiledMap_getHeight(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledmap(L, 1)->getHeight());
	return 1;
}

int w_TiledMap_getTileWidth(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledmap(L, 1)->getTileWidth());
	return 1;
}

int w_TiledMap_getTileHeight(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledmap(L, 1)->getTileHeight());
	return 1;
}

int w_TiledMap_getProperties(lua_State *L)
{
	luax_checktiledmap(L, 1)->getProperties().push(L);
	return 1;
}

int w_TiledMap_getLayers(lua_State *L)
{
	pushLayers(L, luax_checktiledmap(L, 1));
	return 1;
}

int w_TiledMap_getTilesets(lua_State *L)
{
	pushTilesets(L, luax_checktiledmap(L, 1));
	return 1;
}

int w_TiledMap_getLayer(lua_State *L)
{
	TiledMap *map = luax_checktiledmap(L, 1);
	const char *name = luaL_checkstring(L, 2);

	TiledLayer *layer = map->findLayer(name);
	if (layer == nullptr)
	{
		lua_pushnil(L);
		return 1;
	}

	pushLayer(L, layer);
	return 1;
}

// --- lovex.TiledTileset -------------------------------------------------------------------

int w_TiledTileset_getName(lua_State *L)
{
	const char *name = luax_checktiledtileset(L, 1)->getName();
	lua_pushstring(L, name);
	return 1;
}

int w_TiledTileset_getFirstGid(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledtileset(L, 1)->getFirstGid());
	return 1;
}

int w_TiledTileset_getTileWidth(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledtileset(L, 1)->getTileWidth());
	return 1;
}

int w_TiledTileset_getTileHeight(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledtileset(L, 1)->getTileHeight());
	return 1;
}

int w_TiledTileset_getTileCount(lua_State *L)
{
	lua_pushinteger(L, luax_checktiledtileset(L, 1)->getTileCount());
	return 1;
}

int w_TiledTileset_getImage(lua_State *L)
{
	luax_pushtype(L, luax_checktiledtileset(L, 1)->getImage());
	return 1;
}

// --- lovex.TiledTileLayer -----------------------------------------------------------------

int w_TiledTileLayer_getName(lua_State *L)
{
	lua_pushstring(L, luax_checktiledtilelayer(L, 1)->getName());
	return 1;
}

int w_TiledTileLayer_getWidth(lua_State *L)
{
	TiledTileLayer *layer = luax_checktiledtilelayer(L, 1);
	lua_pushinteger(L, layer->getMap()->getWidth());
	return 1;
}

int w_TiledTileLayer_getHeight(lua_State *L)
{
	TiledTileLayer *layer = luax_checktiledtilelayer(L, 1);
	lua_pushinteger(L, layer->getMap()->getHeight());
	return 1;
}

int w_TiledTileLayer_getProperties(lua_State *L)
{
	luax_checktiledtilelayer(L, 1)->getProperties().push(L);
	return 1;
}

int w_TiledTileLayer_getData(lua_State *L)
{
	pushTileData(L, luax_checktiledtilelayer(L, 1));
	return 1;
}

// draw(), draw(x, y), draw(x, y, scale) and draw(transform) share one path: the
// transform is applied by the graphics module, so the layer only builds matrices.
int w_TiledTileLayer_draw(lua_State *L)
{
	TiledTileLayer *layer = luax_checktiledtilelayer(L, 1);
	graphics::Graphics *gfx = getGraphics(L);

	Matrix4 transform;

	if (lua_isnoneornil(L, 2))
		transform = Matrix4();
	else if (luax_istype(L, 2, math::Transform::type))
		transform = luax_checktype<math::Transform>(L, 2)->getMatrix();
	else
	{
		luaL_checktype(L, 2, LUA_TNUMBER);
		luaL_checktype(L, 3, LUA_TNUMBER);

		float x = static_cast<float>(luaL_checknumber(L, 2));
		float y = static_cast<float>(luaL_checknumber(L, 3));
		float scale = static_cast<float>(luaL_optnumber(L, 4, 1.0));

		if (scale != 1.0f)
			transform = Matrix4(0.0f, 0.0f, 0.0f, scale, scale, 0.0f, 0.0f, 0.0f, 0.0f);
		transform = Matrix4(x, y, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f) * transform;
	}

	layer->draw(gfx, transform);
	return 0;
}

// --- lovex.TiledObjectLayer ---------------------------------------------------------------

int w_TiledObjectLayer_getName(lua_State *L)
{
	lua_pushstring(L, luax_checktiledobjectlayer(L, 1)->getName());
	return 1;
}

int w_TiledObjectLayer_getObjects(lua_State *L)
{
	pushObjects(L, luax_checktiledobjectlayer(L, 1));
	return 1;
}

int w_TiledObjectLayer_getProperties(lua_State *L)
{
	luax_checktiledobjectlayer(L, 1)->getProperties().push(L);
	return 1;
}

// --- registration -------------------------------------------------------------------------

static const luaL_Reg w_TiledMap_functions[] =
{
	{ "getWidth", w_TiledMap_getWidth },
	{ "getHeight", w_TiledMap_getHeight },
	{ "getTileWidth", w_TiledMap_getTileWidth },
	{ "getTileHeight", w_TiledMap_getTileHeight },
	{ "getProperties", w_TiledMap_getProperties },
	{ "getLayers", w_TiledMap_getLayers },
	{ "getTilesets", w_TiledMap_getTilesets },
	{ "getLayer", w_TiledMap_getLayer },
	{ 0, 0 }
};

static const luaL_Reg w_TiledTileset_functions[] =
{
	{ "getName", w_TiledTileset_getName },
	{ "getFirstGid", w_TiledTileset_getFirstGid },
	{ "getTileWidth", w_TiledTileset_getTileWidth },
	{ "getTileHeight", w_TiledTileset_getTileHeight },
	{ "getTileCount", w_TiledTileset_getTileCount },
	{ "getImage", w_TiledTileset_getImage },
	{ 0, 0 }
};

static const luaL_Reg w_TiledTileLayer_functions[] =
{
	{ "getName", w_TiledTileLayer_getName },
	{ "getWidth", w_TiledTileLayer_getWidth },
	{ "getHeight", w_TiledTileLayer_getHeight },
	{ "getProperties", w_TiledTileLayer_getProperties },
	{ "getData", w_TiledTileLayer_getData },
	{ "draw", w_TiledTileLayer_draw },
	{ 0, 0 }
};

static const luaL_Reg w_TiledObjectLayer_functions[] =
{
	{ "getName", w_TiledObjectLayer_getName },
	{ "getObjects", w_TiledObjectLayer_getObjects },
	{ "getProperties", w_TiledObjectLayer_getProperties },
	{ 0, 0 }
};

int w_tiled_clearTextureCache(lua_State *L)
{
	if (TiledTextureCache *cache = getTextureCache(L))
		cache->clear();
	return 0;
}

static const luaL_Reg tiled_functions[] =
{
	{ "load", w_tiled_load },
	{ "clearTextureCache", w_tiled_clearTextureCache },
	{ 0, 0 }
};

// The module is not a love.* module, so it is built by hand instead of through
// luax_register_module: the object types are registered as usertypes, then the
// function table is installed at lovex.tiled.
extern "C" int luaopen_lovex_tiled(lua_State *L)
{
	luax_register_type(L, &TiledMap::type, w_TiledMap_functions, nullptr);
	luax_register_type(L, &TiledTileset::type, w_TiledTileset_functions, nullptr);
	luax_register_type(L, &TiledTileLayer::type, w_TiledTileLayer_functions, nullptr);
	luax_register_type(L, &TiledObjectLayer::type, w_TiledObjectLayer_functions, nullptr);

	createTextureCache(L);

	installFields(L, TiledMap::type, pushMapField);
	installFields(L, TiledTileset::type, pushTilesetField);
	installFields(L, TiledTileLayer::type, pushTileLayerField);
	installFields(L, TiledObjectLayer::type, pushObjectLayerField);

	luax_insistglobal(L, "lovex");
	lua_newtable(L);
	luax_setfuncs(L, tiled_functions);
	lua_pushvalue(L, -1);
	lua_setfield(L, -3, "tiled");
	lua_remove(L, -2);
	return 1;
}

} // lovex
} // love
