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
#include "Tiled.h"
#include "TiledImageLoader.h"
#include "common/Exception.h"
#include "common/Module.h"
#include "filesystem/Filesystem.h"
#include "filesystem/FileData.h"
#include "image/Image.h"
#include "graphics/Graphics.h"

// RapidJSON
#define RAPIDJSON_HAS_STDSTRING 1
#include "rapidjson/document.h"

// C
#include <cmath>
#include <cstdlib>
#include <functional>
#include <cstring>

namespace love
{
namespace lovex
{

namespace
{

// Tiled packs flip flags into the tile ID's high bits: horizontal 0x80000000,
// vertical 0x40000000, diagonal 0x20000000, hexagonal 0x10000000.
const uint32_t FLAG_FLIP_H = 0x80000000u;
const uint32_t FLAG_FLIP_V = 0x40000000u;
const uint32_t FLAG_FLIP_D = 0x20000000u;
const uint32_t FLAG_FLIP_HEX = 0x10000000u;
const uint32_t GID_MASK = 0x0FFFFFFFu;

using rapidjson::Value;

[[noreturn]] void fail(const std::string &message)
{
	throw love::Exception("%s", message.c_str());
}

std::string optionalString(const Value &v, const char *key, const std::string &fallback)
{
	auto it = v.FindMember(key);
	if (it == v.MemberEnd() || it->value.IsNull())
		return fallback;
	if (!it->value.IsString())
		fail(std::string("Tiled field '") + key + "' must be a string");
	return std::string(it->value.GetString(), it->value.GetStringLength());
}

std::string requireString(const Value &v, const char *key, const char *what)
{
	auto it = v.FindMember(key);
	if (it == v.MemberEnd() || !it->value.IsString())
		fail(std::string(what) + " is missing a string '" + key + "'");
	return std::string(it->value.GetString(), it->value.GetStringLength());
}

double optionalNumber(const Value &v, const char *key, double fallback)
{
	auto it = v.FindMember(key);
	if (it == v.MemberEnd() || it->value.IsNull())
		return fallback;
	if (!it->value.IsNumber())
		fail(std::string("Tiled field '") + key + "' must be a number");
	double value = it->value.GetDouble();
	if (!std::isfinite(value))
		fail(std::string("Tiled field '") + key + "' must be finite");
	return value;
}

bool optionalBool(const Value &v, const char *key, bool fallback)
{
	auto it = v.FindMember(key);
	if (it == v.MemberEnd() || it->value.IsNull())
		return fallback;
	if (!it->value.IsBool())
		fail(std::string("Tiled field '") + key + "' must be a boolean");
	return it->value.GetBool();
}

int optionalInt(const Value &v, const char *key, int fallback)
{
	auto it = v.FindMember(key);
	if (it == v.MemberEnd() || it->value.IsNull())
		return fallback;
	if (it->value.IsInt())
		return it->value.GetInt();
	if (it->value.IsNumber())
	{
		double value = it->value.GetDouble();
		if (std::isfinite(value) && std::floor(value) == value && value >= (double) std::numeric_limits<int>::min() && value <= (double) std::numeric_limits<int>::max())
			return (int) value;
	}
	fail(std::string("Tiled field '") + key + "' must be an integer");
}

int requireInt(const Value &v, const char *key, const char *what)
{
	auto it = v.FindMember(key);
	if (it == v.MemberEnd() || !it->value.IsInt())
		fail(std::string(what) + " is missing an integer '" + key + "'");
	return it->value.GetInt();
}

// Tiled object and layer properties are an array of {name, type, value} entries. The
// type is kept so the Lua side receives a boolean, number or string.
void readProperties(const Value &v, std::vector<TiledProperty> &out)
{
	auto it = v.FindMember("properties");
	if (it == v.MemberEnd() || !it->value.IsArray())
		return;

	for (const auto &property : it->value.GetArray())
	{
		TiledProperty item;
		item.name = requireString(property, "name", "A Tiled property");

		auto valueIt = property.FindMember("value");
		if (valueIt == property.MemberEnd())
			continue;

		if (valueIt->value.IsString())
		{
			item.kind = TiledProperty::STRING;
			item.s = std::string(valueIt->value.GetString(), valueIt->value.GetStringLength());
		}
		else if (valueIt->value.IsBool())
		{
			item.kind = TiledProperty::BOOL;
			item.b = valueIt->value.GetBool();
		}
		else if (valueIt->value.IsInt64())
		{
			item.kind = TiledProperty::INT;
			item.i = valueIt->value.GetInt64();
		}
		else if (valueIt->value.IsNumber())
		{
			item.kind = TiledProperty::FLOAT;
			item.d = valueIt->value.GetDouble();
		}
		else
			continue;

		out.push_back(std::move(item));
	}
}

// Resolves a path relative to the file that names it, rejecting paths that climb
// above the game directory. Mirrors what the loader itself accepts.
std::string resolvePath(const std::string &baseDir, const std::string &path)
{
	std::string combined = baseDir.empty() ? path : baseDir + "/" + path;
	std::vector<std::string> parts;

	size_t start = 0;
	while (start <= combined.size())
	{
		size_t end = combined.find('/', start);
		if (end == std::string::npos)
			end = combined.size();

		std::string part = combined.substr(start, end - start);
		if (part == "..")
		{
			if (parts.empty())
				fail("Tiled image path escapes the game directory: " + path);
			parts.pop_back();
		}
		else if (!part.empty() && part != ".")
			parts.push_back(part);

		start = end + 1;
	}

	std::string result;
	for (size_t i = 0; i < parts.size(); i++)
	{
		if (i > 0)
			result += '/';
		result += parts[i];
	}
	return result;
}

std::string directoryOf(const std::string &path)
{
	size_t slash = path.find_last_of('/');
	return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

} // namespace

// --- cached Lua references ----------------------------------------------------------------

LuaRef::~LuaRef()
{
	clear();
}

void LuaRef::clear()
{
	if (ref != nullptr)
	{
		ref->unref();
		delete ref;
		ref = nullptr;
	}
}

void Properties::set(const std::vector<TiledProperty> &newValues)
{
	values = newValues;
	table.clear();
}

void Properties::clear()
{
	values.clear();
	table.clear();
}

love::Type TiledMap::type("lovex.TiledMap", &Object::type);
love::Type TiledTileset::type("lovex.TiledTileset", &Object::type);
love::Type TiledTileLayer::type("lovex.TiledTileLayer", &Object::type);
love::Type TiledObjectLayer::type("lovex.TiledObjectLayer", &Object::type);

// --- TiledTileset -------------------------------------------------------------------------

TiledTileset::TiledTileset(const std::string &name, int firstgid, int tilewidth, int tileheight,
	int columns, int rows, int margin, int spacing, const std::string &imagePath,
	graphics::Texture *image)
	: name(name), firstgid(firstgid), tilewidth(tilewidth), tileheight(tileheight)
	, columns(columns), rows(rows), margin(margin), spacing(spacing)
	, imagePath(imagePath), image(image)
{
	tilecount = columns * rows;
	quads.reserve(tilecount);
}

TiledTileset::~TiledTileset()
{
}

void TiledTileset::addQuad(graphics::Quad *quad)
{
	// The caller releases its own reference after this call, so the tileset keeps one.
	quads.emplace_back(quad, Acquire::RETAIN);
}

graphics::Quad *TiledTileset::getQuad(int localId) const
{
	if (localId < 0 || localId >= tilecount)
		return nullptr;
	return quads[localId].get();
}

void TiledLayer::setMetadata(const std::string &name, const std::string &className, bool tileLayer,
	bool isVisible, double layerOpacity, double ox, double oy)
{
	this->name = name;
	this->className = className;
	this->tileLayer = tileLayer;
	this->visible = isVisible;
	this->opacity = layerOpacity;
	this->offsetx = ox;
	this->offsety = oy;
}

// --- TiledTileLayer -----------------------------------------------------------------------

TiledTileLayer::TiledTileLayer(TiledMap *map, const std::string &name)
	: map(map)
{
	setMetadata(name, "", true, true, 1.0, 0.0, 0.0);
}

TiledTileLayer::~TiledTileLayer()
{
}

void TiledTileLayer::setData(const std::vector<int64_t> &gids)
{
	data = gids;
	tiles.clear();
}

void TiledTileLayer::decode()
{
	if (map == nullptr)
		return;

	// Decode once at load time so drawing never re-reads the raw tile data.
	tiles.clear();
	for (size_t i = 0; i < data.size(); i++)
	{
		uint32_t raw = static_cast<uint32_t>(data[i]);
		uint32_t gid = raw & GID_MASK;
		if (gid == 0)
			continue;

		if ((raw & (FLAG_FLIP_D | FLAG_FLIP_HEX)) != 0)
			fail("Diagonal and hexagonal Tiled tile flips are not supported");

		TiledTileset *set = map->getTilesetForGid(static_cast<int>(gid));
		tiles.push_back({ static_cast<int>(i % static_cast<size_t>(map->getWidth())),
			static_cast<int>(i / static_cast<size_t>(map->getWidth())),
			map->getTilesetIndexOf(set), set->getLocalId(static_cast<int>(gid)),
			(raw & FLAG_FLIP_H) != 0, (raw & FLAG_FLIP_V) != 0 });
	}

	if (tiles.empty())
		return;
}

void TiledTileLayer::draw(graphics::Graphics *gfx, const Matrix4 &transform)
{
	if (map == nullptr || !isVisible())
		return;

	const int tileWidth = map->getTileWidth();
	const int tileHeight = map->getTileHeight();
	const auto &tilesets = map->getTilesets();

	Colorf previous = gfx->getColor();
	if (opacity < 1.0)
		gfx->setColor(Colorf(previous.r, previous.g, previous.b, previous.a * static_cast<float>(opacity)));

	for (const auto &tile : tiles)
	{
		TiledTileset *set = tilesets[tile.tilesetIndex].get();
		graphics::Quad *quad = set->getQuad(tile.localId);
		if (quad == nullptr)
			continue;

		double x = getOffsetX() + static_cast<double>(tile.col * tileWidth);
		double y = getOffsetY() + static_cast<double>(tile.row * tileHeight);
		double sx = tile.flipH ? -1.0 : 1.0;
		double sy = tile.flipV ? -1.0 : 1.0;

		if (tile.flipH)
			x += set->getTileWidth();
		if (tile.flipV)
			y += set->getTileHeight();

		Matrix4 m(static_cast<float>(x), static_cast<float>(y), 0.0f,
			static_cast<float>(sx), static_cast<float>(sy), 0.0f, 0.0f, 0.0f, 0.0f);

		gfx->draw(set->getImage(), quad, transform * m);
	}

	if (opacity < 1.0)
		gfx->setColor(previous);
}

// --- TiledObjectLayer ---------------------------------------------------------------------

TiledObjectLayer::TiledObjectLayer(const std::string &name)
{
	setMetadata(name, "", false, true, 1.0, 0.0, 0.0);
}

// --- TiledMap -----------------------------------------------------------------------------

TiledMap::TiledMap()
{
}

TiledMap::~TiledMap()
{
}

void TiledMap::setDimensions(int w, int h, int tw, int th)
{
	width = w;
	height = h;
	tilewidth = tw;
	tileheight = th;
}

void TiledMap::addTileset(TiledTileset *set)
{
	tilesets.emplace_back(set);

	// Keep tilesets ordered by first GID so a lookup can walk them once.
	std::sort(tilesets.begin(), tilesets.end(), [](const StrongRef<TiledTileset> &a, const StrongRef<TiledTileset> &b) {
		return a->getFirstGid() < b->getFirstGid();
	});
}

void TiledMap::addLayer(TiledLayer *layer)
{
	layers.emplace_back(layer);
}

TiledLayer *TiledMap::findLayer(const std::string &name) const
{
	for (const auto &layer : layers)
	{
		if (name == layer->getName())
			return layer.get();
	}
	return nullptr;
}

int TiledMap::getTilesetIndexOf(const TiledTileset *set) const
{
	for (size_t i = 0; i < tilesets.size(); i++)
	{
		if (tilesets[i].get() == set)
			return static_cast<int>(i);
	}
	return -1;
}

TiledMap *TiledMap::load(const std::string &filename, TiledTextureCache *textureCache)
{
	auto filesystem = Module::getInstance<filesystem::Filesystem>(Module::M_FILESYSTEM);
	auto imageModule = Module::getInstance<image::Image>(Module::M_IMAGE);
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);

	if (filesystem == nullptr)
		fail("lovex.tiled.load requires the love.filesystem module");
	if (imageModule == nullptr)
		fail("lovex.tiled.load requires the love.image module");
	if (gfx == nullptr || !gfx->isCreated())
		fail("lovex.tiled.load requires a created love.graphics module");

	// Read the whole document through love.filesystem so mounted archives and the
	// fused game package resolve exactly as every other asset does.
	StrongRef<filesystem::FileData> fileData(filesystem->read(filename.c_str()), Acquire::NORETAIN);
	if (fileData.get() == nullptr)
		fail("Could not open Tiled map: " + filename);

	rapidjson::Document doc;
	doc.Parse(static_cast<const char *>(fileData->getData()), fileData->getSize());
	if (doc.HasParseError())
		fail("Tiled map is not valid JSON: " + filename);
	if (!doc.IsObject())
		fail("Tiled map must be a JSON object: " + filename);

	std::string orientation = optionalString(doc, "orientation", "orthogonal");
	if (orientation != "orthogonal")
		fail("Only orthogonal Tiled maps are supported: " + filename);
	if (optionalBool(doc, "infinite", false))
		fail("Infinite Tiled maps are not supported: " + filename);

	const std::string baseDir = directoryOf(filename);

	StrongRef<TiledMap> map(new TiledMap(), Acquire::NORETAIN);
	int mapWidth = requireInt(doc, "width", "Tiled map");
	int mapHeight = requireInt(doc, "height", "Tiled map");
	int mapTileWidth = requireInt(doc, "tilewidth", "Tiled map");
	int mapTileHeight = requireInt(doc, "tileheight", "Tiled map");
	if (mapWidth <= 0 || mapHeight <= 0 || mapTileWidth <= 0 || mapTileHeight <= 0)
		fail("Tiled map dimensions and tile sizes must be positive: " + filename);
	if ((int64_t) mapWidth * (int64_t) mapHeight > 64ll * 1024ll * 1024ll)
		fail("Tiled map has too many tiles: " + filename);
	map->setDimensions(mapWidth, mapHeight, mapTileWidth, mapTileHeight);

	{
		std::vector<TiledProperty> properties;
		readProperties(doc, properties);
		map->setProperties(properties);
	}

	// Tilesets: each one must carry its own image, so the loader never has to resolve a .tsx.
	auto tilesetsIt = doc.FindMember("tilesets");
	if (tilesetsIt != doc.MemberEnd() && tilesetsIt->value.IsArray())
	{
		for (const auto &raw : tilesetsIt->value.GetArray())
		{
			if (raw.HasMember("source"))
				fail("Tileset '" + optionalString(raw, "source", "?") +
					"' is referenced, not embedded. Re-export the map with embedded tilesets.");

			std::string name = optionalString(raw, "name", "");
			int firstgid = requireInt(raw, "firstgid", "A Tiled tileset");
			int tilewidth = requireInt(raw, "tilewidth", "A Tiled tileset");
			int tileheight = requireInt(raw, "tileheight", "A Tiled tileset");
			int margin = optionalInt(raw, "margin", 0);
			int spacing = optionalInt(raw, "spacing", 0);
			std::string imagePath = requireString(raw, "image", "A Tiled tileset");
			if (firstgid <= 0 || tilewidth <= 0 || tileheight <= 0 || margin < 0 || spacing < 0)
				fail("Tiled tileset sizes must be positive and margin/spacing non-negative: " + name);

			std::string resolvedImage = resolvePath(baseDir, imagePath);
			graphics::Texture *texture = textureCache ? textureCache->load(resolvedImage)
				: loadTilesetImage(resolvedImage);
			if (texture == nullptr)
				fail("Could not load Tiled tileset image: " + imagePath);

			StrongRef<graphics::Texture> image(texture, Acquire::NORETAIN);
			int64_t strideX = (int64_t) tilewidth + spacing;
			int64_t strideY = (int64_t) tileheight + spacing;
			int64_t availW = (int64_t) image->getWidth() - 2ll * margin + spacing;
			int64_t availH = (int64_t) image->getHeight() - 2ll * margin + spacing;
			int64_t cols64 = availW > 0 ? availW / strideX : 0;
			int64_t rows64 = availH > 0 ? availH / strideY : 0;
			if (cols64 <= 0 || rows64 <= 0)
				fail("Tiled tileset image is smaller than one tile: " + imagePath);
			if (cols64 > 65535 || rows64 > 65535 || cols64 * rows64 > 1024ll * 1024ll)
				fail("Tiled tileset has too many tiles: " + imagePath);
			int columns = (int) cols64;
			int rows = (int) rows64;

			StrongRef<TiledTileset> set(new TiledTileset(name, firstgid, tilewidth, tileheight,
				columns, rows, margin, spacing, imagePath, image.get()), Acquire::NORETAIN);

			// Quads are built once here; drawing then costs one lookup per tile.
			for (int id = 0; id < columns * rows; id++)
			{
				graphics::Quad::Viewport view = {};
				view.x = margin + (id % columns) * (tilewidth + spacing);
				view.y = margin + (id / columns) * (tileheight + spacing);
				view.w = tilewidth;
				view.h = tileheight;

				graphics::Quad *quad = new graphics::Quad(view, image->getWidth(), image->getHeight());
				set->addQuad(quad);
				quad->release();
			}

			map->addTileset(set.get());
		}
	}

	// Layers are parsed recursively: a group contributes its offsets, visibility and
	// opacity to its children, and the map keeps one flat list in draw order.
	std::function<void(const Value &, double, double, bool, double)> parseLayer =
		[&](const Value &raw, double baseOffsetX, double baseOffsetY, bool parentVisible, double parentOpacity)
	{
		std::string type = requireString(raw, "type", "A Tiled layer");
		std::string name = optionalString(raw, "name", "");

		if (optionalNumber(raw, "x", 0) != 0 || optionalNumber(raw, "y", 0) != 0)
			fail("Non-zero Tiled layer x/y is not supported; use pixel offsets: " + name);

		bool visible = parentVisible && optionalBool(raw, "visible", true);
		double opacity = parentOpacity * optionalNumber(raw, "opacity", 1.0);
		double offsetx = baseOffsetX + optionalNumber(raw, "offsetx", 0);
		double offsety = baseOffsetY + optionalNumber(raw, "offsety", 0);
		std::string className = optionalString(raw, "class", "");

		if (type == "group")
		{
			auto children = raw.FindMember("layers");
			if (children != raw.MemberEnd() && children->value.IsArray())
			{
				for (const auto &child : children->value.GetArray())
					parseLayer(child, offsetx, offsety, visible, opacity);
			}
			return;
		}

		if (type == "tilelayer")
		{
			StrongRef<TiledTileLayer> layer(new TiledTileLayer(map.get(), name), Acquire::NORETAIN);
			layer->setMetadata(name, className, true, visible, opacity, offsetx, offsety);

			auto dataIt = raw.FindMember("data");
			if (dataIt == raw.MemberEnd() || !dataIt->value.IsArray())
				fail("Tiled tile layer has no data array: " + name);

			std::vector<int64_t> gids;
			gids.reserve(dataIt->value.Size());
			for (const auto &v : dataIt->value.GetArray())
			{
				if (!v.IsInt64())
					fail("Tiled tile data must contain numeric IDs: " + name);
				gids.push_back(v.GetInt64());
			}

			if (gids.size() != static_cast<size_t>(map->getWidth()) * static_cast<size_t>(map->getHeight()))
				fail("Tiled tile layer has an invalid data length: " + name);

			std::vector<TiledProperty> properties;
			readProperties(raw, properties);
			layer->setProperties(properties);
			layer->setData(gids);
			layer->decode();
			map->addLayer(layer.get());
		}
		else if (type == "objectgroup")
		{
			StrongRef<TiledObjectLayer> layer(new TiledObjectLayer(name), Acquire::NORETAIN);
			layer->setMetadata(name, className, false, visible, opacity, offsetx, offsety);

			std::vector<TiledProperty> properties;
			readProperties(raw, properties);
			layer->setProperties(properties);

			auto objectsIt = raw.FindMember("objects");
			if (objectsIt != raw.MemberEnd() && objectsIt->value.IsArray())
			{
				for (const auto &rawObject : objectsIt->value.GetArray())
				{
					TiledObject object;
					object.id = static_cast<int>(optionalNumber(rawObject, "id", 0));
					object.name = optionalString(rawObject, "name", "");
					object.type = optionalString(rawObject, "type", "");
					object.gid = static_cast<int>(optionalNumber(rawObject, "gid", 0));
					object.x = optionalNumber(rawObject, "x", 0) + offsetx;
					object.y = optionalNumber(rawObject, "y", 0) + offsety;
					object.width = optionalNumber(rawObject, "width", 0);
					object.height = optionalNumber(rawObject, "height", 0);
					object.rotation = optionalNumber(rawObject, "rotation", 0);
					object.visible = optionalBool(rawObject, "visible", true);
					object.point = optionalBool(rawObject, "point", false);
					object.ellipse = optionalBool(rawObject, "ellipse", false);

					auto readPoints = [&rawObject](const char *key, std::vector<std::pair<double, double>> &out)
					{
						auto it = rawObject.FindMember(key);
						if (it == rawObject.MemberEnd() || !it->value.IsArray())
							return;
						for (const auto &point : it->value.GetArray())
						{
							if (!point.IsObject())
								continue;
							out.emplace_back(optionalNumber(point, "x", 0), optionalNumber(point, "y", 0));
						}
					};

					readPoints("polygon", object.polygon);
					readPoints("polyline", object.polyline);

					if (rawObject.HasMember("text") && rawObject["text"].IsObject())
					{
						const auto &text = rawObject["text"];
						object.hasText = true;
						object.text.text = optionalString(text, "text", "");
						object.text.fontfamily = optionalString(text, "fontfamily", "sans-serif");
						object.text.pixelsize = static_cast<int>(optionalNumber(text, "pixelsize", 16));
						object.text.wrap = optionalBool(text, "wrap", false);
						object.text.bold = optionalBool(text, "bold", false);
						object.text.italic = optionalBool(text, "italic", false);
						object.text.underline = optionalBool(text, "underline", false);
						object.text.strikeout = optionalBool(text, "strikeout", false);
						object.text.kerning = optionalBool(text, "kerning", true);
						object.text.halign = optionalString(text, "halign", "left");
						object.text.valign = optionalString(text, "valign", "top");

						auto colorIt = text.FindMember("color");
						if (colorIt != text.MemberEnd() && !colorIt->value.IsNull())
						{
							if (!colorIt->value.IsString())
								fail("Tiled text color must be a hex string");
							std::string hex = colorIt->value.GetString();
							if (!hex.empty() && hex[0] == '#')
								hex.erase(0, 1);
							bool valid = (hex.size() == 6 || hex.size() == 8);
							for (char c : hex)
								if (!std::isxdigit((unsigned char) c))
									valid = false;
							if (!valid)
								fail("Tiled text color must be #RRGGBB or #AARRGGBB: " + std::string(colorIt->value.GetString()));
							uint32_t value = (uint32_t) std::strtoul(hex.c_str(), nullptr, 16);
							if (hex.size() == 6)
								value = (value << 8) | 0xffu;
							else
							{
								uint32_t rgb = value & 0x00ffffffu;
								uint32_t alpha = value >> 24;
								value = (rgb << 8) | alpha;
							}
							object.text.hasColor = true;
							object.text.color = value;
						}
					}

					{
						std::vector<TiledProperty> objectProperties;
						readProperties(rawObject, objectProperties);
						object.properties.set(objectProperties);
					}
					layer->getObjects().push_back(std::move(object));
				}
			}

			map->addLayer(layer.get());
		}
		else
			fail("Unsupported Tiled layer type: " + type);
	};

	auto layersIt = doc.FindMember("layers");
	if (layersIt != doc.MemberEnd() && layersIt->value.IsArray())
	{
		for (const auto &raw : layersIt->value.GetArray())
			parseLayer(raw, 0.0, 0.0, true, 1.0);
	}

	map->retain();
	return map.get();
}

TiledTileset *TiledMap::getTilesetForGid(int gid) const
{
	for (size_t i = tilesets.size(); i > 0; i--)
	{
		if (tilesets[i - 1]->isGidInTileset(gid))
			return tilesets[i - 1].get();
	}
	fail("No Tiled tileset for tile ID: " + std::to_string(gid));
}

} // lovex
} // love
