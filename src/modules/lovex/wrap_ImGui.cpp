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

#include "wrap_ImGui.h"
#include "ImGui.h"

// LOVE
#include "common/Exception.h"
#include "common/runtime.h"

// Dear ImGui
#include "libraries/imgui/imgui.h"

// STD
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{


void typeError(lua_State *L, int idx, const char *expected)
{
	luaL_error(L, "bad argument #%d (%s expected, got %s)", idx, expected, luaL_typename(L, idx));
}

ImGuiContext *checkContext(lua_State *L, int idx = 1)
{
	return luax_checktype<ImGuiContext>(L, idx);
}

void activateWidget(lua_State *L, ImGuiContext *ctx)
{
	if (!ctx->isFrameActive())
		luaL_error(L, "lovex.gui.imgui widgets must be called between beginFrame() and render()");
	ctx->setCurrentContext();
}

ImGuiContext *beginWidget(lua_State *L)
{
	ImGuiContext *ctx = checkContext(L, 1);
	activateWidget(L, ctx);
	return ctx;
}

bool hasField(lua_State *L, int table, const char *name)
{
	int abs = lua_absindex(L, table);
	lua_getfield(L, abs, name);
	bool present = !lua_isnil(L, -1);
	lua_pop(L, 1);
	return present;
}

bool readBoolField(lua_State *L, int table, const char *name, bool defaultValue)
{
	int abs = lua_absindex(L, table);
	lua_getfield(L, abs, name);
	bool result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TBOOLEAN)
			luaL_error(L, "lovex.gui.imgui option '%s' must be a boolean", name);
		result = lua_toboolean(L, -1) != 0;
	}
	lua_pop(L, 1);
	return result;
}

double readNumberField(lua_State *L, int table, const char *name, double defaultValue)
{
	int abs = lua_absindex(L, table);
	lua_getfield(L, abs, name);
	double result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TNUMBER)
			luaL_error(L, "lovex.gui.imgui option '%s' must be a number", name);
		result = lua_tonumber(L, -1);
		if (!std::isfinite(result))
			luaL_error(L, "lovex.gui.imgui option '%s' must be finite", name);
	}
	lua_pop(L, 1);
	return result;
}

int readIntField(lua_State *L, int table, const char *name, int defaultValue)
{
	int abs = lua_absindex(L, table);
	lua_getfield(L, abs, name);
	int result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TNUMBER)
			luaL_error(L, "lovex.gui.imgui option '%s' must be an integer", name);
		if (!lua_isinteger(L, -1))
			luaL_error(L, "lovex.gui.imgui option '%s' must be an integer", name);
		lua_Integer value = lua_tointeger(L, -1);
		if (value < INT32_MIN || value > INT32_MAX)
			luaL_error(L, "lovex.gui.imgui option '%s' is out of range", name);
		result = (int) value;
	}
	lua_pop(L, 1);
	return result;
}

void checkNumberFinite(lua_State *L, int idx, const char *name)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		typeError(L, idx, "number");
	double value = lua_tonumber(L, idx);
	if (!std::isfinite(value))
		luaL_error(L, "%s must be finite", name);
}

double checkFiniteNumber(lua_State *L, int idx, const char *name)
{
	checkNumberFinite(L, idx, name);
	return lua_tonumber(L, idx);
}

int checkInt(lua_State *L, int idx, const char *name)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		typeError(L, idx, "integer");
	if (!lua_isinteger(L, idx))
		luaL_error(L, "%s must be a 32-bit integer", name);
	lua_Integer value = lua_tointeger(L, idx);
	if (value < INT32_MIN || value > INT32_MAX)
		luaL_error(L, "%s must be a 32-bit integer", name);
	return (int) value;
}

ImVec4 checkColor(lua_State *L, int idx)
{
	if (!lua_istable(L, idx))
		typeError(L, idx, "table");

	int abs = lua_absindex(L, idx);
	auto component = [&](const char *name, int arrayIndex, double fallback) -> double {
		lua_getfield(L, abs, name);
		if (lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			lua_rawgeti(L, abs, arrayIndex);
		}
		double value = fallback;
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TNUMBER)
				luaL_error(L, "color component '%s' must be a number", name);
			value = lua_tonumber(L, -1);
			if (!std::isfinite(value))
				luaL_error(L, "color component '%s' must be finite", name);
		}
		lua_pop(L, 1);
		return value;
	};

	double r = component("r", 1, 0.0);
	double g = component("g", 2, 0.0);
	double b = component("b", 3, 0.0);
	double a = component("a", 4, 1.0);
	return ImVec4((float) r, (float) g, (float) b, (float) a);
}

struct InputTextCallbackData
{
	std::string *str;
};

int inputTextResizeCallback(ImGuiInputTextCallbackData *data)
{
	if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
	{
		auto *user = static_cast<InputTextCallbackData *>(data->UserData);
		user->str->resize((size_t) data->BufTextLen);
		data->Buf = (char *) user->str->c_str();
	}
	return 0;
}

bool inputTextString(const char *label, std::string *str)
{
	InputTextCallbackData user{str};
	ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
	return ImGui::InputText(label, (char *) str->c_str(), str->capacity() + 1, flags, inputTextResizeCallback, &user);
}

bool inputTextMultilineString(const char *label, std::string *str, const ImVec2 &size, bool readOnly = false)
{
	InputTextCallbackData user{str};
	ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
	if (readOnly)
		flags |= ImGuiInputTextFlags_ReadOnly;
	return ImGui::InputTextMultiline(label, (char *) str->c_str(), str->capacity() + 1, size, flags, inputTextResizeCallback, &user);
}

int w_new(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ImGuiContext::Settings settings;

		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_istable(L, 1))
				throw love::Exception("lovex.gui.imgui.new settings must be a table");
			int table = 1;

			lua_getfield(L, table, "font");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					throw love::Exception("lovex.gui.imgui option 'font' must be a string");
				}
				settings.font = lua_tostring(L, -1);
			}
			lua_pop(L, 1);

			lua_getfield(L, table, "fontSize");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TNUMBER)
				{
					lua_pop(L, 1);
					throw love::Exception("lovex.gui.imgui option 'fontSize' must be a number");
				}
				settings.fontSize = lua_tonumber(L, -1);
			}
			lua_pop(L, 1);

			lua_getfield(L, table, "theme");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					throw love::Exception("lovex.gui.imgui option 'theme' must be a string");
				}
				settings.theme = lua_tostring(L, -1);
			}
			lua_pop(L, 1);

			lua_getfield(L, table, "input");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TBOOLEAN)
				{
					lua_pop(L, 1);
					throw love::Exception("lovex.gui.imgui option 'input' must be a boolean");
				}
				settings.input = lua_toboolean(L, -1) != 0;
			}
			lua_pop(L, 1);
		}

		if (settings.theme != "dark" && settings.theme != "light")
			throw love::Exception("lovex.gui.imgui option 'theme' must be 'dark' or 'light'");
		if (!std::isfinite(settings.fontSize) || settings.fontSize <= 0.0)
			throw love::Exception("lovex.gui.imgui option 'fontSize' must be a positive finite number");

		ImGuiContext *ctx = new ImGuiContext(settings);
		luax_pushtype(L, ctx);
		ctx->release();
		resultCount = 1;
	});
	return resultCount;
}

int w_Context_beginFrame(lua_State *L)
{
	ImGuiContext *ctx = checkContext(L, 1);
	double dt = 1.0 / 60.0;
	if (!lua_isnoneornil(L, 2))
	{
		if (lua_type(L, 2) != LUA_TNUMBER)
			typeError(L, 2, "number");
		dt = lua_tonumber(L, 2);
	}
	luax_catchexcept(L, [&]() { ctx->beginFrame(dt); });
	return 0;
}

int w_Context_render(lua_State *L)
{
	ImGuiContext *ctx = checkContext(L, 1);
	luax_catchexcept(L, [&]() { ctx->render(); });
	return 0;
}

int w_Context_isFrameActive(lua_State *L)
{
	lua_pushboolean(L, checkContext(L, 1)->isFrameActive());
	return 1;
}

int w_Context_setInputEnabled(lua_State *L)
{
	ImGuiContext *ctx = checkContext(L, 1);
	luaL_checktype(L, 2, LUA_TBOOLEAN);
	luax_catchexcept(L, [&]() { ctx->setInputEnabled(lua_toboolean(L, 2) != 0); });
	lua_pushvalue(L, 1);
	return 1;
}

int w_Context_isInputEnabled(lua_State *L)
{
	lua_pushboolean(L, checkContext(L, 1)->isInputEnabled());
	return 1;
}

int w_Context_getDisplaySize(lua_State *L)
{
	ImGuiContext *ctx = checkContext(L, 1);
	ctx->setCurrentContext();
	ImGuiIO &io = ImGui::GetIO();
	lua_pushnumber(L, io.DisplaySize.x);
	lua_pushnumber(L, io.DisplaySize.y);
	return 2;
}

int w_Context_beginWindow(lua_State *L)
{
	ImGuiContext *ctx = beginWidget(L);
	const char *title = luaL_checkstring(L, 2);
	ImGuiWindowFlags flags = 0;
	bool hasPos = false;
	bool hasSize = false;
	float posX = 0.0f;
	float posY = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
	bool hasOpen = false;
	bool open = true;
	bool collapsed = false;
	bool hasCollapsed = false;
	bool always = false;

	if (!lua_isnoneornil(L, 3))
	{
		if (!lua_istable(L, 3))
			typeError(L, 3, "table");
		int table = 3;

		if (hasField(L, table, "x") || hasField(L, table, "y"))
		{
			hasPos = true;
			posX = (float) readNumberField(L, table, "x", 0.0);
			posY = (float) readNumberField(L, table, "y", 0.0);
		}
		if (hasField(L, table, "width") || hasField(L, table, "height"))
		{
			hasSize = true;
			width = (float) readNumberField(L, table, "width", 0.0);
			height = (float) readNumberField(L, table, "height", 0.0);
		}
		if (hasField(L, table, "open"))
		{
			lua_getfield(L, table, "open");
			if (lua_type(L, -1) != LUA_TBOOLEAN)
				luaL_error(L, "lovex.gui.imgui option 'open' must be a boolean");
			hasOpen = true;
			open = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		if (hasField(L, table, "collapsed"))
		{
			lua_getfield(L, table, "collapsed");
			if (lua_type(L, -1) != LUA_TBOOLEAN)
				luaL_error(L, "lovex.gui.imgui option 'collapsed' must be a boolean");
			hasCollapsed = true;
			collapsed = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		always = readBoolField(L, table, "always", false);

		if (readBoolField(L, table, "autoResize", false)) flags |= ImGuiWindowFlags_AlwaysAutoResize;
		if (readBoolField(L, table, "noTitleBar", false)) flags |= ImGuiWindowFlags_NoTitleBar;
		if (readBoolField(L, table, "noResize", false)) flags |= ImGuiWindowFlags_NoResize;
		if (readBoolField(L, table, "noMove", false)) flags |= ImGuiWindowFlags_NoMove;
		if (readBoolField(L, table, "noCollapse", false)) flags |= ImGuiWindowFlags_NoCollapse;
		if (readBoolField(L, table, "noBackground", false)) flags |= ImGuiWindowFlags_NoBackground;
		if (readBoolField(L, table, "noScrollbar", false)) flags |= ImGuiWindowFlags_NoScrollbar;
		if (readBoolField(L, table, "noScrollWithMouse", false)) flags |= ImGuiWindowFlags_NoScrollWithMouse;
		if (readBoolField(L, table, "alwaysVerticalScrollbar", false)) flags |= ImGuiWindowFlags_AlwaysVerticalScrollbar;
		if (readBoolField(L, table, "horizontalScrollbar", false)) flags |= ImGuiWindowFlags_HorizontalScrollbar;
	}

	ctx->setCurrentContext();
	(void) ctx;

	ImGuiCond cond = always ? ImGuiCond_Always : ImGuiCond_Once;
	if (hasPos)
		ImGui::SetNextWindowPos(ImVec2(posX, posY), cond);
	if (hasSize)
		ImGui::SetNextWindowSize(ImVec2(width, height), cond);
	if (hasCollapsed)
		ImGui::SetNextWindowCollapsed(collapsed, cond);

	bool visible = ImGui::Begin(title, hasOpen ? &open : nullptr, flags);
	lua_pushboolean(L, visible);
	lua_pushboolean(L, hasOpen ? open : true);
	return 2;
}

int w_Context_endWindow(lua_State *L)
{
	beginWidget(L);
	ImGui::End();
	return 0;
}

int w_Context_beginChild(lua_State *L)
{
	beginWidget(L);
	const char *id = luaL_checkstring(L, 2);
	float width = 0.0f;
	float height = 0.0f;
	if (!lua_isnoneornil(L, 3))
		width = (float) checkFiniteNumber(L, 3, "child width");
	if (!lua_isnoneornil(L, 4))
		height = (float) checkFiniteNumber(L, 4, "child height");

	ImGuiChildFlags childFlags = 0;
	ImGuiWindowFlags windowFlags = 0;
	if (!lua_isnoneornil(L, 5))
	{
		if (!lua_istable(L, 5))
			typeError(L, 5, "table");
		int table = 5;
		if (readBoolField(L, table, "border", false)) childFlags |= ImGuiChildFlags_Borders;
		if (readBoolField(L, table, "frameStyle", false)) childFlags |= ImGuiChildFlags_FrameStyle;
		if (readBoolField(L, table, "alwaysUseWindowPadding", false)) childFlags |= ImGuiChildFlags_AlwaysUseWindowPadding;
		if (readBoolField(L, table, "autoResizeX", false)) childFlags |= ImGuiChildFlags_AutoResizeX;
		if (readBoolField(L, table, "autoResizeY", false)) childFlags |= ImGuiChildFlags_AutoResizeY;
		if (readBoolField(L, table, "resizeX", false)) childFlags |= ImGuiChildFlags_ResizeX;
		if (readBoolField(L, table, "resizeY", false)) childFlags |= ImGuiChildFlags_ResizeY;
		if (readBoolField(L, table, "noScrollbar", false)) windowFlags |= ImGuiWindowFlags_NoScrollbar;
		if (readBoolField(L, table, "noScrollWithMouse", false)) windowFlags |= ImGuiWindowFlags_NoScrollWithMouse;
		if (readBoolField(L, table, "alwaysVerticalScrollbar", false)) windowFlags |= ImGuiWindowFlags_AlwaysVerticalScrollbar;
		if (readBoolField(L, table, "horizontalScrollbar", false)) windowFlags |= ImGuiWindowFlags_HorizontalScrollbar;
	}

	bool visible = ImGui::BeginChild(id, ImVec2(width, height), childFlags, windowFlags);
	lua_pushboolean(L, visible);
	return 1;
}

int w_Context_endChild(lua_State *L)
{
	beginWidget(L);
	ImGui::EndChild();
	return 0;
}

int w_Context_text(lua_State *L)
{
	beginWidget(L);
	ImGui::TextUnformatted(luaL_checkstring(L, 2));
	return 0;
}

int w_Context_textWrapped(lua_State *L)
{
	beginWidget(L);
	ImGui::TextWrapped("%s", luaL_checkstring(L, 2));
	return 0;
}

int w_Context_textColored(lua_State *L)
{
	beginWidget(L);
	ImVec4 color = checkColor(L, 2);
	const char *text = luaL_checkstring(L, 3);
	ImGui::TextColored(color, "%s", text);
	return 0;
}

int w_Context_labelText(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	const char *text = luaL_checkstring(L, 3);
	ImGui::LabelText(label, "%s", text);
	return 0;
}

int w_Context_bulletText(lua_State *L)
{
	beginWidget(L);
	ImGui::BulletText("%s", luaL_checkstring(L, 2));
	return 0;
}

int w_Context_separator(lua_State *L)
{
	beginWidget(L);
	ImGui::Separator();
	return 0;
}

int w_Context_separatorText(lua_State *L)
{
	beginWidget(L);
	ImGui::SeparatorText(luaL_checkstring(L, 2));
	return 0;
}

int w_Context_spacing(lua_State *L)
{
	beginWidget(L);
	ImGui::Spacing();
	return 0;
}

int w_Context_newLine(lua_State *L)
{
	beginWidget(L);
	ImGui::NewLine();
	return 0;
}

int w_Context_sameLine(lua_State *L)
{
	beginWidget(L);
	if (lua_isnoneornil(L, 2))
	{
		ImGui::SameLine();
	}
	else
	{
		float offset = (float) checkFiniteNumber(L, 2, "sameLine offset");
		float spacing = -1.0f;
		if (!lua_isnoneornil(L, 3))
			spacing = (float) checkFiniteNumber(L, 3, "sameLine spacing");
		ImGui::SameLine(offset, spacing);
	}
	return 0;
}

int w_Context_dummy(lua_State *L)
{
	beginWidget(L);
	float width = (float) checkFiniteNumber(L, 2, "dummy width");
	float height = (float) checkFiniteNumber(L, 3, "dummy height");
	ImGui::Dummy(ImVec2(width, height));
	return 0;
}

int w_Context_indent(lua_State *L)
{
	beginWidget(L);
	if (lua_isnoneornil(L, 2))
		ImGui::Indent();
	else
		ImGui::Indent((float) checkFiniteNumber(L, 2, "indent amount"));
	return 0;
}

int w_Context_unindent(lua_State *L)
{
	beginWidget(L);
	if (lua_isnoneornil(L, 2))
		ImGui::Unindent();
	else
		ImGui::Unindent((float) checkFiniteNumber(L, 2, "unindent amount"));
	return 0;
}

int w_Context_beginGroup(lua_State *L)
{
	beginWidget(L);
	ImGui::BeginGroup();
	return 0;
}

int w_Context_endGroup(lua_State *L)
{
	beginWidget(L);
	ImGui::EndGroup();
	return 0;
}

int w_Context_alignTextToFramePadding(lua_State *L)
{
	beginWidget(L);
	ImGui::AlignTextToFramePadding();
	return 0;
}

int w_Context_setNextItemWidth(lua_State *L)
{
	beginWidget(L);
	ImGui::SetNextItemWidth((float) checkFiniteNumber(L, 2, "item width"));
	return 0;
}

int w_Context_pushItemWidth(lua_State *L)
{
	beginWidget(L);
	ImGui::PushItemWidth((float) checkFiniteNumber(L, 2, "item width"));
	return 0;
}

int w_Context_popItemWidth(lua_State *L)
{
	beginWidget(L);
	ImGui::PopItemWidth();
	return 0;
}

int w_Context_pushTextWrapPos(lua_State *L)
{
	beginWidget(L);
	if (lua_isnoneornil(L, 2))
		ImGui::PushTextWrapPos();
	else
		ImGui::PushTextWrapPos((float) checkFiniteNumber(L, 2, "wrap position"));
	return 0;
}

int w_Context_popTextWrapPos(lua_State *L)
{
	beginWidget(L);
	ImGui::PopTextWrapPos();
	return 0;
}

int w_Context_beginDisabled(lua_State *L)
{
	beginWidget(L);
	bool disabled = true;
	if (!lua_isnoneornil(L, 2))
	{
		luaL_checktype(L, 2, LUA_TBOOLEAN);
		disabled = lua_toboolean(L, 2) != 0;
	}
	ImGui::BeginDisabled(disabled);
	return 0;
}

int w_Context_endDisabled(lua_State *L)
{
	beginWidget(L);
	ImGui::EndDisabled();
	return 0;
}

int w_Context_button(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	float width = 0.0f;
	float height = 0.0f;
	if (!lua_isnoneornil(L, 3))
		width = (float) checkFiniteNumber(L, 3, "button width");
	if (!lua_isnoneornil(L, 4))
		height = (float) checkFiniteNumber(L, 4, "button height");
	lua_pushboolean(L, ImGui::Button(label, ImVec2(width, height)));
	return 1;
}

int w_Context_smallButton(lua_State *L)
{
	beginWidget(L);
	lua_pushboolean(L, ImGui::SmallButton(luaL_checkstring(L, 2)));
	return 1;
}

int w_Context_invisibleButton(lua_State *L)
{
	beginWidget(L);
	const char *id = luaL_checkstring(L, 2);
	float width = (float) checkFiniteNumber(L, 3, "invisible button width");
	float height = (float) checkFiniteNumber(L, 4, "invisible button height");
	lua_pushboolean(L, ImGui::InvisibleButton(id, ImVec2(width, height)));
	return 1;
}

int w_Context_checkbox(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	if (lua_type(L, 3) != LUA_TBOOLEAN)
		typeError(L, 3, "boolean");
	bool value = lua_toboolean(L, 3) != 0;
	bool changed = ImGui::Checkbox(label, &value);
	lua_pushboolean(L, changed);
	lua_pushboolean(L, value);
	return 2;
}

int w_Context_radioButton(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	if (lua_type(L, 3) != LUA_TBOOLEAN)
		typeError(L, 3, "boolean");
	bool active = lua_toboolean(L, 3) != 0;
	lua_pushboolean(L, ImGui::RadioButton(label, active));
	return 1;
}

int w_Context_slider(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	float value = (float) checkFiniteNumber(L, 3, "slider value");
	float min = (float) checkFiniteNumber(L, 4, "slider min");
	float max = (float) checkFiniteNumber(L, 5, "slider max");
	if (!(min < max))
		luaL_error(L, "slider min must be less than max");
	const char *format = nullptr;
	if (!lua_isnoneornil(L, 6))
		format = luaL_checkstring(L, 6);
	bool changed = ImGui::SliderFloat(label, &value, min, max, format);
	lua_pushboolean(L, changed);
	lua_pushnumber(L, value);
	return 2;
}

int w_Context_sliderInt(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	int value = checkInt(L, 3, "sliderInt value");
	int min = checkInt(L, 4, "sliderInt min");
	int max = checkInt(L, 5, "sliderInt max");
	if (min >= max)
		luaL_error(L, "sliderInt min must be less than max");
	const char *format = nullptr;
	if (!lua_isnoneornil(L, 6))
		format = luaL_checkstring(L, 6);
	bool changed = ImGui::SliderInt(label, &value, min, max, format);
	lua_pushboolean(L, changed);
	lua_pushinteger(L, value);
	return 2;
}

int w_Context_drag(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	float value = (float) checkFiniteNumber(L, 3, "drag value");
	float speed = (float) checkFiniteNumber(L, 4, "drag speed");
	float min = (float) checkFiniteNumber(L, 5, "drag min");
	float max = (float) checkFiniteNumber(L, 6, "drag max");
	if (!(min < max))
		luaL_error(L, "drag min must be less than max");
	const char *format = nullptr;
	if (!lua_isnoneornil(L, 7))
		format = luaL_checkstring(L, 7);
	bool changed = ImGui::DragFloat(label, &value, speed, min, max, format);
	lua_pushboolean(L, changed);
	lua_pushnumber(L, value);
	return 2;
}

int w_Context_inputInt(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	int value = checkInt(L, 3, "inputInt value");
	int step = 1;
	int fastStep = 100;
	if (!lua_isnoneornil(L, 4))
		step = checkInt(L, 4, "inputInt step");
	if (!lua_isnoneornil(L, 5))
		fastStep = checkInt(L, 5, "inputInt fastStep");
	bool changed = ImGui::InputInt(label, &value, step, fastStep);
	lua_pushboolean(L, changed);
	lua_pushinteger(L, value);
	return 2;
}

int w_Context_inputFloat(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	float value = (float) checkFiniteNumber(L, 3, "inputFloat value");
	float step = 0.0f;
	const char *format = nullptr;
	if (!lua_isnoneornil(L, 4))
		step = (float) checkFiniteNumber(L, 4, "inputFloat step");
	if (!lua_isnoneornil(L, 5))
		format = luaL_checkstring(L, 5);
	bool changed = ImGui::InputFloat(label, &value, step, step * 10.0f, format);
	lua_pushboolean(L, changed);
	lua_pushnumber(L, value);
	return 2;
}

int w_Context_inputText(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	const char *value = luaL_checkstring(L, 3);
	std::string text(value);
	bool changed = inputTextString(label, &text);
	lua_pushboolean(L, changed);
	lua_pushlstring(L, text.data(), text.size());
	return 2;
}

int w_Context_inputTextMultiline(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	const char *value = luaL_checkstring(L, 3);
	float width = 0.0f;
	float height = 0.0f;
	bool readOnly = false;
	if (!lua_isnoneornil(L, 4))
		width = (float) checkFiniteNumber(L, 4, "inputTextMultiline width");
	if (!lua_isnoneornil(L, 5))
		height = (float) checkFiniteNumber(L, 5, "inputTextMultiline height");
	if (!lua_isnoneornil(L, 6))
	{
		if (lua_type(L, 6) != LUA_TBOOLEAN)
			typeError(L, 6, "boolean");
		readOnly = lua_toboolean(L, 6) != 0;
	}
	std::string text(value);
	bool changed = inputTextMultilineString(label, &text, ImVec2(width, height), readOnly);
	lua_pushboolean(L, changed);
	lua_pushlstring(L, text.data(), text.size());
	return 2;
}

int w_Context_combo(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	int current = checkInt(L, 3, "combo current");
	if (!lua_istable(L, 4))
		typeError(L, 4, "table");

	int count = (int) lua_rawlen(L, 4);
	if (count <= 0)
		luaL_error(L, "combo items must not be empty");
	if (current < 1 || current > count)
		luaL_error(L, "combo current must be between 1 and %d", count);

	std::vector<std::string> items;
	items.reserve((size_t) count);
	for (int i = 1; i <= count; i++)
	{
		lua_rawgeti(L, 4, i);
		if (lua_type(L, -1) != LUA_TSTRING)
			luaL_error(L, "combo item %d must be a string", i);
		items.emplace_back(lua_tostring(L, -1));
		lua_pop(L, 1);
	}

	std::vector<const char *> pointers;
	pointers.reserve(items.size());
	for (const std::string &item : items)
		pointers.push_back(item.c_str());

	int height = -1;
	if (!lua_isnoneornil(L, 5))
		height = checkInt(L, 5, "combo height");

	int index = current - 1;
	bool changed = ImGui::Combo(label, &index, pointers.data(), count, height);
	if (index < 0 || index >= count)
		index = 0;
	lua_pushboolean(L, changed);
	lua_pushinteger(L, index + 1);
	return 2;
}

int w_Context_selectable(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	bool selected = false;
	if (!lua_isnoneornil(L, 3))
	{
		if (lua_type(L, 3) != LUA_TBOOLEAN)
			typeError(L, 3, "boolean");
		selected = lua_toboolean(L, 3) != 0;
	}
	lua_pushboolean(L, ImGui::Selectable(label, selected));
	return 1;
}

int w_Context_progressBar(lua_State *L)
{
	beginWidget(L);
	float fraction = (float) checkFiniteNumber(L, 2, "progressBar fraction");
	float width = -FLT_MIN;
	float height = 0.0f;
	if (!lua_isnoneornil(L, 3))
		width = (float) checkFiniteNumber(L, 3, "progressBar width");
	if (!lua_isnoneornil(L, 4))
		height = (float) checkFiniteNumber(L, 4, "progressBar height");
	const char *overlay = nullptr;
	if (!lua_isnoneornil(L, 5))
		overlay = luaL_checkstring(L, 5);
	ImGui::ProgressBar(fraction, ImVec2(width, height), overlay);
	return 0;
}

int w_Context_collapsingHeader(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	ImGuiTreeNodeFlags flags = 0;
	if (!lua_isnoneornil(L, 3))
	{
		if (!lua_istable(L, 3))
			typeError(L, 3, "table");
		if (readBoolField(L, 3, "defaultOpen", false))
			flags |= ImGuiTreeNodeFlags_DefaultOpen;
	}
	lua_pushboolean(L, ImGui::CollapsingHeader(label, flags));
	return 1;
}

int w_Context_treeNode(lua_State *L)
{
	beginWidget(L);
	lua_pushboolean(L, ImGui::TreeNode(luaL_checkstring(L, 2)));
	return 1;
}

int w_Context_treePop(lua_State *L)
{
	beginWidget(L);
	ImGui::TreePop();
	return 0;
}

int w_Context_beginMenuBar(lua_State *L)
{
	beginWidget(L);
	lua_pushboolean(L, ImGui::BeginMenuBar());
	return 1;
}

int w_Context_endMenuBar(lua_State *L)
{
	beginWidget(L);
	ImGui::EndMenuBar();
	return 0;
}

int w_Context_beginMainMenuBar(lua_State *L)
{
	beginWidget(L);
	lua_pushboolean(L, ImGui::BeginMainMenuBar());
	return 1;
}

int w_Context_endMainMenuBar(lua_State *L)
{
	beginWidget(L);
	ImGui::EndMainMenuBar();
	return 0;
}

int w_Context_beginMenu(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	bool enabled = true;
	if (!lua_isnoneornil(L, 3))
	{
		if (lua_type(L, 3) != LUA_TBOOLEAN)
			typeError(L, 3, "boolean");
		enabled = lua_toboolean(L, 3) != 0;
	}
	lua_pushboolean(L, ImGui::BeginMenu(label, enabled));
	return 1;
}

int w_Context_endMenu(lua_State *L)
{
	beginWidget(L);
	ImGui::EndMenu();
	return 0;
}

int w_Context_menuItem(lua_State *L)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	const char *shortcut = nullptr;
	if (!lua_isnoneornil(L, 3))
		shortcut = luaL_checkstring(L, 3);
	bool selected = false;
	if (!lua_isnoneornil(L, 4))
	{
		if (lua_type(L, 4) != LUA_TBOOLEAN)
			typeError(L, 4, "boolean");
		selected = lua_toboolean(L, 4) != 0;
	}
	bool enabled = true;
	if (!lua_isnoneornil(L, 5))
	{
		if (lua_type(L, 5) != LUA_TBOOLEAN)
			typeError(L, 5, "boolean");
		enabled = lua_toboolean(L, 5) != 0;
	}
	lua_pushboolean(L, ImGui::MenuItem(label, shortcut, selected, enabled));
	return 1;
}

int plotValues(lua_State *L, bool histogram)
{
	beginWidget(L);
	const char *label = luaL_checkstring(L, 2);
	if (!lua_istable(L, 3))
		typeError(L, 3, "table");
	int count = (int) lua_rawlen(L, 3);
	if (count <= 0)
		luaL_error(L, "plot values must not be empty");

	std::vector<float> values;
	values.reserve((size_t) count);
	for (int i = 1; i <= count; i++)
	{
		lua_rawgeti(L, 3, i);
		if (lua_type(L, -1) != LUA_TNUMBER)
			luaL_error(L, "plot value %d must be a number", i);
		double value = lua_tonumber(L, -1);
		if (!std::isfinite(value))
			luaL_error(L, "plot value %d must be finite", i);
		values.push_back((float) value);
		lua_pop(L, 1);
	}

	float scaleMin = FLT_MAX;
	float scaleMax = FLT_MAX;
	float width = 0.0f;
	float height = 0.0f;
	const char *overlay = nullptr;
	if (!lua_isnoneornil(L, 4))
	{
		if (!lua_istable(L, 4))
			typeError(L, 4, "table");
		int options = 4;
		if (hasField(L, options, "scaleMin"))
			scaleMin = (float) readNumberField(L, options, "scaleMin", 0.0);
		if (hasField(L, options, "scaleMax"))
			scaleMax = (float) readNumberField(L, options, "scaleMax", 0.0);
		if (hasField(L, options, "width"))
			width = (float) readNumberField(L, options, "width", 0.0);
		if (hasField(L, options, "height"))
			height = (float) readNumberField(L, options, "height", 0.0);
		lua_getfield(L, options, "overlay");
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TSTRING)
				luaL_error(L, "lovex.gui.imgui option 'overlay' must be a string");
			overlay = lua_tostring(L, -1);
		}
		lua_pop(L, 1);
	}

	if (histogram)
		ImGui::PlotHistogram(label, values.data(), count, 0, overlay, scaleMin, scaleMax, ImVec2(width, height));
	else
		ImGui::PlotLines(label, values.data(), count, 0, overlay, scaleMin, scaleMax, ImVec2(width, height));
	return 0;
}

int w_Context_plotLines(lua_State *L)
{
	return plotValues(L, false);
}

int w_Context_plotHistogram(lua_State *L)
{
	return plotValues(L, true);
}

int w_Context_colorEdit(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ImGuiContext *ctx = checkContext(L, 1);
		if (!ctx->isFrameActive())
			throw love::Exception("lovex.gui.imgui widgets must be called between beginFrame() and render()");
		ctx->setCurrentContext();

		if (lua_type(L, 2) != LUA_TSTRING)
			throw love::Exception("lovex.gui.imgui colorEdit label must be a string");
		const char *label = lua_tostring(L, 2);

		if (!lua_istable(L, 3))
			throw love::Exception("lovex.gui.imgui colorEdit color must be a table");
		int colorIndex = lua_absindex(L, 3);

		auto readComponent = [&](const char *name, int arrayIndex, double fallback) -> double {
			lua_getfield(L, colorIndex, name);
			if (lua_isnil(L, -1))
			{
				lua_pop(L, 1);
				lua_rawgeti(L, colorIndex, arrayIndex);
			}
			double value = fallback;
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TNUMBER)
					throw love::Exception("lovex.gui.imgui colorEdit component '%s' must be a number", name);
				value = lua_tonumber(L, -1);
			}
			lua_pop(L, 1);
			if (!std::isfinite(value))
				throw love::Exception("lovex.gui.imgui colorEdit component '%s' must be finite", name);
			return value;
		};

		float color[4] = {
			(float) readComponent("r", 1, 0.0),
			(float) readComponent("g", 2, 0.0),
			(float) readComponent("b", 3, 0.0),
			(float) readComponent("a", 4, 1.0),
		};

		bool alpha = true;
		bool inputs = true;
		bool picker = true;
		float width = 0.0f;

		if (!lua_isnoneornil(L, 4))
		{
			if (!lua_istable(L, 4))
				throw love::Exception("lovex.gui.imgui colorEdit options must be a table");
			int options = lua_absindex(L, 4);

			auto readBool = [&](const char *name, bool defaultValue) -> bool {
				lua_getfield(L, options, name);
				bool result = defaultValue;
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TBOOLEAN)
						throw love::Exception("lovex.gui.imgui colorEdit option '%s' must be a boolean", name);
					result = lua_toboolean(L, -1) != 0;
				}
				lua_pop(L, 1);
				return result;
			};

			alpha = readBool("alpha", true);
			inputs = readBool("inputs", true);
			picker = readBool("picker", true);

			lua_getfield(L, options, "width");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TNUMBER)
					throw love::Exception("lovex.gui.imgui colorEdit option 'width' must be a number");
				double w = lua_tonumber(L, -1);
				if (!std::isfinite(w) || w <= 0.0)
					throw love::Exception("lovex.gui.imgui colorEdit option 'width' must be a positive finite number");
				width = (float) w;
			}
			lua_pop(L, 1);
		}

		ImGuiColorEditFlags flags = ImGuiColorEditFlags_None;
		if (alpha)
			flags |= ImGuiColorEditFlags_AlphaBar;
		else
			flags |= ImGuiColorEditFlags_NoAlpha;
		if (!inputs)
			flags |= ImGuiColorEditFlags_NoInputs;
		if (!picker)
			flags |= ImGuiColorEditFlags_NoPicker;

		if (width > 0.0f)
			ImGui::SetNextItemWidth(width);

		bool changed = ImGui::ColorEdit4(label, color, flags);

		lua_pushboolean(L, changed);
		lua_createtable(L, 4, 4);
		lua_pushnumber(L, color[0]);
		lua_setfield(L, -2, "r");
		lua_pushnumber(L, color[1]);
		lua_setfield(L, -2, "g");
		lua_pushnumber(L, color[2]);
		lua_setfield(L, -2, "b");
		lua_pushnumber(L, color[3]);
		lua_setfield(L, -2, "a");
		resultCount = 2;
	});
	return resultCount;
}

int w_Context_setTooltip(lua_State *L)
{
	beginWidget(L);
	ImGui::SetTooltip("%s", luaL_checkstring(L, 2));
	return 0;
}

struct StyleColorEntry
{
	const char *name;
	ImGuiCol value;
};

const StyleColorEntry styleColors[] = {
	{"text", ImGuiCol_Text},
	{"textDisabled", ImGuiCol_TextDisabled},
	{"windowBg", ImGuiCol_WindowBg},
	{"childBg", ImGuiCol_ChildBg},
	{"popupBg", ImGuiCol_PopupBg},
	{"border", ImGuiCol_Border},
	{"frameBg", ImGuiCol_FrameBg},
	{"frameBgHovered", ImGuiCol_FrameBgHovered},
	{"frameBgActive", ImGuiCol_FrameBgActive},
	{"titleBg", ImGuiCol_TitleBg},
	{"titleBgActive", ImGuiCol_TitleBgActive},
	{"titleBgCollapsed", ImGuiCol_TitleBgCollapsed},
	{"menuBarBg", ImGuiCol_MenuBarBg},
	{"scrollbarBg", ImGuiCol_ScrollbarBg},
	{"scrollbarGrab", ImGuiCol_ScrollbarGrab},
	{"scrollbarGrabHovered", ImGuiCol_ScrollbarGrabHovered},
	{"scrollbarGrabActive", ImGuiCol_ScrollbarGrabActive},
	{"checkMark", ImGuiCol_CheckMark},
	{"sliderGrab", ImGuiCol_SliderGrab},
	{"sliderGrabActive", ImGuiCol_SliderGrabActive},
	{"button", ImGuiCol_Button},
	{"buttonHovered", ImGuiCol_ButtonHovered},
	{"buttonActive", ImGuiCol_ButtonActive},
	{"header", ImGuiCol_Header},
	{"headerHovered", ImGuiCol_HeaderHovered},
	{"headerActive", ImGuiCol_HeaderActive},
	{"separator", ImGuiCol_Separator},
	{"separatorHovered", ImGuiCol_SeparatorHovered},
	{"separatorActive", ImGuiCol_SeparatorActive},
	{"resizeGrip", ImGuiCol_ResizeGrip},
	{"resizeGripHovered", ImGuiCol_ResizeGripHovered},
	{"resizeGripActive", ImGuiCol_ResizeGripActive},
	{"plotLines", ImGuiCol_PlotLines},
	{"plotLinesHovered", ImGuiCol_PlotLinesHovered},
	{"plotHistogram", ImGuiCol_PlotHistogram},
	{"plotHistogramHovered", ImGuiCol_PlotHistogramHovered},
	{"textSelectedBg", ImGuiCol_TextSelectedBg},
	{"modalDimBg", ImGuiCol_ModalWindowDimBg},
};

ImGuiCol findStyleColor(lua_State *L, const char *name)
{
	for (const StyleColorEntry &entry : styleColors)
	{
		if (std::strcmp(entry.name, name) == 0)
			return entry.value;
	}
	luaL_error(L, "unknown imgui style color '%s'", name);
	return ImGuiCol_Text;
}

int w_Context_pushStyleColor(lua_State *L)
{
	beginWidget(L);
	const char *name = luaL_checkstring(L, 2);
	ImGuiCol color = findStyleColor(L, name);
	ImVec4 value = checkColor(L, 3);
	ImGui::PushStyleColor(color, value);
	return 0;
}

int w_Context_popStyleColor(lua_State *L)
{
	beginWidget(L);
	int count = 1;
	if (!lua_isnoneornil(L, 2))
		count = checkInt(L, 2, "popStyleColor count");
	if (count <= 0)
		luaL_error(L, "popStyleColor count must be positive");
	ImGui::PopStyleColor(count);
	return 0;
}

const luaL_Reg contextFunctions[] = {
	{"beginFrame", w_Context_beginFrame},
	{"render", w_Context_render},
	{"isFrameActive", w_Context_isFrameActive},
	{"setInputEnabled", w_Context_setInputEnabled},
	{"isInputEnabled", w_Context_isInputEnabled},
	{"getDisplaySize", w_Context_getDisplaySize},
	{"beginWindow", w_Context_beginWindow},
	{"endWindow", w_Context_endWindow},
	{"beginChild", w_Context_beginChild},
	{"endChild", w_Context_endChild},
	{"text", w_Context_text},
	{"textWrapped", w_Context_textWrapped},
	{"textColored", w_Context_textColored},
	{"labelText", w_Context_labelText},
	{"bulletText", w_Context_bulletText},
	{"separator", w_Context_separator},
	{"separatorText", w_Context_separatorText},
	{"spacing", w_Context_spacing},
	{"newLine", w_Context_newLine},
	{"sameLine", w_Context_sameLine},
	{"dummy", w_Context_dummy},
	{"indent", w_Context_indent},
	{"unindent", w_Context_unindent},
	{"beginGroup", w_Context_beginGroup},
	{"endGroup", w_Context_endGroup},
	{"alignTextToFramePadding", w_Context_alignTextToFramePadding},
	{"setNextItemWidth", w_Context_setNextItemWidth},
	{"pushItemWidth", w_Context_pushItemWidth},
	{"popItemWidth", w_Context_popItemWidth},
	{"pushTextWrapPos", w_Context_pushTextWrapPos},
	{"popTextWrapPos", w_Context_popTextWrapPos},
	{"beginDisabled", w_Context_beginDisabled},
	{"endDisabled", w_Context_endDisabled},
	{"button", w_Context_button},
	{"smallButton", w_Context_smallButton},
	{"invisibleButton", w_Context_invisibleButton},
	{"checkbox", w_Context_checkbox},
	{"radioButton", w_Context_radioButton},
	{"slider", w_Context_slider},
	{"sliderInt", w_Context_sliderInt},
	{"drag", w_Context_drag},
	{"inputInt", w_Context_inputInt},
	{"inputFloat", w_Context_inputFloat},
	{"inputText", w_Context_inputText},
	{"inputTextMultiline", w_Context_inputTextMultiline},
	{"combo", w_Context_combo},
	{"selectable", w_Context_selectable},
	{"progressBar", w_Context_progressBar},
	{"collapsingHeader", w_Context_collapsingHeader},
	{"treeNode", w_Context_treeNode},
	{"treePop", w_Context_treePop},
	{"beginMenuBar", w_Context_beginMenuBar},
	{"endMenuBar", w_Context_endMenuBar},
	{"beginMainMenuBar", w_Context_beginMainMenuBar},
	{"endMainMenuBar", w_Context_endMainMenuBar},
	{"beginMenu", w_Context_beginMenu},
	{"endMenu", w_Context_endMenu},
	{"menuItem", w_Context_menuItem},
	{"plotLines", w_Context_plotLines},
	{"plotHistogram", w_Context_plotHistogram},
	{"colorEdit", w_Context_colorEdit},
	{"setTooltip", w_Context_setTooltip},
	{"pushStyleColor", w_Context_pushStyleColor},
	{"popStyleColor", w_Context_popStyleColor},
	{0, 0}
};

const luaL_Reg moduleFunctions[] = {
	{"new", w_new},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_gui_imgui(lua_State *L)
{
	luax_register_type(L, &ImGuiContext::type, contextFunctions, nullptr);

	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_getfield(L, lovexIndex, "gui");
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, lovexIndex, "gui");
	}
	int guiIndex = lua_gettop(L);

	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, moduleFunctions, 0);

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, guiIndex, "imgui");
	lua_remove(L, guiIndex);
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
