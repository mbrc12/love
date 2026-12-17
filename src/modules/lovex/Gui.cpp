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

#include "ImGui.h"

#include "common/Exception.h"
#include "common/Object.h"
#include "common/runtime.h"

// Dear ImGui
#include "libraries/imgui/imgui.h"
#include "libraries/imgui/imgui_internal.h"

// STD
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

enum class ValueKind
{
	Boolean,
	Number,
	Integer,
	String
};

struct Value
{
	ValueKind kind = ValueKind::Boolean;
	bool boolean = false;
	double number = 0.0;
	lua_Integer integer = 0;
	std::string string;
};

struct FormState
{
	std::map<std::string, Value> values;
	bool open = true;
	bool hasOpen = false;
	bool hasRequestedOpen = false;
	bool requestedOpen = true;
};

class SimpleGui : public Object
{
public:
	static love::Type type;

	StrongRef<ImGuiContext> context;
	std::map<std::string, FormState> forms;
	std::set<std::string> submittedForms;

	explicit SimpleGui(const ImGuiContext::Settings &settings);
	~SimpleGui() override;
};

love::Type SimpleGui::type("SimpleGui", &Object::type);

namespace
{

std::vector<SimpleGui *> &simpleGuiRegistry()
{
	static std::vector<SimpleGui *> registry;
	return registry;
}

} // namespace

SimpleGui::SimpleGui(const ImGuiContext::Settings &settings)
{
	ImGuiContext *ctx = new ImGuiContext(settings);
	context.set(ctx, Acquire::NORETAIN);
	simpleGuiRegistry().push_back(this);
}

SimpleGui::~SimpleGui()
{
	auto &registry = simpleGuiRegistry();
	registry.erase(std::remove(registry.begin(), registry.end(), this), registry.end());
}

namespace
{

enum class ControlKind
{
	Checkbox,
	Slider,
	SliderInt,
	Drag,
	InputInt,
	InputFloat,
	InputText,
	InputTextMultiline,
	Combo
};

enum class RowKind
{
	Text,
	Static,
	Control,
	Separator
};

struct Row
{
	RowKind kind = RowKind::Text;
	int number = 0;
	std::string label;
	std::string text;

	ControlKind control = ControlKind::Checkbox;
	std::string varName;
	Value value;
	bool hasValueOption = false;
	Value valueOption;

	bool hasMin = false;
	bool hasMax = false;
	bool hasSpeed = false;
	double min = 0.0;
	double max = 0.0;
	double speed = 0.0;
	int minInt = 0;
	int maxInt = 0;
	double width = 0.0;
	double height = 0.0;
	int step = 1;
	int fastStep = 100;
	double floatStep = 0.0;
	int comboHeight = -1;
	bool hasFormat = false;
	std::string format;
	std::vector<std::string> items;
};

struct FormSettings
{
	std::string id = "default";
	std::string title = "Simple";
	bool hasX = false;
	bool hasY = false;
	bool hasWidth = false;
	bool hasHeight = false;
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
	bool hasCollapsed = false;
	bool collapsed = false;
	bool hasOpen = false;
	bool open = true;
};

std::string luaString(lua_State *L, int idx)
{
	size_t length = 0;
	const char *text = lua_tolstring(L, idx, &length);
	return std::string(text, length);
}

Value readBoolean(lua_State *L, int idx, const std::string &where, const std::string &what)
{
	if (lua_type(L, idx) != LUA_TBOOLEAN)
		throw love::Exception("%s %s must be a boolean", where.c_str(), what.c_str());
	Value value;
	value.kind = ValueKind::Boolean;
	value.boolean = lua_toboolean(L, idx) != 0;
	return value;
}

Value readNumber(lua_State *L, int idx, const std::string &where, const std::string &what)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		throw love::Exception("%s %s must be a finite number", where.c_str(), what.c_str());
	double number = lua_tonumber(L, idx);
	if (!std::isfinite(number))
		throw love::Exception("%s %s must be finite", where.c_str(), what.c_str());
	Value value;
	value.kind = ValueKind::Number;
	value.number = number;
	return value;
}

Value readInteger(lua_State *L, int idx, const std::string &where, const std::string &what)
{
	if (lua_type(L, idx) != LUA_TNUMBER || !lua_isinteger(L, idx))
		throw love::Exception("%s %s must be a 32-bit integer", where.c_str(), what.c_str());
	lua_Integer integer = lua_tointeger(L, idx);
	if (integer < INT32_MIN || integer > INT32_MAX)
		throw love::Exception("%s %s must be a 32-bit integer", where.c_str(), what.c_str());
	Value value;
	value.kind = ValueKind::Integer;
	value.integer = integer;
	return value;
}

Value readString(lua_State *L, int idx, const std::string &where, const std::string &what)
{
	if (lua_type(L, idx) != LUA_TSTRING)
		throw love::Exception("%s %s must be a string", where.c_str(), what.c_str());
	Value value;
	value.kind = ValueKind::String;
	value.string = luaString(L, idx);
	return value;
}

Value readTyped(lua_State *L, int idx, ValueKind kind, const std::string &where, const std::string &what)
{
	switch (kind)
	{
		case ValueKind::Boolean: return readBoolean(L, idx, where, what);
		case ValueKind::Number: return readNumber(L, idx, where, what);
		case ValueKind::Integer: return readInteger(L, idx, where, what);
		case ValueKind::String: return readString(L, idx, where, what);
	}
	throw love::Exception("%s %s has an unsupported type", where.c_str(), what.c_str());
}

ValueKind controlValueKind(ControlKind control)
{
	switch (control)
	{
		case ControlKind::Checkbox:
			return ValueKind::Boolean;
		case ControlKind::Slider:
		case ControlKind::Drag:
		case ControlKind::InputFloat:
			return ValueKind::Number;
		case ControlKind::SliderInt:
		case ControlKind::InputInt:
		case ControlKind::Combo:
			return ValueKind::Integer;
		case ControlKind::InputText:
		case ControlKind::InputTextMultiline:
			return ValueKind::String;
	}
	return ValueKind::Boolean;
}

const char *controlName(ControlKind control)
{
	switch (control)
	{
		case ControlKind::Checkbox: return "checkbox";
		case ControlKind::Slider: return "slider";
		case ControlKind::SliderInt: return "sliderInt";
		case ControlKind::Drag: return "drag";
		case ControlKind::InputInt: return "inputInt";
		case ControlKind::InputFloat: return "inputFloat";
		case ControlKind::InputText: return "inputText";
		case ControlKind::InputTextMultiline: return "inputTextMultiline";
		case ControlKind::Combo: return "combo";
	}
	return "unknown";
}

ControlKind parseControlKind(const std::string &name, int row)
{
	if (name == "checkbox") return ControlKind::Checkbox;
	if (name == "slider") return ControlKind::Slider;
	if (name == "sliderInt") return ControlKind::SliderInt;
	if (name == "drag") return ControlKind::Drag;
	if (name == "inputInt") return ControlKind::InputInt;
	if (name == "inputFloat") return ControlKind::InputFloat;
	if (name == "inputText") return ControlKind::InputText;
	if (name == "inputTextMultiline") return ControlKind::InputTextMultiline;
	if (name == "combo") return ControlKind::Combo;
	throw love::Exception("lovex.gui.simple row %d unknown control '%s'", row, name.c_str());
}

bool optionAllowed(ControlKind control, const std::string &key)
{
	if (key == "value")
		return true;

	switch (control)
	{
		case ControlKind::Checkbox:
			return false;
		case ControlKind::Slider:
		case ControlKind::SliderInt:
			return key == "min" || key == "max" || key == "format";
		case ControlKind::Drag:
			return key == "min" || key == "max" || key == "speed" || key == "format";
		case ControlKind::InputInt:
			return key == "step" || key == "fastStep";
		case ControlKind::InputFloat:
			return key == "step" || key == "format";
		case ControlKind::InputText:
			return false;
		case ControlKind::InputTextMultiline:
			return key == "width" || key == "height";
		case ControlKind::Combo:
			return key == "items" || key == "height";
	}
	return false;
}

void parseItems(lua_State *L, int idx, Row &row, int rowNumber)
{
	std::string where = "lovex.gui.simple row " + std::to_string(rowNumber) + " control 'combo'";
	if (!lua_istable(L, idx))
		throw love::Exception("%s option 'items' must be a table", where.c_str());

	size_t count = lua_rawlen(L, idx);
	if (count == 0)
		throw love::Exception("%s option 'items' must not be empty", where.c_str());

	row.items.clear();
	row.items.reserve(count);
	for (size_t i = 1; i <= count; i++)
	{
		lua_rawgeti(L, idx, (lua_Integer) i);
		int itemIdx = lua_gettop(L);
		if (lua_type(L, itemIdx) != LUA_TSTRING)
			throw love::Exception("%s item %d must be a string", where.c_str(), (int) i);
		row.items.push_back(luaString(L, itemIdx));
		lua_pop(L, 1);
	}
}

Value defaultControlValue(const Row &row)
{
	Value value;
	value.kind = controlValueKind(row.control);
	switch (row.control)
	{
		case ControlKind::Checkbox:
			value.boolean = false;
			break;
		case ControlKind::Slider:
		case ControlKind::Drag:
			value.number = row.min;
			break;
		case ControlKind::SliderInt:
			value.integer = row.minInt;
			break;
		case ControlKind::InputInt:
			value.integer = 0;
			break;
		case ControlKind::InputFloat:
			value.number = 0.0;
			break;
		case ControlKind::InputText:
		case ControlKind::InputTextMultiline:
			value.string = "";
			break;
		case ControlKind::Combo:
			value.integer = 1;
			break;
	}
	return value;
}

bool comboValueValid(const Row &row, const Value &value)
{
	return value.integer >= 1 && value.integer <= (lua_Integer) row.items.size();
}

void validateComboValue(const Row &row, const Value &value, int rowNumber)
{
	if (!comboValueValid(row, value))
	{
		throw love::Exception("lovex.gui.simple row %d control 'combo' value for '%s' must be between 1 and %d",
			rowNumber, row.varName.c_str(), (int) row.items.size());
	}
}

void parseControlRow(lua_State *L, int itemIdx, int rowNumber, Row &row, std::set<std::string> &vars)
{
	lua_rawgeti(L, itemIdx, 1);
	if (lua_type(L, -1) != LUA_TSTRING)
		throw love::Exception("lovex.gui.simple row %d label must be a string", rowNumber);
	row.label = luaString(L, -1);
	lua_pop(L, 1);

	lua_rawgeti(L, itemIdx, 2);
	int specIdx = lua_gettop(L);
	std::string controlNameValue;
	if (lua_type(L, specIdx) == LUA_TSTRING)
	{
		controlNameValue = luaString(L, specIdx);
	}
	else if (lua_istable(L, specIdx))
	{
		if (lua_rawlen(L, specIdx) != 1)
			throw love::Exception("lovex.gui.simple row %d control spec must be a control name followed by named options", rowNumber);
		lua_rawgeti(L, specIdx, 1);
		if (lua_type(L, -1) != LUA_TSTRING)
			throw love::Exception("lovex.gui.simple row %d control name must be a string", rowNumber);
		controlNameValue = luaString(L, -1);
		lua_pop(L, 1);
	}
	else
	{
		throw love::Exception("lovex.gui.simple row %d control spec must be a string or table", rowNumber);
	}

	row.control = parseControlKind(controlNameValue, rowNumber);
	std::string where = "lovex.gui.simple row " + std::to_string(rowNumber) + " control '" + controlNameValue + "'";

	if (lua_istable(L, specIdx))
	{
		lua_pushnil(L);
		while (lua_next(L, specIdx) != 0)
		{
			if (lua_type(L, -2) == LUA_TNUMBER && lua_isinteger(L, -2) && lua_tointeger(L, -2) == 1)
			{
				lua_pop(L, 1);
				continue;
			}
			if (lua_type(L, -2) != LUA_TSTRING)
				throw love::Exception("%s option names must be strings", where.c_str());

			std::string key = luaString(L, -2);
			int valueIdx = lua_gettop(L);
			if (!optionAllowed(row.control, key))
				throw love::Exception("%s unknown option '%s'", where.c_str(), key.c_str());

			if (key == "value")
			{
				row.valueOption = readTyped(L, valueIdx, controlValueKind(row.control), where, "option 'value'");
				row.hasValueOption = true;
			}
			else if (key == "min")
			{
				row.hasMin = true;
				if (row.control == ControlKind::SliderInt)
					row.minInt = (int) readInteger(L, valueIdx, where, "option 'min'").integer;
				else
					row.min = readNumber(L, valueIdx, where, "option 'min'").number;
			}
			else if (key == "max")
			{
				row.hasMax = true;
				if (row.control == ControlKind::SliderInt)
					row.maxInt = (int) readInteger(L, valueIdx, where, "option 'max'").integer;
				else
					row.max = readNumber(L, valueIdx, where, "option 'max'").number;
			}
			else if (key == "speed")
			{
				row.speed = readNumber(L, valueIdx, where, "option 'speed'").number;
				if (!(row.speed > 0.0))
					throw love::Exception("%s option 'speed' must be greater than zero", where.c_str());
				row.hasSpeed = true;
			}
			else if (key == "step")
			{
				if (row.control == ControlKind::InputFloat)
					row.floatStep = readNumber(L, valueIdx, where, "option 'step'").number;
				else
					row.step = (int) readInteger(L, valueIdx, where, "option 'step'").integer;
			}
			else if (key == "fastStep")
			{
				row.fastStep = (int) readInteger(L, valueIdx, where, "option 'fastStep'").integer;
			}
			else if (key == "width")
			{
				row.width = readNumber(L, valueIdx, where, "option 'width'").number;
			}
			else if (key == "height")
			{
				if (row.control == ControlKind::Combo)
					row.comboHeight = (int) readInteger(L, valueIdx, where, "option 'height'").integer;
				else
					row.height = readNumber(L, valueIdx, where, "option 'height'").number;
			}
			else if (key == "format")
			{
				row.format = readString(L, valueIdx, where, "option 'format'").string;
				row.hasFormat = true;
			}
			else if (key == "items")
			{
				parseItems(L, valueIdx, row, rowNumber);
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1); // control spec

	lua_rawgeti(L, itemIdx, 3);
	if (lua_type(L, -1) != LUA_TSTRING)
		throw love::Exception("lovex.gui.simple row %d variable name must be a non-empty string", rowNumber);
	row.varName = luaString(L, -1);
	lua_pop(L, 1);
	if (row.varName.empty())
		throw love::Exception("lovex.gui.simple row %d variable name must be a non-empty string", rowNumber);
	if (!vars.insert(row.varName).second)
		throw love::Exception("lovex.gui.simple row %d duplicate variable '%s'", rowNumber, row.varName.c_str());

	if (row.control == ControlKind::Slider || row.control == ControlKind::SliderInt || row.control == ControlKind::Drag)
	{
		if (!row.hasMin)
			throw love::Exception("%s requires option 'min'", where.c_str());
		if (!row.hasMax)
			throw love::Exception("%s requires option 'max'", where.c_str());
		if (row.control == ControlKind::SliderInt)
		{
			if (row.minInt >= row.maxInt)
				throw love::Exception("%s min must be less than max", where.c_str());
		}
		else if (!(row.min < row.max))
		{
			throw love::Exception("%s min must be less than max", where.c_str());
		}
	}
	if (row.control == ControlKind::Drag && !row.hasSpeed)
		throw love::Exception("%s requires option 'speed'", where.c_str());
	if (row.control == ControlKind::Combo)
	{
		if (row.items.empty())
			throw love::Exception("%s requires option 'items'", where.c_str());
		if (row.hasValueOption)
			validateComboValue(row, row.valueOption, rowNumber);
	}
	if (row.control == ControlKind::InputFloat && !row.hasFormat)
	{
		row.format = "%.3f";
		row.hasFormat = true;
	}
}

const char separatorMarker = 0;

std::vector<Row> parseRows(lua_State *L, int tIdx)
{
	if (!lua_istable(L, tIdx))
		throw love::Exception("lovex.gui.simple.form t must be a table");

	std::vector<Row> rows;
	size_t count = lua_rawlen(L, tIdx);
	rows.reserve(count);
	std::set<std::string> vars;

	for (size_t i = 1; i <= count; i++)
	{
		int rowNumber = (int) i;
		lua_rawgeti(L, tIdx, (lua_Integer) i);
		int itemIdx = lua_gettop(L);

		Row row;
		row.number = rowNumber;
		if (lua_islightuserdata(L, itemIdx) && lua_touserdata(L, itemIdx) == &separatorMarker)
		{
			row.kind = RowKind::Separator;
		}
		else if (lua_type(L, itemIdx) == LUA_TSTRING)
		{
			row.kind = RowKind::Text;
			row.text = luaString(L, itemIdx);
		}
		else if (lua_istable(L, itemIdx))
		{
			size_t n = lua_rawlen(L, itemIdx);
			if (n == 2)
			{
				row.kind = RowKind::Static;
				lua_rawgeti(L, itemIdx, 1);
				if (lua_type(L, -1) != LUA_TSTRING)
					throw love::Exception("lovex.gui.simple row %d label must be a string", rowNumber);
				row.label = luaString(L, -1);
				lua_pop(L, 1);
				lua_rawgeti(L, itemIdx, 2);
				if (lua_type(L, -1) != LUA_TSTRING)
					throw love::Exception("lovex.gui.simple row %d static text must be a string", rowNumber);
				row.text = luaString(L, -1);
				lua_pop(L, 1);
			}
			else if (n == 3)
			{
				row.kind = RowKind::Control;
				parseControlRow(L, itemIdx, rowNumber, row, vars);
			}
			else
			{
				throw love::Exception("lovex.gui.simple row %d must be a string, { label, text } or { label, controlSpec, varName }", rowNumber);
			}
		}
		else
		{
			throw love::Exception("lovex.gui.simple row %d must be a string, { label, text } or { label, controlSpec, varName }", rowNumber);
		}

		lua_pop(L, 1);

		if (row.kind == RowKind::Control)
		{
			row.value = defaultControlValue(row);
			if (row.hasValueOption)
				row.value = row.valueOption;
		}

		rows.push_back(std::move(row));
	}

	return rows;
}

ImGuiContext::Settings parseContextSettings(lua_State *L, int idx)
{
	ImGuiContext::Settings settings;

	if (lua_isnoneornil(L, idx))
		return settings;
	if (!lua_istable(L, idx))
		throw love::Exception("lovex.gui.simple.new settings must be a table");

	int table = lua_absindex(L, idx);
	static const char *allowed[] = {"font", "fontSize", "theme", "input"};

	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
			throw love::Exception("lovex.gui.simple.new settings keys must be strings");
		std::string key = luaString(L, -2);
		bool known = false;
		for (const char *name : allowed)
			if (key == name) known = true;
		if (!known)
			throw love::Exception("lovex.gui.simple.new unknown setting '%s'", key.c_str());
		lua_pop(L, 1);
	}

	lua_getfield(L, table, "font");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
			throw love::Exception("lovex.gui.simple.new setting 'font' must be a string");
		settings.font = luaString(L, -1);
	}
	lua_pop(L, 1);

	lua_getfield(L, table, "fontSize");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
			throw love::Exception("lovex.gui.simple.new setting 'fontSize' must be a positive finite number");
		settings.fontSize = lua_tonumber(L, -1);
		if (settings.fontSize <= 0.0)
			throw love::Exception("lovex.gui.simple.new setting 'fontSize' must be a positive finite number");
	}
	lua_pop(L, 1);

	lua_getfield(L, table, "theme");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
			throw love::Exception("lovex.gui.simple.new setting 'theme' must be a string");
		settings.theme = luaString(L, -1);
		if (settings.theme != "dark" && settings.theme != "light")
			throw love::Exception("lovex.gui.simple.new setting 'theme' must be 'dark' or 'light'");
	}
	lua_pop(L, 1);

	lua_getfield(L, table, "input");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TBOOLEAN)
			throw love::Exception("lovex.gui.simple.new setting 'input' must be a boolean");
		settings.input = lua_toboolean(L, -1) != 0;
	}
	lua_pop(L, 1);

	return settings;
}

FormSettings parseFormSettings(lua_State *L, int idx)
{
	FormSettings settings;

	if (lua_isnoneornil(L, idx))
		return settings;
	if (!lua_istable(L, idx))
		throw love::Exception("lovex.gui.simple.form settings must be a table");

	int table = lua_absindex(L, idx);
	static const char *allowed[] = {"id", "title", "x", "y", "width", "height", "collapsed", "open", "values"};

	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
			throw love::Exception("lovex.gui.simple.form settings keys must be strings");
		std::string key = luaString(L, -2);
		bool known = false;
		for (const char *name : allowed)
			if (key == name) known = true;
		if (!known)
			throw love::Exception("lovex.gui.simple.form unknown setting '%s'", key.c_str());
		lua_pop(L, 1);
	}

	auto optionalString = [&](const char *name, std::string &out, bool &present) {
		lua_getfield(L, table, name);
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TSTRING)
				throw love::Exception("lovex.gui.simple.form setting '%s' must be a string", name);
			out = luaString(L, -1);
			present = true;
		}
		lua_pop(L, 1);
	};
	auto optionalNumber = [&](const char *name, float &out, bool &present) {
		lua_getfield(L, table, name);
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
				throw love::Exception("lovex.gui.simple.form setting '%s' must be a finite number", name);
			out = (float) lua_tonumber(L, -1);
			present = true;
		}
		lua_pop(L, 1);
	};
	auto optionalBool = [&](const char *name, bool &out, bool &present) {
		lua_getfield(L, table, name);
		if (!lua_isnil(L, -1))
		{
			if (lua_type(L, -1) != LUA_TBOOLEAN)
				throw love::Exception("lovex.gui.simple.form setting '%s' must be a boolean", name);
			out = lua_toboolean(L, -1) != 0;
			present = true;
		}
		lua_pop(L, 1);
	};

	bool idPresent = false;
	optionalString("id", settings.id, idPresent);
	if (idPresent && settings.id.empty())
		throw love::Exception("lovex.gui.simple.form setting 'id' must be a non-empty string");

	bool titlePresent = false;
	optionalString("title", settings.title, titlePresent);
	optionalNumber("x", settings.x, settings.hasX);
	optionalNumber("y", settings.y, settings.hasY);
	optionalNumber("width", settings.width, settings.hasWidth);
	optionalNumber("height", settings.height, settings.hasHeight);
	optionalBool("collapsed", settings.collapsed, settings.hasCollapsed);
	optionalBool("open", settings.open, settings.hasOpen);

	return settings;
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

bool inputTextMultilineString(const char *label, std::string *str, const ImVec2 &size)
{
	InputTextCallbackData user{str};
	ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
	return ImGui::InputTextMultiline(label, (char *) str->c_str(), str->capacity() + 1, size, flags, inputTextResizeCallback, &user);
}

void drawControl(Row &row)
{
	switch (row.control)
	{
		case ControlKind::Checkbox:
		{
			bool value = row.value.boolean;
			ImGui::Checkbox("##value", &value);
			row.value.boolean = value;
			break;
		}
		case ControlKind::Slider:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			float value = (float) row.value.number;
			ImGui::SliderFloat("##value", &value, (float) row.min, (float) row.max,
				row.hasFormat ? row.format.c_str() : nullptr);
			row.value.number = value;
			break;
		}
		case ControlKind::SliderInt:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			int value = (int) row.value.integer;
			ImGui::SliderInt("##value", &value, row.minInt, row.maxInt,
				row.hasFormat ? row.format.c_str() : nullptr);
			row.value.integer = value;
			break;
		}
		case ControlKind::Drag:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			float value = (float) row.value.number;
			ImGui::DragFloat("##value", &value, (float) row.speed, (float) row.min, (float) row.max,
				row.hasFormat ? row.format.c_str() : nullptr);
			row.value.number = value;
			break;
		}
		case ControlKind::InputInt:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			int value = (int) row.value.integer;
			ImGui::InputInt("##value", &value, row.step, row.fastStep);
			row.value.integer = value;
			break;
		}
		case ControlKind::InputFloat:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			float value = (float) row.value.number;
			ImGui::InputFloat("##value", &value, (float) row.floatStep, (float) (row.floatStep * 10.0),
				row.hasFormat ? row.format.c_str() : "%.3f");
			row.value.number = value;
			break;
		}
		case ControlKind::InputText:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			std::string text = row.value.string;
			inputTextString("##value", &text);
			row.value.string = std::move(text);
			break;
		}
		case ControlKind::InputTextMultiline:
		{
			if (!(row.width > 0.0))
				ImGui::SetNextItemWidth(-FLT_MIN);
			std::string text = row.value.string;
			inputTextMultilineString("##value", &text, ImVec2((float) row.width, (float) row.height));
			row.value.string = std::move(text);
			break;
		}
		case ControlKind::Combo:
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			std::vector<const char *> pointers;
			pointers.reserve(row.items.size());
			for (const std::string &item : row.items)
				pointers.push_back(item.c_str());
			int index = (int) row.value.integer - 1;
			ImGui::Combo("##value", &index, pointers.data(), (int) pointers.size(), row.comboHeight);
			if (index < 0 || index >= (int) pointers.size())
				index = 0;
			row.value.integer = index + 1;
			break;
		}
	}
}

void drawRows(std::vector<Row> &rows)
{
	float labelWidth = 0.0f;
	for (const Row &row : rows)
	{
		if (row.kind == RowKind::Control || row.kind == RowKind::Static)
			labelWidth = std::max(labelWidth, ImGui::CalcTextSize(row.label.c_str()).x);
	}
	labelWidth += ImGui::GetStyle().CellPadding.x * 2.0f;

	size_t index = 0;
	int segment = 0;
	while (index < rows.size())
	{
		if (rows[index].kind == RowKind::Separator)
		{
			ImGui::Separator();
			index++;
			continue;
		}
		if (rows[index].kind == RowKind::Text)
		{
			const Row &row = rows[index];
			ImGui::TextUnformatted(row.text.c_str(), row.text.c_str() + row.text.size());
			index++;
			continue;
		}

		size_t start = index;
		while (index < rows.size() && rows[index].kind != RowKind::Text && rows[index].kind != RowKind::Separator)
			index++;

		std::string tableId = "##lovex_simple_" + std::to_string(segment++);
		if (!ImGui::BeginTable(tableId.c_str(), 2,
			ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings))
			continue;

		ImGui::TableSetupColumn("##label",
			ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
			labelWidth);
		ImGui::TableSetupColumn("##control", ImGuiTableColumnFlags_WidthStretch);

		for (size_t i = start; i < index; i++)
		{
			Row &row = rows[i];
			ImGui::TableNextRow();
			if (ImGui::TableSetColumnIndex(0))
			{
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(row.label.c_str(), row.label.c_str() + row.label.size());
			}
			if (ImGui::TableSetColumnIndex(1))
			{
				if (row.kind == RowKind::Static)
				{
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted(row.text.c_str(), row.text.c_str() + row.text.size());
				}
				else
				{
					ImGui::PushID((int) i);
					drawControl(row);
					ImGui::PopID();
				}
			}
		}
		ImGui::EndTable();
	}
}

void pushResultValue(lua_State *L, const Value &value, int outIdx, const std::string &key)
{
	lua_pushlstring(L, key.data(), key.size());
	switch (value.kind)
	{
		case ValueKind::Boolean:
			lua_pushboolean(L, value.boolean ? 1 : 0);
			break;
		case ValueKind::Number:
			lua_pushnumber(L, value.number);
			break;
		case ValueKind::Integer:
			lua_pushinteger(L, value.integer);
			break;
		case ValueKind::String:
			lua_pushlstring(L, value.string.data(), value.string.size());
			break;
	}
	lua_settable(L, outIdx);
}

SimpleGui *checkSimpleGui(lua_State *L, int idx = 1)
{
	return luax_checktype<SimpleGui>(L, idx);
}

int w_separator(lua_State *L)
{
	lua_pushlightuserdata(L, const_cast<char *>(&separatorMarker));
	return 1;
}

int w_simple_new(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		ImGuiContext::Settings settings = parseContextSettings(L, 1);
		SimpleGui *gui = new SimpleGui(settings);
		luax_pushtype(L, gui);
		gui->release();
		resultCount = 1;
	});
	return resultCount;
}

int w_gui_update(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		double dt = 1.0 / 60.0;
		if (!lua_isnoneornil(L, 1))
		{
			if (lua_type(L, 1) != LUA_TNUMBER)
				throw love::Exception("lovex.gui.update dt must be a positive finite number");
			dt = lua_tonumber(L, 1);
			if (!std::isfinite(dt) || dt <= 0.0)
				throw love::Exception("lovex.gui.update dt must be a positive finite number");
		}

		auto &registry = simpleGuiRegistry();
		for (SimpleGui *gui : registry)
		{
			if (gui->context->isFrameActive())
				throw love::Exception("lovex.gui.update called while a frame is already active");
		}
		for (SimpleGui *gui : registry)
		{
			gui->context->beginFrame(dt);
			gui->submittedForms.clear();
		}
	});
	return 0;
}

int w_gui_render(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		auto &registry = simpleGuiRegistry();
		if (registry.empty())
			return;

		bool anyActive = false;
		for (SimpleGui *gui : registry)
		{
			if (gui->context->isFrameActive())
			{
				anyActive = true;
				break;
			}
		}
		if (!anyActive)
			throw love::Exception("lovex.gui.render requires lovex.gui.update() to begin a frame");

		for (SimpleGui *gui : registry)
		{
			if (gui->context->isFrameActive())
				gui->context->render();
		}
	});
	return 0;
}

int w_Gui_form(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		SimpleGui *gui = checkSimpleGui(L, 1);
		if (!gui->context->isFrameActive())
			throw love::Exception("lovex.gui.simple.form requires lovex.gui.update() to begin a frame");

		FormSettings settings = parseFormSettings(L, 3);
		if (gui->submittedForms.count(settings.id) != 0)
			throw love::Exception("lovex.gui.simple.form duplicate form id '%s' in this frame", settings.id.c_str());

		int valuesIdx = 0;
		if (lua_istable(L, 3))
		{
			lua_getfield(L, 3, "values");
			if (!lua_isnil(L, -1))
			{
				if (!lua_istable(L, -1))
					throw love::Exception("lovex.gui.simple.form setting 'values' must be a table");
				valuesIdx = lua_gettop(L);
			}
			else
			{
				lua_pop(L, 1);
			}
		}

		std::vector<Row> rows = parseRows(L, 2);
		FormState &formState = gui->forms[settings.id];

		for (Row &row : rows)
		{
			if (row.kind != RowKind::Control)
				continue;

			bool resolved = false;
			if (valuesIdx != 0)
			{
				lua_pushlstring(L, row.varName.data(), row.varName.size());
				lua_gettable(L, valuesIdx);
				if (!lua_isnil(L, -1))
				{
					std::string where = "lovex.gui.simple row " + std::to_string(row.number) +
						" control '" + controlName(row.control) + "'";
					Value supplied = readTyped(L, lua_gettop(L), controlValueKind(row.control),
						where, "value for '" + row.varName + "'");
					if (row.control == ControlKind::Combo)
						validateComboValue(row, supplied, row.number);
					row.value = supplied;
					resolved = true;
				}
				lua_pop(L, 1);
			}

			if (!resolved)
			{
				auto stored = formState.values.find(row.varName);
				if (stored != formState.values.end())
				{
					const Value &value = stored->second;
					bool compatible = value.kind == controlValueKind(row.control);
					if (compatible && row.control == ControlKind::Combo)
						compatible = comboValueValid(row, value);
					if (compatible)
						row.value = value;
				}
			}
		}

		if (settings.hasOpen)
		{
			bool changedRequest = !formState.hasOpen || !formState.hasRequestedOpen ||
				formState.requestedOpen != settings.open;
			if (!formState.hasOpen)
				formState.hasOpen = true;
			if (changedRequest)
				formState.open = settings.open;
			formState.hasRequestedOpen = true;
			formState.requestedOpen = settings.open;
		}

		gui->context->setCurrentContext();

		if (settings.hasX || settings.hasY)
			ImGui::SetNextWindowPos(ImVec2(settings.x, settings.y), ImGuiCond_Once);
		if (settings.hasWidth || settings.hasHeight)
			ImGui::SetNextWindowSize(ImVec2(settings.width, settings.height), ImGuiCond_Once);
		if (settings.hasCollapsed)
			ImGui::SetNextWindowCollapsed(settings.collapsed, ImGuiCond_Once);

		std::string windowLabel = settings.title + "##" + settings.id;
		bool *openPtr = formState.hasOpen ? &formState.open : nullptr;
		bool visible = ImGui::Begin(windowLabel.c_str(), openPtr, 0);
		if (visible)
			drawRows(rows);
		ImGui::End();

		gui->submittedForms.insert(settings.id);

		for (const Row &row : rows)
		{
			if (row.kind == RowKind::Control)
				formState.values[row.varName] = row.value;
		}

		lua_newtable(L);
		int outIdx = lua_gettop(L);
		for (const Row &row : rows)
		{
			if (row.kind == RowKind::Control)
				pushResultValue(L, row.value, outIdx, row.varName);
		}
		resultCount = 1;
	});
	return resultCount;
}

const luaL_Reg guiMethods[] = {
	{"form", w_Gui_form},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_gui(lua_State *L)
{
	luax_register_type(L, &SimpleGui::type, guiMethods, nullptr);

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

	lua_pushcfunction(L, w_gui_update);
	lua_setfield(L, guiIndex, "update");
	lua_pushcfunction(L, w_gui_render);
	lua_setfield(L, guiIndex, "render");

	lua_newtable(L);
	int simpleIndex = lua_gettop(L);
	lua_pushcfunction(L, w_simple_new);
	lua_setfield(L, simpleIndex, "new");
	lua_pushcfunction(L, w_separator);
	lua_setfield(L, simpleIndex, "separator");
	lua_pushvalue(L, simpleIndex);
	lua_setfield(L, guiIndex, "simple");

	lua_remove(L, simpleIndex);
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
