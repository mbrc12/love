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

#include "wrap_Input.h"
#include "wrap_Math.h"
#include "Input.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "math/Transform.h"

// SDL
#include <SDL3/SDL.h>

// STD
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string_view>

namespace love
{
namespace lovex
{

namespace
{

const char *const STATE_MT = "lovex.input.state";
const char *const CONTEXT_MT = "lovex.InputContext";
char STATE_MARKER;

struct StateHolder
{
	InputState *state = nullptr;
};

struct ContextUser
{
	Context *context = nullptr;
};

int stateGc(lua_State *L)
{
	StateHolder *holder = static_cast<StateHolder *>(lua_touserdata(L, 1));
	if (holder != nullptr && holder->state != nullptr)
	{
		delete holder->state;
		holder->state = nullptr;
	}
	return 0;
}

InputState *findState(lua_State *L)
{
	lua_rawgetp(L, LUA_REGISTRYINDEX, &STATE_MARKER);
	StateHolder *holder = static_cast<StateHolder *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	if (holder == nullptr || holder->state == nullptr)
		return nullptr;
	return holder->state;
}

InputState *getState(lua_State *L)
{
	InputState *state = findState(L);
	if (state == nullptr)
		luaL_error(L, "lovex.input is not initialized");
	return state;
}

std::string_view actionName(lua_State *L, int idx)
{
	size_t length = 0;
	const char *name = luaL_checklstring(L, idx, &length);
	return std::string_view(name, length);
}

Context *checkContext(lua_State *L, int idx)
{
	ContextUser *user = static_cast<ContextUser *>(luaL_checkudata(L, idx, CONTEXT_MT));
	return user->context;
}

void pushContext(lua_State *L, Context *context)
{
	ContextUser *user = static_cast<ContextUser *>(lua_newuserdatauv(L, sizeof(ContextUser), 0));
	user->context = context;
	luaL_setmetatable(L, CONTEXT_MT);
}

std::string lower(std::string value)
{
	for (char &c : value)
		c = (char) std::tolower((unsigned char) c);
	return value;
}

bool parseScancode(const std::string &raw, int &code)
{
	std::string name = lower(raw);
	if (name == "enter" || name == "return") { code = SDL_SCANCODE_RETURN; return true; }
	if (name == "escape" || name == "esc") { code = SDL_SCANCODE_ESCAPE; return true; }
	if (name == "space") { code = SDL_SCANCODE_SPACE; return true; }
	if (name == "tab") { code = SDL_SCANCODE_TAB; return true; }
	if (name == "backspace") { code = SDL_SCANCODE_BACKSPACE; return true; }
	if (name == "up") { code = SDL_SCANCODE_UP; return true; }
	if (name == "down") { code = SDL_SCANCODE_DOWN; return true; }
	if (name == "left") { code = SDL_SCANCODE_LEFT; return true; }
	if (name == "right") { code = SDL_SCANCODE_RIGHT; return true; }
	if (name == "lshift") { code = SDL_SCANCODE_LSHIFT; return true; }
	if (name == "rshift") { code = SDL_SCANCODE_RSHIFT; return true; }
	if (name == "lctrl" || name == "lcontrol") { code = SDL_SCANCODE_LCTRL; return true; }
	if (name == "rctrl" || name == "rcontrol") { code = SDL_SCANCODE_RCTRL; return true; }
	if (name == "lalt") { code = SDL_SCANCODE_LALT; return true; }
	if (name == "ralt") { code = SDL_SCANCODE_RALT; return true; }
	if (name == "lgui") { code = SDL_SCANCODE_LGUI; return true; }
	if (name == "rgui") { code = SDL_SCANCODE_RGUI; return true; }
	if (name.size() == 1)
	{
		char c = name[0];
		if (c >= 'a' && c <= 'z') { code = SDL_SCANCODE_A + (c - 'a'); return true; }
		if (c >= '0' && c <= '9')
		{
			const SDL_Scancode digits[] = {SDL_SCANCODE_0, SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4,
				SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9};
			code = digits[c - '0'];
			return true;
		}
	}
	SDL_Scancode scan = SDL_GetScancodeFromName(raw.c_str());
	if (scan != SDL_SCANCODE_UNKNOWN)
	{
		code = (int) scan;
		return true;
	}
	return false;
}

bool parseKeycode(const std::string &raw, int &code)
{
	std::string name = lower(raw);
	if (name == "enter" || name == "return") { code = SDLK_RETURN; return true; }
	if (name == "escape" || name == "esc") { code = SDLK_ESCAPE; return true; }
	if (name == "space") { code = SDLK_SPACE; return true; }
	if (name == "tab") { code = SDLK_TAB; return true; }
	if (name == "backspace") { code = SDLK_BACKSPACE; return true; }
	if (name == "up") { code = SDLK_UP; return true; }
	if (name == "down") { code = SDLK_DOWN; return true; }
	if (name == "left") { code = SDLK_LEFT; return true; }
	if (name == "right") { code = SDLK_RIGHT; return true; }
	if (name == "lshift") { code = SDLK_LSHIFT; return true; }
	if (name == "rshift") { code = SDLK_RSHIFT; return true; }
	if (name == "lctrl" || name == "lcontrol") { code = SDLK_LCTRL; return true; }
	if (name == "rctrl" || name == "rcontrol") { code = SDLK_RCTRL; return true; }
	if (name == "lalt") { code = SDLK_LALT; return true; }
	if (name == "ralt") { code = SDLK_RALT; return true; }
	if (name == "lgui") { code = SDLK_LGUI; return true; }
	if (name == "rgui") { code = SDLK_RGUI; return true; }
	if (name.size() == 1)
	{
		char c = name[0];
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
		{
			code = (int) c;
			return true;
		}
	}
	SDL_Keycode key = SDL_GetKeyFromName(raw.c_str());
	if (key != SDLK_UNKNOWN)
	{
		code = (int) key;
		return true;
	}
	return false;
}

bool parseMouseButton(const std::string &raw, int &code)
{
	std::string name = lower(raw);
	if (name == "left" || name == "l") code = 1;
	else if (name == "right" || name == "r") code = 2;
	else if (name == "middle" || name == "m") code = 3;
	else if (name == "x1" || name == "back") code = 4;
	else if (name == "x2" || name == "forward") code = 5;
	else
	{
		char *end = nullptr;
		long value = std::strtol(name.c_str(), &end, 10);
		if (end == name.c_str() || *end != '\0' || value < 1 || value > 32)
			return false;
		code = (int) value;
	}
	return true;
}

bool parsePadButton(const std::string &raw, int &code)
{
	std::string name = lower(raw);
	if (name == "a") code = SDL_GAMEPAD_BUTTON_SOUTH;
	else if (name == "b") code = SDL_GAMEPAD_BUTTON_EAST;
	else if (name == "x") code = SDL_GAMEPAD_BUTTON_WEST;
	else if (name == "y") code = SDL_GAMEPAD_BUTTON_NORTH;
	else if (name == "back" || name == "select") code = SDL_GAMEPAD_BUTTON_BACK;
	else if (name == "guide") code = SDL_GAMEPAD_BUTTON_GUIDE;
	else if (name == "start") code = SDL_GAMEPAD_BUTTON_START;
	else if (name == "leftstick") code = SDL_GAMEPAD_BUTTON_LEFT_STICK;
	else if (name == "rightstick") code = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
	else if (name == "leftshoulder" || name == "lb") code = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER;
	else if (name == "rightshoulder" || name == "rb") code = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
	else if (name == "dpadup" || name == "dpup") code = SDL_GAMEPAD_BUTTON_DPAD_UP;
	else if (name == "dpaddown" || name == "dpdown") code = SDL_GAMEPAD_BUTTON_DPAD_DOWN;
	else if (name == "dpadleft" || name == "dpleft") code = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
	else if (name == "dpadright" || name == "dpright") code = SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
	else if (name == "misc1") code = SDL_GAMEPAD_BUTTON_MISC1;
	else if (name == "touchpad") code = SDL_GAMEPAD_BUTTON_TOUCHPAD;
	else
	{
		SDL_GamepadButton button = SDL_GetGamepadButtonFromString(raw.c_str());
		if (button == SDL_GAMEPAD_BUTTON_INVALID)
			return false;
		code = (int) button;
	}
	return true;
}

bool parsePadAxis(const std::string &raw, int &code)
{
	std::string name = lower(raw);
	if (name == "leftx") code = SDL_GAMEPAD_AXIS_LEFTX;
	else if (name == "lefty") code = SDL_GAMEPAD_AXIS_LEFTY;
	else if (name == "rightx") code = SDL_GAMEPAD_AXIS_RIGHTX;
	else if (name == "righty") code = SDL_GAMEPAD_AXIS_RIGHTY;
	else if (name == "lefttrigger" || name == "triggerleft") code = SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
	else if (name == "righttrigger" || name == "triggerright") code = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
	else
	{
		SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(raw.c_str());
		if (axis == SDL_GAMEPAD_AXIS_INVALID)
			return false;
		code = (int) axis;
	}
	return true;
}

bool validModifierName(const std::string &name)
{
	static const std::set<std::string> names = {
		"shift", "ctrl", "control", "alt", "gui", "super", "meta",
		"lshift", "rshift", "lctrl", "rctrl", "lalt", "ralt", "lgui", "rgui"
	};
	return names.find(name) != names.end();
}

ActionType parseActionType(lua_State *L, int idx)
{
	const char *str = luaL_checkstring(L, idx);
	if (strcmp(str, "button") == 0) return ActionType::BUTTON;
	if (strcmp(str, "axis") == 0) return ActionType::AXIS;
	if (strcmp(str, "vector2") == 0) return ActionType::VECTOR2;
	luaL_error(L, "input action type must be 'button', 'axis' or 'vector2'");
	return ActionType::BUTTON;
}

bool bindingKindAllowed(ActionType type, Binding::Kind kind)
{
	switch (type)
	{
		case ActionType::BUTTON:
			return kind == Binding::SCANCODE || kind == Binding::KEYCODE || kind == Binding::MOUSE_BUTTON
				|| kind == Binding::PAD_BUTTON || kind == Binding::PAD_AXIS || kind == Binding::STICK_DIRECTION;
		case ActionType::AXIS:
			return kind == Binding::SCANCODE || kind == Binding::KEYCODE || kind == Binding::MOUSE_BUTTON
				|| kind == Binding::PAD_BUTTON || kind == Binding::PAD_AXIS;
		case ActionType::VECTOR2:
			return kind == Binding::STICK || kind == Binding::DPAD || kind == Binding::KEY_VECTOR;
	}
	return false;
}

Binding parseBindingString(lua_State *L, const std::string &text, ActionType type)
{
	Binding binding;
	binding.label = text;

	if (lower(text) == "dpad")
	{
		binding.kind = Binding::DPAD;
		if (!bindingKindAllowed(type, binding.kind))
			luaL_error(L, "dpad binding cannot feed this action type");
		return binding;
	}

	size_t colon = text.find(':');
	std::string prefix = colon == std::string::npos ? text : lower(text.substr(0, colon));
	std::string name = colon == std::string::npos ? "" : text.substr(colon + 1);
	if (colon == std::string::npos)
		luaL_error(L, "input binding '%s' needs a prefix such as 'scan:' or 'pad:'", text.c_str());

	if (prefix == "scan" || prefix == "key")
	{
		int code = 0;
		bool ok = prefix == "scan" ? parseScancode(name, code) : parseKeycode(name, code);
		if (!ok)
			luaL_error(L, "unknown %s name '%s'", prefix.c_str(), name.c_str());
		binding.kind = prefix == "scan" ? Binding::SCANCODE : Binding::KEYCODE;
		binding.code = code;
	}
	else if (prefix == "mouse")
	{
		int code = 0;
		if (!parseMouseButton(name, code))
			luaL_error(L, "unknown mouse button '%s'", name.c_str());
		binding.kind = Binding::MOUSE_BUTTON;
		binding.code = code;
	}
	else if (prefix == "pad")
	{
		int code = 0;
		if (parsePadButton(name, code))
			binding.kind = Binding::PAD_BUTTON;
		else if (parsePadAxis(name, code))
			binding.kind = Binding::PAD_AXIS;
		else
			luaL_error(L, "unknown gamepad control '%s'", name.c_str());
		binding.code = code;
	}
	else if (prefix == "stick")
	{
		size_t dirColon = name.find(':');
		std::string sideName = dirColon == std::string::npos ? name : name.substr(0, dirColon);
		std::string dirName = dirColon == std::string::npos ? "" : name.substr(dirColon + 1);
		if (sideName != "left" && sideName != "right")
			luaL_error(L, "stick binding must start with 'stick:left' or 'stick:right'");
		binding.side = sideName == "left" ? 0 : 1;
		if (dirName.empty())
			binding.kind = Binding::STICK;
		else
		{
			binding.kind = Binding::STICK_DIRECTION;
			if (dirName == "up") binding.code = 0;
			else if (dirName == "down") binding.code = 1;
			else if (dirName == "left") binding.code = 2;
			else if (dirName == "right") binding.code = 3;
			else luaL_error(L, "stick direction must be up, down, left or right");
		}
	}
	else if (prefix == "dpad")
	{
		if (!name.empty())
			luaL_error(L, "dpad binding must be exactly 'dpad'");
		binding.kind = Binding::DPAD;
	}
	else
		luaL_error(L, "unknown input binding prefix '%s'", prefix.c_str());

	if (!bindingKindAllowed(type, binding.kind))
		luaL_error(L, "binding '%s' cannot feed this action type", text.c_str());
	return binding;
}

Binding parseKeyVector(lua_State *L, int idx, const std::string &label, ActionType type)
{
	Binding binding;
	binding.kind = Binding::KEY_VECTOR;
	binding.label = label;

	lua_getfield(L, idx, "keys");
	int keysIdx = lua_gettop(L);
	if (!lua_istable(L, keysIdx))
		luaL_error(L, "key vector binding needs a 'keys' table");

	static const char *const dirNames[4] = {"up", "down", "left", "right"};
	for (int i = 0; i < 4; i++)
	{
		lua_getfield(L, keysIdx, dirNames[i]);
		if (!lua_isnil(L, -1))
		{
			const char *dir = luaL_checkstring(L, -1);
			Binding parsed = parseBindingString(L, dir, ActionType::BUTTON);
			binding.directions[i].kind = parsed.kind;
			binding.directions[i].code = parsed.code;
			binding.directions[i].label = parsed.label;
		}
		else
		{
			binding.directions[i] = Binding::Direction();
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	binding.label = label;
	if (!bindingKindAllowed(type, binding.kind))
		luaL_error(L, "key vectors only feed vector2 actions");
	return binding;
}

Binding parseBinding(lua_State *L, int idx, ActionType type)
{
	if (lua_type(L, idx) == LUA_TSTRING)
	{
		const char *text = luaL_checkstring(L, idx);
		return parseBindingString(L, text, type);
	}
	if (lua_istable(L, idx))
	{
		lua_getfield(L, idx, "keys");
		bool hasKeys = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (!hasKeys)
			luaL_error(L, "table bindings must use a 'keys' table");
		return parseKeyVector(L, idx, "keys", type);
	}
	luaL_error(L, "input bindings must be strings or key-vector tables");
	return Binding();
}

void checkOptionKeys(lua_State *L, int idx)
{
	static const std::set<std::string> names = {
		"buffer", "threshold", "releaseThreshold", "deadzone", "hold", "tap",
		"multiTap", "repeat", "mods", "chord"
	};
	idx = lua_absindex(L, idx);
	lua_pushnil(L);
	while (lua_next(L, idx) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
			luaL_error(L, "input action option keys must be strings");
		std::string key = lua_tostring(L, -2);
		if (names.find(key) == names.end())
			luaL_error(L, "unknown input action option '%s'", key.c_str());
		lua_pop(L, 1);
	}
}

ActionOptions parseOptions(lua_State *L, int idx, ActionType type)
{
	ActionOptions options;
	options.deadzone = type == ActionType::VECTOR2 ? 0.25 : 0.0;
	if (lua_isnoneornil(L, idx))
		return options;
	if (!lua_istable(L, idx))
		luaL_error(L, "input action options must be a table");
	idx = lua_absindex(L, idx);
	checkOptionKeys(L, idx);

	lua_getfield(L, idx, "buffer");
	if (!lua_isnil(L, -1)) options.buffer = std::max(0.0, luaL_checknumber(L, -1));
	lua_pop(L, 1);

	bool hasThreshold = false;
	lua_getfield(L, idx, "threshold");
	if (!lua_isnil(L, -1))
	{
		options.threshold = luaL_checknumber(L, -1);
		hasThreshold = true;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "releaseThreshold");
	if (!lua_isnil(L, -1))
		options.releaseThreshold = luaL_checknumber(L, -1);
	else if (hasThreshold)
		options.releaseThreshold = options.threshold * 0.8;
	lua_pop(L, 1);

	if (options.threshold < 0.0 || options.threshold > 1.0)
		luaL_error(L, "threshold must be between 0 and 1");
	if (options.releaseThreshold < 0.0 || options.releaseThreshold > 1.0)
		luaL_error(L, "releaseThreshold must be between 0 and 1");
	if (options.releaseThreshold > options.threshold)
		luaL_error(L, "releaseThreshold must not be greater than threshold");

	lua_getfield(L, idx, "deadzone");
	if (!lua_isnil(L, -1)) options.deadzone = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (options.deadzone < 0.0 || options.deadzone >= 1.0)
		luaL_error(L, "deadzone must be in [0, 1)");

	lua_getfield(L, idx, "hold");
	if (!lua_isnil(L, -1)) options.hold = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (options.hold < 0.0) luaL_error(L, "hold must be non-negative");

	lua_getfield(L, idx, "tap");
	if (!lua_isnil(L, -1)) options.tap = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (options.tap < 0.0) luaL_error(L, "tap must be non-negative");

	lua_getfield(L, idx, "multiTap");
	if (!lua_isnil(L, -1))
	{
		if (!lua_istable(L, -1))
			luaL_error(L, "multiTap must be a table");
		int mt = lua_gettop(L);
		lua_getfield(L, mt, "count");
		options.multiTapCount = (int) luaL_optinteger(L, -1, 2);
		lua_pop(L, 1);
		lua_getfield(L, mt, "window");
		options.multiTapWindow = (double) luaL_optnumber(L, -1, 0.3);
		lua_pop(L, 1);
		if (options.multiTapCount < 1) luaL_error(L, "multiTap.count must be positive");
		if (options.multiTapWindow <= 0.0) luaL_error(L, "multiTap.window must be positive");
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "repeat");
	if (!lua_isnil(L, -1))
	{
		if (!lua_istable(L, -1))
			luaL_error(L, "repeat must be a table");
		int rep = lua_gettop(L);
		lua_getfield(L, rep, "delay");
		options.repeatDelay = (double) luaL_optnumber(L, -1, 0.35);
		lua_pop(L, 1);
		lua_getfield(L, rep, "rate");
		options.repeatRate = (double) luaL_optnumber(L, -1, 0.05);
		lua_pop(L, 1);
		if (options.repeatDelay < 0.0 || options.repeatRate <= 0.0)
			luaL_error(L, "repeat needs a non-negative delay and a positive rate");
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "mods");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) == LUA_TSTRING)
			options.modifiers.push_back(lower(lua_tostring(L, -1)));
		else if (lua_istable(L, -1))
		{
			int mods = lua_gettop(L);
			for (size_t i = 1; i <= lua_rawlen(L, mods); i++)
			{
				lua_rawgeti(L, mods, (int) i);
				if (!lua_isstring(L, -1))
					luaL_error(L, "mods entries must be strings");
				options.modifiers.push_back(lower(lua_tostring(L, -1)));
				lua_pop(L, 1);
			}
		}
		else
			luaL_error(L, "mods must be a string or an array of strings");
		for (const std::string &mod : options.modifiers)
		{
			if (!validModifierName(mod))
				luaL_error(L, "unknown modifier '%s'", mod.c_str());
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "chord");
	if (!lua_isnil(L, -1))
		options.chord = luaL_checkstring(L, -1);
	lua_pop(L, 1);

	return options;
}

int bindFromStack(lua_State *L, Context *context, int nameIdx)
{
	InputState *state = getState(L);
	const char *name = luaL_checkstring(L, nameIdx);
	ActionType type = parseActionType(L, nameIdx + 1);

	if (!lua_istable(L, nameIdx + 2))
		luaL_error(L, "input bindings must be an array table");

	ActionDef action;
	action.name = name;
	action.type = type;
	action.options = parseOptions(L, nameIdx + 3, type);

	int count = (int) lua_rawlen(L, nameIdx + 2);
	for (int i = 1; i <= count; i++)
	{
		lua_rawgeti(L, nameIdx + 2, i);
		Binding binding = parseBinding(L, -1, type);
		lua_pop(L, 1);
		action.bindings.push_back(binding);
	}

	try
	{
		state->addAction(context, std::move(action));
	}
	catch (const std::exception &e)
	{
		return luaL_error(L, "%s", e.what());
	}

	return 0;
}

int w_update(lua_State *L)
{
	double dt = (double) luaL_optnumber(L, 1, 0.0);
	getState(L)->update(dt);
	return 0;
}

int w_bind(lua_State *L)
{
	InputState *state = getState(L);
	return bindFromStack(L, state->getDefaultContext(), 1);
}

int w_context(lua_State *L)
{
	InputState *state = getState(L);
	const char *name = luaL_checkstring(L, 1);
	Context *context = state->getOrCreateContext(name);
	if (!lua_isnoneornil(L, 2))
	{
		if (!lua_istable(L, 2))
			luaL_error(L, "context options must be a table");
		lua_getfield(L, 2, "priority");
		if (!lua_isnil(L, -1)) context->priority = (int) luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 2, "exclusive");
		if (!lua_isnil(L, -1)) context->exclusive = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, 2, "enabled");
		if (!lua_isnil(L, -1)) context->enabled = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	pushContext(L, context);
	return 1;
}

int w_push(lua_State *L)
{
	InputState *state = getState(L);
	Context *context = nullptr;
	if (lua_type(L, 1) == LUA_TSTRING)
	{
		context = state->getContext(lua_tostring(L, 1));
		if (context == nullptr)
			return luaL_error(L, "unknown input context '%s'", lua_tostring(L, 1));
	}
	else
		context = checkContext(L, 1);
	state->pushContext(context);
	pushContext(L, context);
	return 1;
}

int w_pop(lua_State *L)
{
	InputState *state = getState(L);
	Context *context = lua_isnoneornil(L, 1) ? nullptr : checkContext(L, 1);
	Context *popped = state->popContext(context);
	if (popped == nullptr)
	{
		lua_pushnil(L);
		return 1;
	}
	pushContext(L, popped);
	return 1;
}

int w_held(lua_State *L)
{
	ActionDef *action = getState(L)->findAction(actionName(L, 1));
	luax_pushboolean(L, action != nullptr && action->down);
	return 1;
}

int w_pressed(lua_State *L)
{
	ActionDef *action = getState(L)->findAction(actionName(L, 1));
	luax_pushboolean(L, action != nullptr && action->pressed);
	return 1;
}

int w_released(lua_State *L)
{
	ActionDef *action = getState(L)->findAction(actionName(L, 1));
	luax_pushboolean(L, action != nullptr && action->released);
	return 1;
}

bool bufferValid(const ActionDef *action, double now, double &left)
{
	left = 0.0;
	if (action == nullptr || action->options.buffer <= 0.0)
		return false;
	double cutoff = now - action->options.buffer;
	for (double t : action->bufferedPresses)
	{
		if (t >= cutoff)
		{
			left = (t + action->options.buffer) - now;
			return true;
		}
	}
	return false;
}

int w_buffered(lua_State *L)
{
	ActionDef *action = getState(L)->findAction(actionName(L, 1));
	double left = 0.0;
	luax_pushboolean(L, bufferValid(action, getState(L)->getTime(), left));
	return 1;
}

int w_claim(lua_State *L)
{
	ActionDef *action = getState(L)->findAction(actionName(L, 1));
	if (action == nullptr || action->options.buffer <= 0.0)
	{
		lua_pushboolean(L, false);
		return 1;
	}
	double now = getState(L)->getTime();
	double cutoff = now - action->options.buffer;
	for (size_t i = 0; i < action->bufferedPresses.size(); i++)
	{
		if (action->bufferedPresses[i] >= cutoff)
		{
			action->bufferedPresses.erase(action->bufferedPresses.begin() + i);
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int w_value(lua_State *L)
{
	ActionDef *action = getState(L)->findAction(actionName(L, 1));
	if (action == nullptr)
	{
		lua_pushnil(L);
		return 1;
	}
	if (action->type == ActionType::VECTOR2)
		pushVec2(L, action->vector);
	else
		lua_pushnumber(L, action->scalar);
	return 1;
}

int w_status(lua_State *L)
{
	InputState *state = getState(L);
	ActionDef *action = state->findAction(actionName(L, 1));
	if (action == nullptr)
	{
		lua_pushnil(L);
		return 1;
	}

	lua_createtable(L, 0, 7);

	const char *phase = getInteractionPhaseName(action->phase);
	if (phase != nullptr)
		lua_pushstring(L, phase);
	else
		lua_pushnil(L);
	lua_setfield(L, -2, "phase");

	lua_pushnumber(L, action->progress);
	lua_setfield(L, -2, "progress");

	double heldFor = action->down ? std::max(0.0, state->getTime() - action->pressTime) : 0.0;
	lua_pushnumber(L, heldFor);
	lua_setfield(L, -2, "heldFor");

	lua_pushinteger(L, action->repeatCount);
	lua_setfield(L, -2, "repeat");

	if (!action->source.empty())
		lua_pushstring(L, action->source.c_str());
	else
		lua_pushnil(L);
	lua_setfield(L, -2, "source");

	double left = 0.0;
	bool buffered = bufferValid(action, state->getTime(), left);
	luax_pushboolean(L, buffered);
	lua_setfield(L, -2, "buffered");
	lua_pushnumber(L, left);
	lua_setfield(L, -2, "bufferLeft");

	return 1;
}

int w_pointer(lua_State *L)
{
	const PointerState &pointer = getState(L)->getPointer();
	lua_createtable(L, 0, 8);
	lua_pushnumber(L, pointer.x); lua_setfield(L, -2, "x");
	lua_pushnumber(L, pointer.y); lua_setfield(L, -2, "y");
	lua_pushnumber(L, pointer.dx); lua_setfield(L, -2, "dx");
	lua_pushnumber(L, pointer.dy); lua_setfield(L, -2, "dy");
	luax_pushboolean(L, pointer.down); lua_setfield(L, -2, "down");
	luax_pushboolean(L, pointer.pressed); lua_setfield(L, -2, "pressed");
	luax_pushboolean(L, pointer.released); lua_setfield(L, -2, "released");
	lua_pushstring(L, pointer.source.c_str()); lua_setfield(L, -2, "source");
	return 1;
}

int w_setPointerTransform(lua_State *L)
{
	InputState *state = getState(L);
	if (lua_isnoneornil(L, 1))
		state->clearPointerTransform();
	else if (luax_istype(L, 1, math::Transform::type))
		state->setPointerTransform(luax_checktype<math::Transform>(L, 1)->getMatrix());
	else
		return luaL_error(L, "setPointerTransform expects a love.math.Transform or nil");
	return 0;
}

int w_getPointerTransform(lua_State *L)
{
	InputState *state = getState(L);
	if (!state->hasPointerTransform)
	{
		lua_pushnil(L);
		return 1;
	}
	math::Transform *transform = new math::Transform(state->getPointerMatrix());
	luax_pushtype(L, transform);
	transform->release();
	return 1;
}

int w_clear(lua_State *L)
{
	getState(L)->clear();
	return 0;
}

int w_inject(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_error(L, "inject expects an event table");
	InputState *state = getState(L);
	lua_getfield(L, 1, "type");
	const char *type = luaL_checkstring(L, -1);
	RawEvent event;

	auto getNumber = [&](const char *field, double fallback) -> double {
		lua_getfield(L, 1, field);
		double value = lua_isnil(L, -1) ? fallback : luaL_checknumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto getInteger = [&](const char *field, int fallback) -> int {
		lua_getfield(L, 1, field);
		int value = lua_isnil(L, -1) ? fallback : (int) luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto getString = [&](const char *field) -> std::string {
		lua_getfield(L, 1, field);
		std::string value = lua_isnil(L, -1) ? "" : luaL_checkstring(L, -1);
		lua_pop(L, 1);
		return value;
	};

	if (strcmp(type, "keydown") == 0 || strcmp(type, "keyup") == 0)
	{
		event.kind = strcmp(type, "keydown") == 0 ? RawEvent::KEY_DOWN : RawEvent::KEY_UP;
		std::string scan = getString("scan");
		std::string key = getString("key");
		if (!scan.empty() && !parseScancode(scan, event.scan))
			return luaL_error(L, "unknown scancode '%s'", scan.c_str());
		if (!key.empty() && !parseKeycode(key, event.key))
			return luaL_error(L, "unknown key '%s'", key.c_str());
		if (scan.empty() && key.empty())
			return luaL_error(L, "key events need scan or key");
		if (scan.empty())
			event.scan = (int) SDL_GetScancodeFromKey((SDL_Keycode) event.key, nullptr);
		if (key.empty())
			event.key = (int) SDL_GetKeyFromScancode((SDL_Scancode) event.scan, SDL_KMOD_NONE, true);
	}
	else if (strcmp(type, "mousedown") == 0 || strcmp(type, "mouseup") == 0)
	{
		event.kind = strcmp(type, "mousedown") == 0 ? RawEvent::MOUSE_DOWN : RawEvent::MOUSE_UP;
		lua_getfield(L, 1, "button");
		if (lua_isnil(L, -1))
			return luaL_error(L, "mouse events need a button");
		int button = 0;
		if (lua_type(L, -1) == LUA_TSTRING)
		{
			if (!parseMouseButton(lua_tostring(L, -1), button))
				return luaL_error(L, "unknown mouse button");
		}
		else
			button = (int) luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		event.button = button;
		event.x = getNumber("x", 0.0);
		event.y = getNumber("y", 0.0);
	}
	else if (strcmp(type, "mousemove") == 0)
	{
		event.kind = RawEvent::MOUSE_MOVE;
		event.x = getNumber("x", 0.0);
		event.y = getNumber("y", 0.0);
		event.dx = getNumber("dx", 0.0);
		event.dy = getNumber("dy", 0.0);
	}
	else if (strcmp(type, "gamepadpressed") == 0 || strcmp(type, "gamepadreleased") == 0
		|| strcmp(type, "gamepadaxis") == 0)
	{
		event.device = getInteger("device", 0);
		if (strcmp(type, "gamepadaxis") == 0)
		{
			event.kind = RawEvent::PAD_AXIS;
			int axis = 0;
			if (!parsePadAxis(getString("axis"), axis))
				return luaL_error(L, "unknown gamepad axis");
			event.axis = axis;
			event.value = getNumber("value", 0.0);
		}
		else
		{
			event.kind = strcmp(type, "gamepadpressed") == 0 ? RawEvent::PAD_DOWN : RawEvent::PAD_UP;
			int button = 0;
			if (!parsePadButton(getString("button"), button))
				return luaL_error(L, "unknown gamepad button");
			event.button = button;
		}
	}
	else if (strcmp(type, "touchdown") == 0 || strcmp(type, "touchup") == 0 || strcmp(type, "touchmove") == 0)
	{
		event.kind = strcmp(type, "touchdown") == 0 ? RawEvent::FINGER_DOWN
			: (strcmp(type, "touchup") == 0 ? RawEvent::FINGER_UP : RawEvent::FINGER_MOVE);
		event.finger = (int64_t) getNumber("id", 0.0);
		event.x = getNumber("x", 0.0);
		event.y = getNumber("y", 0.0);
		event.dx = getNumber("dx", 0.0);
		event.dy = getNumber("dy", 0.0);
	}
	else if (strcmp(type, "focuslost") == 0)
	{
		event.kind = RawEvent::FOCUS_LOST;
	}
	else
	{
		return luaL_error(L, "unknown input event type '%s'", type);
	}

	lua_pop(L, 1); // type string
	state->inject(event);
	return 0;
}

const luaL_Reg inputFunctions[] = {
	{"update", w_update},
	{"bind", w_bind},
	{"context", w_context},
	{"push", w_push},
	{"pop", w_pop},
	{"held", w_held},
	{"pressed", w_pressed},
	{"released", w_released},
	{"value", w_value},
	{"claim", w_claim},
	{"buffered", w_buffered},
	{"status", w_status},
	{"pointer", w_pointer},
	{"setPointerTransform", w_setPointerTransform},
	{"getPointerTransform", w_getPointerTransform},
	{"clear", w_clear},
	{"inject", w_inject},
	{0, 0}
};

int contextBind(lua_State *L)
{
	Context *context = checkContext(L, 1);
	bindFromStack(L, context, 2);
	lua_pushvalue(L, 1);
	return 1;
}

int contextUnbind(lua_State *L)
{
	Context *context = checkContext(L, 1);
	std::string_view name = actionName(L, 2);
	for (auto it = context->actions.begin(); it != context->actions.end(); ++it)
	{
		if (std::string_view(it->name) == name)
		{
			context->actions.erase(it);
			context->rebuildIndex();
			break;
		}
	}
	lua_pushvalue(L, 1);
	return 1;
}

int contextClear(lua_State *L)
{
	checkContext(L, 1)->clear();
	lua_pushvalue(L, 1);
	return 1;
}

int contextSetPriority(lua_State *L)
{
	checkContext(L, 1)->priority = (int) luaL_checkinteger(L, 2);
	lua_pushvalue(L, 1);
	return 1;
}

int contextSetExclusive(lua_State *L)
{
	checkContext(L, 1)->exclusive = lua_toboolean(L, 2) != 0;
	lua_pushvalue(L, 1);
	return 1;
}

int contextSetEnabled(lua_State *L)
{
	checkContext(L, 1)->enabled = lua_toboolean(L, 2) != 0;
	lua_pushvalue(L, 1);
	return 1;
}

int contextGetName(lua_State *L)
{
	lua_pushstring(L, checkContext(L, 1)->name.c_str());
	return 1;
}

const luaL_Reg contextFunctions[] = {
	{"bind", contextBind},
	{"unbind", contextUnbind},
	{"clear", contextClear},
	{"setPriority", contextSetPriority},
	{"setExclusive", contextSetExclusive},
	{"setEnabled", contextSetEnabled},
	{"getName", contextGetName},
	{0, 0}
};

void installContextMetatable(lua_State *L)
{
	luaL_newmetatable(L, CONTEXT_MT);
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "__index");
	lua_pushliteral(L, "lovex.InputContext");
	lua_setfield(L, -2, "__name");
	luaL_setfuncs(L, contextFunctions, 0);
	lua_pop(L, 1);
}

} // namespace

void setPointerTransformFromManager(lua_State *L, const Matrix4 &matrix)
{
	InputState *state = findState(L);
	if (state != nullptr)
		state->setPointerTransform(matrix);
}

void clearPointerTransformFromManager(lua_State *L)
{
	InputState *state = findState(L);
	if (state != nullptr)
		state->clearPointerTransform();
}

extern "C" int luaopen_lovex_input(lua_State *L)
{
	installContextMetatable(L);

	luaL_newmetatable(L, STATE_MT);
	lua_pushcfunction(L, stateGc);
	lua_setfield(L, -2, "__gc");
	lua_pushliteral(L, "lovex.input.state");
	lua_setfield(L, -2, "__name");
	lua_pop(L, 1);

	StateHolder *holder = static_cast<StateHolder *>(lua_newuserdatauv(L, sizeof(StateHolder), 0));
	holder->state = new InputState();
	luaL_setmetatable(L, STATE_MT);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &STATE_MARKER);

	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);
	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, inputFunctions, 0);
	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "input");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
