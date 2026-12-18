#pragma once

// LOVE
#include "common/Object.h"
#include "graphics/Graphics.h"
#include "graphics/Texture.h"

// STD
#include <cstdint>
#include <string>
#include <unordered_map>

namespace love
{
namespace lovex
{

// Resolves and creates the texture a Tiled tileset names.
graphics::Texture *loadTilesetImage(const std::string &path);

// Per-Lua-state cache of tileset textures. Entries are keyed by the normalized path;
// a changed graphics instance, changed filesystem metadata (size or modtime) or an
// explicit clear drops the old texture reference.
class TiledTextureCache
{
public:

	void clear();
	graphics::Texture *load(const std::string &path);

private:

	struct Entry
	{
		StrongRef<graphics::Texture> texture;
		bool hasInfo = false;
		int64_t size = -1;
		int64_t modtime = -1;
	};

	std::unordered_map<std::string, Entry> entries;
	graphics::Graphics *owner = nullptr;
};

} // lovex
} // love
