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

// LOVE
#include "common/Object.h"
#include "common/Matrix.h"
#include "common/Color.h"
#include "common/Reference.h"
#include "common/runtime.h"
#include "graphics/Texture.h"
#include "graphics/Quad.h"

// STD
#include <string>
#include <vector>
#include <cstdint>

namespace love
{

namespace graphics { class Graphics; }

namespace lovex
{

// Tiled property values keep their JSON type so Lua sees a boolean, number or string
// rather than a stringified copy.
struct TiledProperty
{
	enum Kind { BOOL, INT, FLOAT, STRING };

	std::string name;
	Kind kind = STRING;
	bool b = false;
	int64_t i = 0;
	double d = 0.0;
	std::string s;
};

// A Lua value that is built once and handed out again on every later read. The map, its
// layer and tileset arrays, every layer's data and objects, and every property table are
// therefore one fixed reference: `map.layers == map.layers`, and a write to one survives.
class LuaRef
{
public:

	LuaRef() = default;
	LuaRef(const LuaRef &) = delete;
	LuaRef &operator=(const LuaRef &) = delete;
	LuaRef(LuaRef &&other) noexcept : ref(other.ref) { other.ref = nullptr; }
	LuaRef &operator=(LuaRef &&other) noexcept
	{
		if (this != &other)
		{
			clear();
			ref = other.ref;
			other.ref = nullptr;
		}
		return *this;
	}

	~LuaRef();

	// Pushes the cached value, building it with the given function on first use.
	template <typename F>
	void push(lua_State *L, F build)
	{
		if (ref != nullptr)
		{
			ref->push(L);
			return;
		}

		build();
		ref = new Reference(L); // pins the state and pops the value
		ref->push(L);           // hand the same value back to the caller
	}

	void clear();
	bool valid() const { return ref != nullptr; }

private:

	Reference *ref = nullptr;
};

// A property set plus the Lua table that represents it.
class Properties
{
public:

	void set(const std::vector<TiledProperty> &values);
	void clear();

	const std::vector<TiledProperty> &get() const { return values; }

	void push(lua_State *L);

private:

	std::vector<TiledProperty> values;
	LuaRef table;
};

// Read-only data model for one loaded Tiled map. Everything the game can see is plain
// Lua data or a drawable object, so the module stores only what it needs to draw.
struct TiledTile
{
	int col;
	int row;
	int tilesetIndex;
	int localId;
	bool flipH;
	bool flipV;
};

class TiledTileset : public Object
{
public:

	static love::Type type;

	TiledTileset(const std::string &name, int firstgid, int tilewidth, int tileheight,
		int columns, int rows, int margin, int spacing, const std::string &imagePath,
		graphics::Texture *image);

	virtual ~TiledTileset();

	const char *getName() const { return name.c_str(); }
	int getFirstGid() const { return firstgid; }
	int getTileCount() const { return tilecount; }
	int getTileWidth() const { return tilewidth; }
	int getTileHeight() const { return tileheight; }
	graphics::Texture *getImage() const { return image.get(); }

	// Cached quads for every tile in the sheet, indexed from zero.
	graphics::Quad *getQuad(int localId) const;

	// Takes ownership of the quad and keeps it alive with the tileset.
	void addQuad(graphics::Quad *quad);

	bool isGidInTileset(int gid) const { return gid >= firstgid && gid < firstgid + tilecount; }
	int getLocalId(int gid) const { return gid - firstgid; }

private:

	std::string name;
	int firstgid, tilewidth, tileheight, tilecount;
	int columns, rows, margin, spacing;
	std::string imagePath;
	StrongRef<graphics::Texture> image;
	std::vector<StrongRef<graphics::Quad>> quads;
};

class TiledMap;

// Shared base so a map can hold both layer kinds in one list and a caller can tell
// them apart without RTTI or Type juggling.
class TiledLayer : public Object
{
public:

	virtual ~TiledLayer() {}

	const char *getName() const { return name.c_str(); }
	const char *getClassName() const { return className.c_str(); }
	bool isTileLayer() const { return tileLayer; }
	bool isVisible() const { return visible; }
	double getOpacity() const { return opacity; }
	double getOffsetX() const { return offsetx; }
	double getOffsetY() const { return offsety; }

	void setMetadata(const std::string &name, const std::string &className, bool tileLayer,
		bool visible, double opacity, double offsetx, double offsety);
	void setProperties(const std::vector<TiledProperty> &props) { properties.set(props); }
	Properties &getProperties() { return properties; }

protected:

	std::string name;
	std::string className;
	bool tileLayer = false;
	bool visible = true;
	double opacity = 1.0;
	double offsetx = 0.0, offsety = 0.0;
	Properties properties;
};

class TiledTileLayer : public TiledLayer
{
public:

	static love::Type type;

	TiledTileLayer(TiledMap *map, const std::string &name);
	virtual ~TiledTileLayer();

	TiledMap *getMap() const { return map; }

	void setData(const std::vector<int64_t> &gids);
	const std::vector<int64_t> &getData() const { return data; }

	LuaRef dataTable; // the cached Lua array of tile IDs
	const std::vector<TiledTile> &getTiles() const { return tiles; }

	// Draws every non-empty tile with the given transform.
	void draw(graphics::Graphics *gfx, const Matrix4 &transform);

	// Resolves the raw tile IDs into drawable tiles. Called once by the loader.
	void decode();

private:

	TiledMap *map;
	std::vector<int64_t> data;
	std::vector<TiledTile> tiles;
};

// Text objects carry their own formatting; the fields mirror the Tiled JSON names so a
// game can pass them straight to love.graphics or ignore them.
struct TiledText
{
	std::string text;
	std::string fontfamily;
	int pixelsize = 16;
	bool wrap = false;
	bool bold = false;
	bool italic = false;
	bool underline = false;
	bool strikeout = false;
	bool kerning = true;
	bool hasColor = false;
	uint32_t color = 0;
	std::string halign;
	std::string valign;
};

class TiledObject
{
public:

	std::string name;
	std::string type;
	int id = 0;
	int gid = 0;
	double x = 0, y = 0, width = 0, height = 0, rotation = 0;
	bool point = false;
	bool ellipse = false;
	bool visible = true;
	bool hasText = false;
	TiledText text;
	std::vector<std::pair<double, double>> polygon;
	std::vector<std::pair<double, double>> polyline;
	Properties properties;
	LuaRef table; // the Lua table this object was pushed as
};

class TiledObjectLayer : public TiledLayer
{
public:

	static love::Type type;

	TiledObjectLayer(const std::string &name);

	std::vector<TiledObject> &getObjects() { return objects; }
	const std::vector<TiledObject> &getObjects() const { return objects; }

	LuaRef objectTable;

private:

	std::vector<TiledObject> objects;
};

class TiledTextureCache;

class TiledMap : public Object
{
public:

	static love::Type type;

	// Loads a .tmj or .json file through love.filesystem. Throws love::Exception.
	// A non-null cache shares tileset textures between loads of the same path.
	static TiledMap *load(const std::string &filename, TiledTextureCache *textureCache = nullptr);

	TiledMap();
	virtual ~TiledMap();

	void setDimensions(int width, int height, int tilewidth, int tileheight);
	void setProperties(const std::vector<TiledProperty> &props) { properties.set(props); }

	int getWidth() const { return width; }
	int getHeight() const { return height; }
	int getTileWidth() const { return tilewidth; }
	int getTileHeight() const { return tileheight; }
	Properties &getProperties() { return properties; }
	LuaRef &getLayersTable() { return layersTable; }
	LuaRef &getTilesetsTable() { return tilesetsTable; }

	void addTileset(TiledTileset *set);
	void addLayer(TiledLayer *layer);

	const std::vector<StrongRef<TiledTileset>> &getTilesets() const { return tilesets; }
	const std::vector<StrongRef<TiledLayer>> &getLayers() const { return layers; }

	// Returns nullptr when the name is unknown.
	TiledLayer *findLayer(const std::string &name) const;

	// Resolves a global tile ID to the tileset that owns it. Throws when no tileset does.
	TiledTileset *getTilesetForGid(int gid) const;

	// Index of a tileset inside getTilesets(), or -1 when it is not part of this map.
	int getTilesetIndexOf(const TiledTileset *set) const;

private:

	int width = 0, height = 0, tilewidth = 0, tileheight = 0;
	Properties properties;
	LuaRef layersTable;
	LuaRef tilesetsTable;
	std::vector<StrongRef<TiledTileset>> tilesets;
	std::vector<StrongRef<TiledLayer>> layers;
};

} // lovex
} // love
