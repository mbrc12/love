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

#include "StateMachine.h"

// LOVE
#include "common/Exception.h"
#include "common/Reference.h"

// STD
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr const char *SM_MT = "lovex.util.StateMachine";
constexpr uint32_t SM_MAGIC = 0x53544d00u;

struct StateMachineImpl
{
	std::unique_ptr<Reference> states;
	std::string current;
	std::vector<std::string> history; // newest first, previous states only
	size_t historySize = 4;
	bool busy = false; // true while enter/exit hooks run
};

struct SMUser
{
	StateMachineImpl *impl = nullptr;
	uint32_t magic = SM_MAGIC;
};

struct BusyGuard
{
	StateMachineImpl *impl;
	explicit BusyGuard(StateMachineImpl *impl) : impl(impl) { impl->busy = true; }
	~BusyGuard() { impl->busy = false; }
};

StateMachineImpl *checkStateMachine(lua_State *L, int idx)
{
	SMUser *user = static_cast<SMUser *>(luaL_testudata(L, idx, SM_MT));
	if (user == nullptr)
		throw love::Exception("bad argument #%d (lovex.util.StateMachine expected)", idx);
	if (user->magic != SM_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.util.StateMachine");
	return user->impl;
}

std::string luaErrorString(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	if (lua_type(L, idx) == LUA_TSTRING)
	{
		size_t length = 0;
		const char *text = lua_tolstring(L, idx, &length);
		return std::string(text, length);
	}
	if (lua_isnil(L, idx))
		return "Lua callback raised a nil error";
	lua_pushcfunction(L, [](lua_State *L) -> int {
		const char *text = luaL_tolstring(L, 1, nullptr);
		(void) text;
		return 1;
	});
	lua_pushvalue(L, idx);
	if (lua_pcall(L, 1, 1, 0) != LUA_OK)
	{
		lua_pop(L, 1);
		return "Lua callback raised a non-string error";
	}
	size_t length = 0;
	const char *text = lua_tolstring(L, -1, &length);
	std::string result = text != nullptr ? std::string(text, length) : std::string("Lua callback raised a non-string error");
	lua_pop(L, 1);
	return result;
}

int tracebackHandler(lua_State *L)
{
	const char *message = "(non-string error)";
	if (lua_type(L, 1) == LUA_TSTRING)
		message = lua_tostring(L, 1);
	else if (!lua_isnil(L, 1))
	{
		luaL_tolstring(L, 1, nullptr);
		message = lua_tostring(L, -1);
	}
	luaL_traceback(L, L, message, 1);
	return 1;
}

void validateStateHook(lua_State *L, int stateIdx, const char *stateName, const char *hook)
{
	stateIdx = lua_absindex(L, stateIdx);
	lua_getfield(L, stateIdx, hook);
	if (!lua_isnil(L, -1) && !lua_isfunction(L, -1))
	{
		lua_pop(L, 1);
		throw love::Exception("StateMachine state '%s'.%s must be a function", stateName, hook);
	}
	lua_pop(L, 1);
}

// Calls stateName[hook](state, machine, ...). Returns false when the hook is absent.
template <typename PushArgs>
bool callStateHook(lua_State *L, StateMachineImpl *impl, int selfIdx, const std::string &stateName,
	const char *hook, PushArgs pushArgs)
{
	int base = lua_gettop(L);
	if (!lua_checkstack(L, 8))
		throw love::Exception("Lua stack is too full to call a StateMachine hook");
	impl->states->push(L); // states table
	lua_getfield(L, -1, stateName.c_str()); // state table
	if (!lua_istable(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("StateMachine state '%s' must be a table", stateName.c_str());
	}

	lua_getfield(L, -1, hook); // hook function
	if (lua_isnil(L, -1))
	{
		lua_settop(L, base);
		return false;
	}
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, base);
		throw love::Exception("StateMachine state '%s'.%s must be a function", stateName.c_str(), hook);
	}

	// Stack: states, state, function. Keep the error handler below the function
	// and arguments so lua_pcall sees the function at top-nargs.
	lua_pushcfunction(L, tracebackHandler);
	lua_insert(L, -2);
	int handler = lua_gettop(L) - 1;
	lua_pushvalue(L, -3); // state as self
	lua_pushvalue(L, selfIdx); // machine userdata
	int nargs = 2;
	pushArgs(L, nargs);

	int status = lua_pcall(L, nargs, 0, handler);
	if (status != LUA_OK)
	{
		std::string message = luaErrorString(L, -1);
		lua_settop(L, base);
		throw love::Exception("%s", message.c_str());
	}
	lua_settop(L, base);
	return true;
}

void doSwitch(lua_State *L, StateMachineImpl *impl, int selfIdx, const std::string &next,
	int extraStart, int extraCount)
{
	if (impl->busy)
		throw love::Exception("StateMachine cannot switch states while entering or exiting a state");

	// Confirm the target is a declared state before touching the current state.
	impl->states->push(L);
	lua_getfield(L, -1, next.c_str());
	bool exists = lua_istable(L, -1);
	lua_pop(L, 2);
	if (!exists)
		throw love::Exception("unknown StateMachine state '%s'", next.c_str());

	BusyGuard guard(impl);

	callStateHook(L, impl, selfIdx, impl->current, "exit", [](lua_State *, int &) {});

	impl->history.insert(impl->history.begin(), impl->current);
	if (impl->history.size() > impl->historySize)
		impl->history.resize(impl->historySize);

	impl->current = next;
	callStateHook(L, impl, selfIdx, next, "enter", [&](lua_State *L, int &nargs) {
		if (!lua_checkstack(L, extraCount + 8))
			throw love::Exception("StateMachine callback arguments exceed the Lua stack limit");
		for (int i = 0; i < extraCount; i++)
		{
			lua_pushvalue(L, extraStart + i);
			nargs++;
		}
	});
}

int stateMachineGc(lua_State *L)
{
	void *memory = lua_touserdata(L, 1);
	if (memory != nullptr && lua_rawlen(L, 1) == sizeof(SMUser))
	{
		SMUser *user = static_cast<SMUser *>(memory);
		if (user->magic == SM_MAGIC)
		{
			delete user->impl;
			user->impl = nullptr;
		}
	}
	return 0;
}

int w_new(lua_State *L)
{
	int argCount = lua_gettop(L);
	int resultCount = 0;

	luax_catchexcept(L, [&]() {
		if (argCount < 1 || !lua_istable(L, 1))
			throw love::Exception("StateMachine definition must be a table");

		lua_getfield(L, 1, "initial");
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("StateMachine initial must be a string");
		}
		size_t initialLen = 0;
		const char *initialText = lua_tolstring(L, -1, &initialLen);
		std::string initial(initialText, initialLen);
		lua_pop(L, 1);

		size_t historySize = 4;
		lua_getfield(L, 1, "historySize");
		if (!lua_isnil(L, -1))
		{
			if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1)
			{
				lua_pop(L, 1);
				throw love::Exception("StateMachine historySize must be a positive integer");
			}
			historySize = (size_t) lua_tointeger(L, -1);
		}
		lua_pop(L, 1);

		lua_getfield(L, 1, "states");
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("StateMachine states must be a non-empty table of named states");
		}
		int statesIdx = lua_gettop(L);

		size_t stateCount = 0;
		lua_pushnil(L);
		while (lua_next(L, statesIdx) != 0)
		{
			if (lua_type(L, -2) != LUA_TSTRING)
			{
				lua_pop(L, 2);
				throw love::Exception("StateMachine state names must be strings");
			}
			size_t nameLen = 0;
			const char *nameText = lua_tolstring(L, -2, &nameLen);
			std::string name(nameText, nameLen);
			if (!lua_istable(L, -1))
			{
				lua_pop(L, 2);
				throw love::Exception("StateMachine state '%s' must be a table", name.c_str());
			}
			int stateIdx = lua_gettop(L);
			validateStateHook(L, stateIdx, name.c_str(), "enter");
			validateStateHook(L, stateIdx, name.c_str(), "update");
			validateStateHook(L, stateIdx, name.c_str(), "exit");
			stateCount++;
			lua_pop(L, 1); // pop value; keep key for lua_next
		}
		if (stateCount == 0)
		{
			lua_pop(L, 1);
			throw love::Exception("StateMachine states must be a non-empty table of named states");
		}

		lua_getfield(L, statesIdx, initial.c_str());
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 2);
			throw love::Exception("StateMachine initial state '%s' does not exist", initial.c_str());
		}
		lua_pop(L, 1);

		auto impl = std::make_unique<StateMachineImpl>();
		impl->historySize = historySize;
		impl->current = initial;
		impl->states = std::make_unique<Reference>(L); // reference to states table on top, pops it

		SMUser *user = static_cast<SMUser *>(lua_newuserdatauv(L, sizeof(SMUser), 0));
		user->impl = nullptr;
		user->magic = SM_MAGIC;
		luaL_setmetatable(L, SM_MT);
		user->impl = impl.release();
		int selfIdx = lua_gettop(L);

		StateMachineImpl *raw = user->impl;
		{
			BusyGuard guard(raw);
			callStateHook(L, raw, selfIdx, raw->current, "enter", [&](lua_State *L, int &nargs) {
				int extra = argCount - 1;
				if (!lua_checkstack(L, extra + 8))
					throw love::Exception("StateMachine callback arguments exceed the Lua stack limit");
				for (int i = 2; i <= argCount; i++)
				{
					lua_pushvalue(L, i);
					nargs++;
				}
			});
		}
		resultCount = 1;
	});

	return resultCount;
}

int w_switch(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		StateMachineImpl *impl = checkStateMachine(L, 1);
		if (lua_type(L, 2) != LUA_TSTRING)
			throw love::Exception("StateMachine state name must be a string");
		size_t length = 0;
		const char *text = lua_tolstring(L, 2, &length);
		std::string next(text, length);
		int argCount = lua_gettop(L);
		doSwitch(L, impl, 1, next, 3, argCount - 2);
		lua_pushvalue(L, 1);
		resultCount = 1;
	});
	return resultCount;
}

int w_update(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		StateMachineImpl *impl = checkStateMachine(L, 1);
		if (lua_type(L, 2) != LUA_TNUMBER)
			throw love::Exception("StateMachine update dt must be a number");
		double dt = lua_tonumber(L, 2);
		if (!std::isfinite(dt))
			throw love::Exception("StateMachine update dt must be finite");
		if (impl->busy)
			throw love::Exception("StateMachine cannot update while entering or exiting a state");
		int argCount = lua_gettop(L);
		callStateHook(L, impl, 1, impl->current, "update", [&](lua_State *L, int &nargs) {
			int extra = argCount - 2;
			if (!lua_checkstack(L, extra + 9))
				throw love::Exception("StateMachine callback arguments exceed the Lua stack limit");
			lua_pushnumber(L, dt);
			nargs++;
			for (int i = 3; i <= argCount; i++)
			{
				lua_pushvalue(L, i);
				nargs++;
			}
		});
	});
	return 0;
}

int w_getCurrent(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		StateMachineImpl *impl = checkStateMachine(L, 1);
		lua_pushlstring(L, impl->current.data(), impl->current.size());
		resultCount = 1;
	});
	return resultCount;
}

int w_getHistory(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		StateMachineImpl *impl = checkStateMachine(L, 1);
		lua_createtable(L, (int) impl->history.size(), 0);
		int table = lua_gettop(L);
		for (size_t i = 0; i < impl->history.size(); i++)
		{
			const std::string &name = impl->history[i];
			lua_pushlstring(L, name.data(), name.size());
			lua_rawseti(L, table, (int) i + 1);
		}
		resultCount = 1;
	});
	return resultCount;
}

int w_getRecent(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		StateMachineImpl *impl = checkStateMachine(L, 1);
		lua_Integer distance = 0;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_isinteger(L, 2) || lua_tointeger(L, 2) < 0)
				throw love::Exception("StateMachine recent distance must be a nonnegative integer");
			distance = lua_tointeger(L, 2);
		}
		if ((uint64_t) distance >= impl->history.size())
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		const std::string &name = impl->history[(size_t) distance];
		lua_pushlstring(L, name.data(), name.size());
		resultCount = 1;
	});
	return resultCount;
}

const luaL_Reg methods[] = {
	{"switch", w_switch},
	{"update", w_update},
	{"getCurrent", w_getCurrent},
	{"getHistory", w_getHistory},
	{"getRecent", w_getRecent},
	{0, 0}
};

} // namespace

void openStateMachine(lua_State *L, int moduleIndex)
{
	moduleIndex = lua_absindex(L, moduleIndex);

	if (luaL_newmetatable(L, SM_MT))
	{
		lua_pushcfunction(L, stateMachineGc);
		lua_setfield(L, -2, "__gc");
		lua_newtable(L);
		luaL_setfuncs(L, methods, 0);
		lua_setfield(L, -2, "__index");
	}
	lua_pop(L, 1);

	lua_newtable(L);
	lua_pushcfunction(L, w_new);
	lua_setfield(L, -2, "new");
	lua_setfield(L, moduleIndex, "StateMachine");
}

} // lovex
} // love
