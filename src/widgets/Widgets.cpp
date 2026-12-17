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

#include "Widgets.h"

// LOVE
#include "common/Exception.h"
#include "common/runtime.h"

// Lua
extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

#include <algorithm>
#include <cstring>
#include <set>

namespace love
{
namespace widgets
{

struct WidgetSummaryEntry
{
	const char *name;
	const char *summary;
	const char *argument;
};

static const WidgetSummaryEntry widgetSummaries[] = {
	{"particles", "Particle system editor with live preview and Lua config export", "[TEXTURE_FOLDER]"},
};

std::string widgetSummary(const std::string &name)
{
	for (const WidgetSummaryEntry &entry : widgetSummaries)
	{
		if (name == entry.name)
			return entry.summary;
	}
	return "Developer widget";
}

std::string widgetArgument(const std::string &name)
{
	for (const WidgetSummaryEntry &entry : widgetSummaries)
	{
		if (name == entry.name)
			return entry.argument;
	}
	return "[FOLDER]";
}

std::vector<WidgetInfo> widgetInfos()
{
	std::vector<WidgetInfo> infos;
	for (const std::string &name : listWidgets())
		infos.push_back({name, widgetSummary(name), widgetArgument(name)});
	return infos;
}

std::vector<std::string> listWidgets()
{
	std::set<std::string> names;
	for (size_t i = 0; i < embeddedFileCount; i++)
	{
		if (embeddedFiles[i].widget != nullptr && embeddedFiles[i].widget[0] != '\0')
			names.insert(embeddedFiles[i].widget);
	}
	return std::vector<std::string>(names.begin(), names.end());
}

bool hasWidget(const std::string &name)
{
	if (name.empty())
		return false;
	for (size_t i = 0; i < embeddedFileCount; i++)
	{
		if (embeddedFiles[i].widget != nullptr && name == embeddedFiles[i].widget)
			return true;
	}
	return false;
}

const EmbeddedFile *findEmbeddedFile(const std::string &widget, const std::string &path)
{
	for (size_t i = 0; i < embeddedFileCount; i++)
	{
		const EmbeddedFile &file = embeddedFiles[i];
		if (widget == file.widget && path == file.path)
			return &file;
	}
	return nullptr;
}

static int w_list(lua_State *L)
{
	std::vector<std::string> names = listWidgets();
	lua_createtable(L, (int) names.size(), 0);
	for (size_t i = 0; i < names.size(); i++)
	{
		lua_pushlstring(L, names[i].data(), names[i].size());
		lua_rawseti(L, -2, (lua_Integer) i + 1);
	}
	return 1;
}

static int w_has(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	lua_pushboolean(L, hasWidget(name));
	return 1;
}

static int w_read(lua_State *L)
{
	const char *widget = luaL_checkstring(L, 1);
	const char *path = luaL_checkstring(L, 2);
	const EmbeddedFile *file = findEmbeddedFile(widget, path);
	if (!file)
		return luaL_error(L, "love.widgets.read: embedded file '%s/%s' not found", widget, path);
	lua_pushlstring(L, (const char *) file->data, file->size);
	return 1;
}

static const luaL_Reg widgetFunctions[] = {
	{"list", w_list},
	{"has", w_has},
	{"read", w_read},
	{0, 0}
};

} // widgets
} // love

extern "C" int luaopen_love_widgets(lua_State *L)
{
	lua_newtable(L);
	luaL_setfuncs(L, love::widgets::widgetFunctions, 0);
	return 1;
}
