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
#include "TiledImageLoader.h"
#include "common/Exception.h"
#include "common/Module.h"
#include "filesystem/Filesystem.h"
#include "filesystem/FileData.h"
#include "image/Image.h"
#include "graphics/Graphics.h"
#include "graphics/Texture.h"

namespace love
{
namespace lovex
{

graphics::Texture *loadTilesetImage(const std::string &path)
{
	auto filesystem = Module::getInstance<filesystem::Filesystem>(Module::M_FILESYSTEM);
	auto imageModule = Module::getInstance<image::Image>(Module::M_IMAGE);
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);

	if (filesystem == nullptr || imageModule == nullptr || gfx == nullptr)
		throw love::Exception("lovex.tiled requires the filesystem, image and graphics modules");

	// Decode through love.image so every format LÖVE can load works here too.
	StrongRef<filesystem::FileData> fileData(filesystem->read(path.c_str()), Acquire::NORETAIN);
	if (fileData.get() == nullptr)
		throw love::Exception("Could not open Tiled tileset image: %s", path.c_str());

	StrongRef<image::ImageData> imageData(imageModule->newImageData(fileData.get()), Acquire::NORETAIN);

	graphics::Texture::Settings settings;
	settings.type = graphics::TEXTURE_2D;
	settings.width = imageData->getWidth();
	settings.height = imageData->getHeight();
	settings.mipmaps = graphics::Texture::MIPMAPS_NONE;

	graphics::Texture::Slices slices(graphics::TEXTURE_2D);
	slices.set(0, 0, imageData.get());

	graphics::Texture *texture = gfx->newTexture(settings, &slices);
	return texture;
}

} // lovex
} // love
