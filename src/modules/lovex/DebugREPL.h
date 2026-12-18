#pragma once

#include "Debug.h"

namespace love
{
namespace lovex
{

struct DebugReplState
{
	bool enabled = false;
	bool breakOnAssert = true;
	bool breakOnError = true;
	bool colorAlways = false;
	bool colorNever = false;
	int inputRef = LUA_NOREF;
	int outputRef = LUA_NOREF;
	std::string lastCommand;
	bool active = false;
	int suppressDepth = 0;

	// Stepping state. stepMode is "none", "step", "next", or "finish".
	std::string stepMode;
	int stepTargetDepth = 0;
	bool hookInstalled = false;
	bool hasSavedHook = false;
	lua_Hook previousHook = nullptr;
	int previousHookMask = 0;
	int previousHookCount = 0;
};

DebugReplState *ensureDebugReplState(lua_State *L);
DebugReplState *getDebugReplState();
bool debugReplCanBlock();
void debugReplBreak(lua_State *L, const std::string &reason, int callerLevel);
void debugReplEnter(lua_State *L, int initialLevel, const std::string &reason);
void debugReplUpdateHookForResume(lua_State *L, const std::string &mode, int targetDepth);

} // lovex
} // love
