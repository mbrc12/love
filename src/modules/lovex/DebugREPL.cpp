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

#include "DebugREPL.h"

#include "common/Exception.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <unistd.h>
#endif

namespace love
{
namespace lovex
{

namespace
{

struct Binding
{
	std::string name;
	bool isLocal = true;
	int index = 0;
	DebugValue original;
};

int countFramesFromLevel(lua_State *L, int level)
{
	int count = 0;
	lua_Debug ar;
	while (lua_getstack(L, level + count, &ar))
		count++;
	return count;
}

void emitLine(lua_State *L, const std::string &line)
{
	DebugState &state = getDebugState(L);
	DebugReplState *repl = state.repl;
	if (repl && repl->outputRef != LUA_NOREF)
	{
		int top = lua_gettop(L);
		if (repl)
			repl->suppressDepth++;
		lua_rawgeti(L, LUA_REGISTRYINDEX, repl->outputRef);
		if (lua_isfunction(L, -1))
		{
			lua_pushlstring(L, line.data(), line.size());
			if (lua_pcall(L, 1, 0, 0) != LUA_OK)
			{
				std::string err = debugLuaErrorString(L, -1);
				fprintf(stdout, "lovex.debug output error: %s\n", err.c_str());
				fflush(stdout);
			}
		}
		lua_settop(L, top);
		if (repl)
			repl->suppressDepth--;
	}
	else
	{
		fputs(line.c_str(), stdout);
		fputc('\n', stdout);
		fflush(stdout);
	}
}

bool readLine(lua_State *L, const std::string &prompt, std::string &line)
{
	DebugReplState *repl = getDebugReplState();
	if (repl && repl->inputRef != LUA_NOREF)
	{
		int top = lua_gettop(L);
		repl->suppressDepth++;
		lua_rawgeti(L, LUA_REGISTRYINDEX, repl->inputRef);
		if (!lua_isfunction(L, -1))
		{
			lua_settop(L, top);
			repl->suppressDepth--;
			throw love::Exception("REPL input callback is not a function");
		}
		lua_pushlstring(L, prompt.data(), prompt.size());
		int status = lua_pcall(L, 1, 1, 0);
		if (status != LUA_OK)
		{
			std::string err = debugLuaErrorString(L, -1);
			lua_settop(L, top);
			repl->suppressDepth--;
			emitLine(L, "Error: " + err);
			line.clear();
			return false;
		}
		if (lua_isnil(L, -1))
		{
			lua_settop(L, top);
			repl->suppressDepth--;
			return false;
		}
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			std::string err = debugLuaErrorString(L, -1);
			lua_settop(L, top);
			repl->suppressDepth--;
			emitLine(L, "Error: REPL input callback must return a string or nil");
			line.clear();
			return false;
		}
		size_t len = 0;
		const char *text = lua_tolstring(L, -1, &len);
		line.assign(text, len);
		lua_settop(L, top);
		repl->suppressDepth--;
		return true;
	}

	fputs(prompt.c_str(), stdout);
	fflush(stdout);
	if (!std::getline(std::cin, line))
		return false;
	return true;
}

std::string trim(const std::string &text)
{
	size_t start = 0;
	while (start < text.size() && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r' || text[start] == '\n'))
		start++;
	size_t end = text.size();
	while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n'))
		end--;
	return text.substr(start, end - start);
}

void describeFrame(lua_State *L, int level)
{
	lua_Debug ar;
	if (!lua_getstack(L, level, &ar))
	{
		emitLine(L, "Invalid stack frame.");
		return;
	}
	lua_getinfo(L, "Sln", &ar);
	std::string name;
	if (ar.name != nullptr)
	{
		name = std::string("'") + ar.name + "'";
		if (ar.namewhat != nullptr && ar.namewhat[0] != '\0')
			name = std::string(ar.namewhat) + " " + name;
	}
	else
		name = "chunk";
	emitLine(L, "Inspecting frame: " + std::string(ar.short_src) + ":" + std::to_string(ar.currentline) + " in " + name);
}

void printWhere(lua_State *L, int level, int contextLines)
{
	lua_Debug ar;
	if (!lua_getstack(L, level, &ar))
	{
		emitLine(L, "Invalid stack frame.");
		return;
	}
	lua_getinfo(L, "Sl", &ar);
	std::vector<std::string> lines;
	std::string source = ar.source != nullptr ? ar.source : "";
	if (!source.empty() && source[0] == '@')
	{
		std::ifstream file(source.substr(1));
		std::string line;
		while (std::getline(file, line))
			lines.push_back(line);
	}
	else if (!source.empty() && source[0] != '=')
	{
		std::istringstream stream(source);
		std::string line;
		while (std::getline(stream, line))
			lines.push_back(line);
	}

	if (ar.currentline < 1 || (size_t) ar.currentline > lines.size())
	{
		emitLine(L, "Source not available for " + std::string(ar.short_src));
		return;
	}
	int first = std::max(1, ar.currentline - contextLines);
	int last = std::min((int) lines.size(), ar.currentline + contextLines);
	for (int i = first; i <= last; i++)
	{
		char prefix[32];
		snprintf(prefix, sizeof(prefix), "%4d%s", i, i == ar.currentline ? " => " : "    ");
		emitLine(L, std::string(prefix) + lines[(size_t) i - 1]);
	}
}

void printTrace(lua_State *L, int inspectLevel)
{
	emitLine(L, "Inspecting frame " + std::to_string(inspectLevel));
	for (int i = 0;; i++)
	{
		lua_Debug ar;
		if (!lua_getstack(L, i, &ar))
			break;
		lua_getinfo(L, "Sln", &ar);
		if (std::string(ar.what) == "C" && i == 0)
			continue;
		std::string location = std::string(ar.short_src) + ":" + std::to_string(ar.currentline);
		std::string name = ar.name != nullptr ? std::string(ar.name) : "chunk";
		char prefix[48];
		snprintf(prefix, sizeof(prefix), "%4d%s", i, i == inspectLevel ? " => " : "    ");
		emitLine(L, std::string(prefix) + location + " in " + name);
	}
}

void collectBindings(lua_State *L, int level, int envIdx, int &globalsIdx, std::map<std::string, Binding> &bindings)
{
	lua_Debug ar;
	if (!lua_getstack(L, level, &ar))
		return;
	lua_getinfo(L, "f", &ar);
	int funcIdx = lua_gettop(L);
	if (!lua_isfunction(L, funcIdx))
	{
		lua_pop(L, 1);
		return;
	}

	globalsIdx = -1;
	for (int n = 1;; n++)
	{
		const char *name = lua_getupvalue(L, funcIdx, n);
		if (name == nullptr)
			break;
		int valueIdx = lua_gettop(L);
		if (strcmp(name, "_ENV") == 0)
		{
			lua_pushvalue(L, valueIdx);
			globalsIdx = lua_gettop(L);
		}
		else
		{
			Binding binding;
			binding.name = name;
			binding.isLocal = false;
			binding.index = n;
			binding.original = debugValueFromLua(L, valueIdx);
			if (bindings.find(name) == bindings.end())
			{
				bindings[binding.name] = binding;
				lua_pushstring(L, name);
				lua_pushvalue(L, valueIdx);
				lua_rawset(L, envIdx);
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1); // function

	// Locals override upvalues of the same name.
	for (int i = 1;; i++)
	{
		const char *name = lua_getlocal(L, &ar, i);
		if (name == nullptr)
			break;
		int valueIdx = lua_gettop(L);
		if (name[0] != '(')
		{
			Binding binding;
			binding.name = name;
			binding.isLocal = true;
			binding.index = i;
			binding.original = debugValueFromLua(L, valueIdx);
			bindings[binding.name] = binding;
			lua_pushstring(L, name);
			lua_pushvalue(L, valueIdx);
			lua_rawset(L, envIdx);
		}
		lua_pop(L, 1);
	}

	if (globalsIdx < 0)
	{
		lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
		globalsIdx = lua_gettop(L);
	}
}

void setEnvMetatable(lua_State *L, int envIdx, int globalsIdx)
{
	lua_newtable(L);
	lua_pushvalue(L, globalsIdx);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, envIdx);
}

bool evalChunk(lua_State *L, int level, const std::string &code, bool expression, std::string &resultText, std::string &errorText)
{
	int baseTop = lua_gettop(L);
	lua_Debug ar;
	if (!lua_getstack(L, level, &ar))
	{
		errorText = "invalid stack frame";
		return false;
	}

	lua_newtable(L);
	int envIdx = lua_gettop(L);
	int globalsIdx = -1;
	std::map<std::string, Binding> bindings;
	collectBindings(L, level, envIdx, globalsIdx, bindings);
	setEnvMetatable(L, envIdx, globalsIdx);

	std::string chunk = expression ? ("return (" + code + ")") : code;
	int status = luaL_loadbuffer(L, chunk.data(), chunk.size(), "lovex.debug REPL");
	if (status != LUA_OK)
	{
		errorText = debugLuaErrorString(L, -1);
		lua_settop(L, baseTop);
		return false;
	}
	int chunkIdx = lua_gettop(L);
	lua_pushvalue(L, envIdx);
	lua_setupvalue(L, chunkIdx, 1);
	int resultStart = lua_gettop(L);
	status = lua_pcall(L, 0, LUA_MULTRET, 0);
	if (status != LUA_OK)
	{
		errorText = debugLuaErrorString(L, -1);
		lua_settop(L, baseTop);
		return false;
	}

	int resultCount = lua_gettop(L) - resultStart + 1;
	if (expression)
	{
		std::string out;
		for (int i = resultStart; i <= lua_gettop(L); i++)
		{
			if (i > resultStart)
				out += ", ";
			DebugValue value = debugValueFromLua(L, i);
			out += prettyDebugValue(value, 3, 64, 256, true, false);
		}
		if (out.empty())
			out = "<no result>";
		resultText = out;
	}
	(void) resultCount;

	// Propagate local/upvalue assignments made through the environment.
	lua_Debug frame;
	if (lua_getstack(L, level, &frame))
	{
		for (const auto &entry : bindings)
		{
			const Binding &binding = entry.second;
			lua_pushstring(L, binding.name.data());
			lua_rawget(L, envIdx);
			int valueIdx = lua_gettop(L);
			if (lua_isnil(L, valueIdx) && binding.original.kind == DebugKind::Null)
			{
				lua_pop(L, 1);
				continue;
			}
			DebugValue current = debugValueFromLua(L, valueIdx);
			bool changed = !debugValuesEqual(current, binding.original);
			if (changed)
			{
				if (binding.isLocal)
				{
					lua_pushvalue(L, valueIdx);
					lua_setlocal(L, &frame, binding.index);
				}
				else
				{
					lua_Debug writeFrame;
					if (lua_getstack(L, level, &writeFrame))
					{
						lua_getinfo(L, "f", &writeFrame);
						int funcIdx = lua_gettop(L);
						lua_pushvalue(L, valueIdx);
						lua_setupvalue(L, funcIdx, binding.index);
						lua_pop(L, 1);
					}
				}
			}
			lua_pop(L, 1);
		}

		// New raw keys in the environment are global assignments.
		lua_pushnil(L);
		while (lua_next(L, envIdx) != 0)
		{
			if (lua_type(L, -2) == LUA_TSTRING && bindings.find(lua_tostring(L, -2)) == bindings.end())
			{
				size_t len = 0;
				const char *key = lua_tolstring(L, -2, &len);
				lua_pushlstring(L, key, len);
				lua_pushvalue(L, -2);
				lua_rawset(L, globalsIdx);
			}
			lua_pop(L, 1);
		}
	}

	lua_settop(L, baseTop);
	return true;
}

void printLocals(lua_State *L, int level)
{
	int baseTop = lua_gettop(L);
	lua_Debug ar;
	if (!lua_getstack(L, level, &ar))
	{
		emitLine(L, "Invalid stack frame.");
		return;
	}
	std::map<std::string, DebugValue> values;

	lua_getinfo(L, "f", &ar);
	int funcIdx = lua_gettop(L);
	if (lua_isfunction(L, funcIdx))
	{
		for (int n = 1;; n++)
		{
			const char *name = lua_getupvalue(L, funcIdx, n);
			if (name == nullptr)
				break;
			std::string key = name;
			if (key != "_ENV" && key.find('(') == std::string::npos)
				values[key] = debugValueFromLua(L, -1);
			lua_pop(L, 1);
		}
	}
	lua_settop(L, baseTop);

	for (int i = 1;; i++)
	{
		const char *name = lua_getlocal(L, &ar, i);
		if (name == nullptr)
			break;
		std::string key = name;
		if (key.find('(') == std::string::npos)
			values[key] = debugValueFromLua(L, -1);
		lua_pop(L, 1);
	}
	for (const auto &entry : values)
		emitLine(L, "  " + entry.first + " = " + prettyDebugValue(entry.second, 3, 64, 256, true, false));
	lua_settop(L, baseTop);
}

void printHelp(lua_State *L)
{
	emitLine(L, "  <return>  re-run last command");
	emitLine(L, "  c(ontinue)  continue execution");
	emitLine(L, "  s(tep)  step forward by one line (into functions)");
	emitLine(L, "  n(ext)  step forward by one line (skipping over functions)");
	emitLine(L, "  f(inish)  step forward until exiting the current function");
	emitLine(L, "  u(p)  move up the stack by one frame");
	emitLine(L, "  d(own)  move down the stack by one frame");
	emitLine(L, "  i(nspect) [index]  move to a specific stack frame");
	emitLine(L, "  w(here) [line count]  print source code around the current line");
	emitLine(L, "  e(val) [statement]  execute the statement");
	emitLine(L, "  p(rint) [expression]  execute the expression and print the result");
	emitLine(L, "  t(race)  print the stack trace");
	emitLine(L, "  l(ocals)  print the function arguments, locals and upvalues");
	emitLine(L, "  h(elp)  print this message");
	emitLine(L, "  q(uit)  halt execution");
}

int findLuaFrameUp(lua_State *L, int startLevel)
{
	lua_Debug ar;
	for (int level = startLevel + 1; lua_getstack(L, level, &ar); level++)
	{
		lua_getinfo(L, "Sl", &ar);
		if (ar.what != nullptr && strcmp(ar.what, "C") != 0 && ar.currentline >= 0)
			return level;
	}
	return -1;
}

int findLuaFrameDown(lua_State *L, int startLevel, int minLevel)
{
	lua_Debug ar;
	for (int level = startLevel - 1; level >= minLevel; level--)
	{
		if (!lua_getstack(L, level, &ar))
			break;
		lua_getinfo(L, "Sl", &ar);
		if (ar.what != nullptr && strcmp(ar.what, "C") != 0 && ar.currentline >= 0)
			return level;
	}
	return -1;
}

void replHook(lua_State *L, lua_Debug *ar);
void restoreReplHook(lua_State *L)
{
	DebugReplState *repl = getDebugReplState();
	lua_sethook(L, repl && repl->hasSavedHook ? repl->previousHook : nullptr,
		repl && repl->hasSavedHook ? repl->previousHookMask : 0,
		repl && repl->hasSavedHook ? repl->previousHookCount : 0);
	if (repl)
	{
		repl->hookInstalled = false;
		repl->hasSavedHook = false;
		repl->previousHook = nullptr;
		repl->previousHookMask = 0;
		repl->previousHookCount = 0;
	}
}
void installReplHook(lua_State *L)
{
	DebugReplState *repl = getDebugReplState();
	if (repl != nullptr && !repl->hasSavedHook)
	{
		lua_Hook existing = lua_gethook(L);
		if (existing != replHook)
		{
			repl->previousHook = existing;
			repl->previousHookMask = lua_gethookmask(L);
			repl->previousHookCount = lua_gethookcount(L);
			repl->hasSavedHook = true;
		}
	}
	lua_sethook(L, replHook, LUA_MASKLINE, 0);
	if (repl)
		repl->hookInstalled = true;
}
void requestQuitFromLua(lua_State *L)
{
	int base = lua_gettop(L);
	if (!lua_checkstack(L, 6))
		return;
	lua_getglobal(L, "love");
	if (lua_istable(L, -1))
	{
		lua_getfield(L, -1, "event");
		if (lua_istable(L, -1))
		{
			lua_getfield(L, -1, "quit");
			if (lua_isfunction(L, -1))
				lua_pcall(L, 0, 0, 0);
			else
				lua_pop(L, 1);
		}
		else
			lua_pop(L, 1);
	}
	lua_settop(L, base);
}

void commandLoop(lua_State *L, int baseLevel, int inspectLevel, const std::string &reason)
{
	DebugReplState *repl = getDebugReplState();
	DebugState &state = getDebugState(L);

	{
		lua_Debug ar;
		if (lua_getstack(L, inspectLevel, &ar))
		{
			lua_getinfo(L, "Sl", &ar);
			emitLine(L, "stopped: " + reason + " at " + ar.short_src + ":" + std::to_string(ar.currentline));
		}
		else
			emitLine(L, "stopped: " + reason);
	}

	std::string nextStepMode = "none";
	int current = inspectLevel;
	std::string previousCommand;
	bool resume = false;

	while (!resume)
	{
		std::string input;
		if (!readLine(L, "lovex.debug> ", input))
		{
			fflush(stdout);
			requestQuitFromLua(L);
			nextStepMode = "none";
			resume = true;
			continue;
		}
		std::string line = trim(input);
		if (line.empty())
			line = previousCommand;
		else
			previousCommand = line;
		if (line.empty())
			continue;

		std::string command;
		std::string rest;
		size_t space = line.find_first_of(" \t");
		if (space == std::string::npos)
			command = line;
		else
		{
			command = line.substr(0, space);
			rest = trim(line.substr(space + 1));
		}

		if (command == "c" || command == "continue")
		{
			nextStepMode = "none";
			resume = true;
		}
		else if (command == "q" || command == "quit")
		{
			fflush(stdout);
			requestQuitFromLua(L);
			nextStepMode = "none";
			resume = true;
		}
		else if (command == "s" || command == "step")
		{
			repl->stepTargetDepth = countFramesFromLevel(L, current);
			nextStepMode = "step";
			resume = true;
		}
		else if (command == "n" || command == "next")
		{
			repl->stepTargetDepth = countFramesFromLevel(L, current);
			nextStepMode = "next";
			resume = true;
		}
		else if (command == "f" || command == "finish")
		{
			repl->stepTargetDepth = countFramesFromLevel(L, current);
			nextStepMode = "finish";
			resume = true;
		}
		else if (command == "u" || command == "up")
		{
			int next = findLuaFrameUp(L, current);
			if (next < 0)
				emitLine(L, "Already at the top of the stack.");
			else
			{
				current = next;
				describeFrame(L, current);
			}
		}
		else if (command == "d" || command == "down")
		{
			int next = findLuaFrameDown(L, current, baseLevel);
			if (next < 0)
				emitLine(L, "Already at the bottom of the stack.");
			else
			{
				current = next;
				describeFrame(L, current);
			}
		}
		else if (command == "i" || command == "inspect")
		{
			if (rest.empty())
				describeFrame(L, current);
			else
			{
				try
				{
					size_t used = 0;
					int offset = std::stoi(rest, &used);
					if (used != rest.size() || offset < 0)
						throw std::invalid_argument("offset");
					lua_Debug ar;
					int target = baseLevel + offset;
					if (lua_getstack(L, target, &ar))
					{
						current = target;
						describeFrame(L, current);
					}
					else
						emitLine(L, "ERROR: Invalid stack frame index.");
				}
				catch (...)
				{
					emitLine(L, "ERROR: Invalid stack frame index.");
				}
			}
		}
		else if (command == "w" || command == "where")
		{
			int context = 5;
			if (!rest.empty())
			{
				try
				{
					size_t used = 0;
					context = std::stoi(rest, &used);
					if (used != rest.size() || context < 0 || context > 1000)
						throw std::invalid_argument("context");
				}
				catch (...)
				{
					emitLine(L, "Error: where expects a non-negative line count");
					continue;
				}
			}
			printWhere(L, current, context);
		}
		else if (command == "t" || command == "trace")
			printTrace(L, current);
		else if (command == "l" || command == "locals")
			printLocals(L, current);
		else if (command == "p" || command == "print")
		{
			if (rest.empty())
			{
				emitLine(L, "Error: print expects an expression");
				continue;
			}
			std::string result;
			std::string error;
			if (!evalChunk(L, current, rest, true, result, error))
				emitLine(L, "Error: " + error);
			else
				emitLine(L, rest + " => " + result);
		}
		else if (command == "e" || command == "eval")
		{
			if (rest.empty())
			{
				emitLine(L, "Error: eval expects a statement");
				continue;
			}
			std::string result;
			std::string error;
			if (!evalChunk(L, current, rest, false, result, error))
				emitLine(L, "Error: " + error);
		}
		else if (command == "h" || command == "help")
			printHelp(L);
		else
			emitLine(L, "Error: unknown command '" + command + "' (try h)");
	}

	repl->stepMode = nextStepMode;
	if (nextStepMode != "none")
		installReplHook(L);
	else
		restoreReplHook(L);
	(void) state;
}

void replHook(lua_State *L, lua_Debug *ar)
{
	DebugState &state = getDebugState(L);
	DebugReplState *repl = state.repl;
	if (repl == nullptr || !repl->enabled || !repl->hookInstalled || repl->suppressDepth > 0)
		return;
	if (ar->event != LUA_HOOKLINE)
		return;
	lua_getinfo(L, "Sl", ar);
	if (ar->currentline < 0)
		return;

	bool shouldPause = false;
	std::string reason = repl->stepMode;
	if (repl->stepMode == "step")
		shouldPause = true;
	else
	{
		int depth = countFramesFromLevel(L, 0);
		if (repl->stepMode == "next")
			shouldPause = depth <= repl->stepTargetDepth;
		else if (repl->stepMode == "finish")
			shouldPause = depth < repl->stepTargetDepth;
	}

	if (!shouldPause)
		return;

	repl->hookInstalled = false;
	repl->stepMode = "none";
	lua_sethook(L, nullptr, 0, 0);
	repl->active = true;
	repl->suppressDepth++;
	commandLoop(L, 0, 0, reason);
	repl->suppressDepth--;
	repl->active = false;
}

int w_REPL_enable(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		DebugReplState *repl = ensureDebugReplState(L);
		bool enable = true;
		bool breakOnAssert = true;
		bool breakOnError = true;
		int inputRef = LUA_NOREF;
		int outputRef = LUA_NOREF;
		std::string color = "auto";
		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_istable(L, 1))
				throw love::Exception("REPL.enable settings must be a table");
			static const char *allowed[] = {"input", "output", "color", "breakOnAssert", "breakOnError"};
			int table = 1;
			lua_pushnil(L);
			while (lua_next(L, table) != 0)
			{
				if (lua_type(L, -2) != LUA_TSTRING)
				{
					lua_pop(L, 2);
					throw love::Exception("REPL.enable settings keys must be strings");
				}
				std::string key = lua_tostring(L, -2);
				bool known = false;
				for (const char *name : allowed)
					if (key == name) known = true;
				if (!known)
				{
					lua_pop(L, 2);
					throw love::Exception("unknown REPL.enable field '%s'", key.c_str());
				}
				lua_pop(L, 1);
			}
			lua_getfield(L, 1, "input");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isfunction(L, -1))
				{
					lua_pop(L, 1);
					throw love::Exception("REPL.enable input must be a function");
				}
				lua_pushvalue(L, -1);
				inputRef = luaL_ref(L, LUA_REGISTRYINDEX);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "output");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isfunction(L, -1))
				{
					lua_pop(L, 1);
					if (inputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, inputRef);
					throw love::Exception("REPL.enable output must be a function");
				}
				lua_pushvalue(L, -1);
				outputRef = luaL_ref(L, LUA_REGISTRYINDEX);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "color");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					if (inputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, inputRef);
					if (outputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, outputRef);
					throw love::Exception("REPL.enable color must be 'auto', 'always' or 'never'");
				}
				color = lua_tostring(L, -1);
			}
			lua_pop(L, 1);
			if (color != "auto" && color != "always" && color != "never")
			{
				if (inputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, inputRef);
				if (outputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, outputRef);
				throw love::Exception("REPL.enable color must be 'auto', 'always' or 'never'");
			}
			lua_getfield(L, 1, "breakOnAssert");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TBOOLEAN)
				{
					lua_pop(L, 1);
					if (inputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, inputRef);
					if (outputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, outputRef);
					throw love::Exception("REPL.enable breakOnAssert must be a boolean");
				}
				breakOnAssert = lua_toboolean(L, -1) != 0;
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "breakOnError");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TBOOLEAN)
				{
					lua_pop(L, 1);
					if (inputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, inputRef);
					if (outputRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, outputRef);
					throw love::Exception("REPL.enable breakOnError must be a boolean");
				}
				breakOnError = lua_toboolean(L, -1) != 0;
			}
			lua_pop(L, 1);
		}

		if (repl->inputRef != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, repl->inputRef);
		if (repl->outputRef != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, repl->outputRef);
		repl->inputRef = inputRef;
		repl->outputRef = outputRef;
		repl->breakOnAssert = breakOnAssert;
		repl->breakOnError = breakOnError;
		repl->colorAlways = color == "always";
		repl->colorNever = color == "never";
		repl->enabled = enable;
		resultCount = 0;
	});
	return resultCount;
}

int w_REPL_disable(lua_State *L)
{
	DebugReplState *repl = getDebugReplState();
	if (repl)
	{
		repl->enabled = false;
		if (!repl->active && repl->hookInstalled)
		{
			restoreReplHook(L);
			repl->stepMode = "none";
		}
	}
	return 0;
}

int w_REPL_isEnabled(lua_State *L)
{
	DebugReplState *repl = getDebugReplState();
	lua_pushboolean(L, repl && repl->enabled ? 1 : 0);
	return 1;
}

int w_REPL_enter(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		int level = 1;
		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_isinteger(L, 1) || lua_tointeger(L, 1) < 1 || lua_tointeger(L, 1) > INT32_MAX)
				throw love::Exception("REPL.enter level must be a positive integer");
			level = (int) lua_tointeger(L, 1);
		}
		DebugReplState *repl = getDebugReplState();
		if (repl == nullptr || !repl->enabled)
			return;
		if (repl->active || repl->suppressDepth > 0)
			return;
		debugReplEnter(L, level, "manual");
	});
	return 0;
}

int w_setBreakOnAssert(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TBOOLEAN)
			throw love::Exception("setBreakOnAssert expects a boolean");
		DebugReplState *repl = ensureDebugReplState(L);
		repl->breakOnAssert = lua_toboolean(L, 1) != 0;
	});
	return 0;
}

int w_setBreakOnError(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TBOOLEAN)
			throw love::Exception("setBreakOnError expects a boolean");
		DebugReplState *repl = ensureDebugReplState(L);
		repl->breakOnError = lua_toboolean(L, 1) != 0;
	});
	return 0;
}

} // namespace

DebugReplState *ensureDebugReplState(lua_State *L)
{
	DebugState &state = getDebugState(L);
	if (state.repl == nullptr)
		state.repl = new DebugReplState();
	return state.repl;
}

DebugReplState *getDebugReplState()
{
	DebugState &state = getDebugState(nullptr);
	return state.repl;
}

bool debugReplCanBlock()
{
	DebugReplState *repl = getDebugReplState();
	if (repl == nullptr)
		return false;
	if (repl->inputRef != LUA_NOREF)
		return true;
#if defined(__EMSCRIPTEN__) || defined(_WIN32)
	return false;
#else
	return isatty(STDIN_FILENO) != 0;
#endif
}

void debugReplBreak(lua_State *L, const std::string &reason, int callerLevel)
{
	DebugState &state = getDebugState(L);
	DebugReplState *repl = state.repl;
	if (repl == nullptr || !repl->enabled || repl->active || repl->suppressDepth > 0)
		return;
	if (!debugReplCanBlock())
		return;
	debugReplEnter(L, callerLevel, reason);
}

void debugReplEnter(lua_State *L, int initialLevel, const std::string &reason)
{
	DebugState &state = getDebugState(L);
	DebugReplState *repl = state.repl;
	if (repl == nullptr || !repl->enabled || repl->active)
		return;
	if (repl->suppressDepth > 0)
		return;

	int baseLevel = initialLevel;
	lua_Debug ar;
	while (lua_getstack(L, baseLevel, &ar))
	{
		lua_getinfo(L, "Sl", &ar);
		if (ar.what != nullptr && strcmp(ar.what, "C") != 0 && ar.currentline >= 0)
			break;
		baseLevel++;
	}
	if (!lua_getstack(L, baseLevel, &ar))
		return;

	repl->active = true;
	repl->suppressDepth++;
	repl->stepMode = "none";
	repl->hookInstalled = false;
	lua_sethook(L, nullptr, 0, 0);
	commandLoop(L, baseLevel, baseLevel, reason);
	repl->suppressDepth--;
	repl->active = false;
}

// Kept for future frontends; the hook is defined inside commandLoop and this
// declaration keeps the symbol shape obvious.
void debugReplUpdateHookForResume(lua_State *L, const std::string &mode, int targetDepth)
{
	DebugReplState *repl = getDebugReplState();
	if (repl == nullptr)
		return;
	repl->stepMode = mode;
	repl->stepTargetDepth = targetDepth;
	if (mode != "none")
		installReplHook(L);
	else
		lua_sethook(L, nullptr, 0, 0);
}

void registerDebugReplLua(lua_State *L, int moduleIndex)
{
	moduleIndex = lua_absindex(L, moduleIndex);
	lua_newtable(L);
	int replIdx = lua_gettop(L);
	lua_pushcfunction(L, w_REPL_enable);
	lua_setfield(L, replIdx, "enable");
	lua_pushcfunction(L, w_REPL_disable);
	lua_setfield(L, replIdx, "disable");
	lua_pushcfunction(L, w_REPL_isEnabled);
	lua_setfield(L, replIdx, "isEnabled");
	lua_pushcfunction(L, w_REPL_enter);
	lua_setfield(L, replIdx, "enter");
	lua_setfield(L, moduleIndex, "REPL");

	lua_pushcfunction(L, w_setBreakOnAssert);
	lua_setfield(L, moduleIndex, "setBreakOnAssert");
	lua_pushcfunction(L, w_setBreakOnError);
	lua_setfield(L, moduleIndex, "setBreakOnError");
}

} // lovex
} // love
