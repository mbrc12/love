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
