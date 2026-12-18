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

void TiledTextureCache::clear()
{
	entries.clear();
}

graphics::Texture *TiledTextureCache::load(const std::string &path)
{
	auto filesystem = Module::getInstance<filesystem::Filesystem>(Module::M_FILESYSTEM);
	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);

	if (filesystem == nullptr || gfx == nullptr)
		throw love::Exception("lovex.tiled requires the filesystem and graphics modules");

	if (owner != gfx)
	{
		entries.clear();
		owner = gfx;
	}

	filesystem::Filesystem::Info info{};
	bool hasInfo = filesystem->getInfo(path.c_str(), info);

	auto it = entries.find(path);
	if (it != entries.end())
	{
		Entry &entry = it->second;
		bool stale = false;
		if (hasInfo && entry.hasInfo)
		{
			if (info.size >= 0 && entry.size >= 0 && info.size != entry.size)
				stale = true;
			if (info.modtime >= 0 && entry.modtime >= 0 && info.modtime != entry.modtime)
				stale = true;
		}

		if (!stale)
		{
			entry.texture->retain();
			return entry.texture.get();
		}
		entries.erase(it);
	}

	graphics::Texture *texture = loadTilesetImage(path);
	Entry &entry = entries[path];
	entry.texture.set(texture, Acquire::RETAIN);
	entry.hasInfo = hasInfo;
	entry.size = hasInfo ? info.size : -1;
	entry.modtime = hasInfo ? info.modtime : -1;
	return texture;
}

} // lovex
} // love
