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

#include "Debug.h"

#include "DebugREPL.h"
#include "DebugServer.h"

#include "common/Exception.h"

// STD
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr const char *SPAN_MT = "lovex.debug.Span";
constexpr uint32_t SPAN_MAGIC = 0x44424753u;

struct SpanUser
{
	uint64_t id = 0;
	uint32_t magic = SPAN_MAGIC;
};


SpanUser *checkSpan(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(SpanUser))
		throw love::Exception("bad argument #%d (lovex.debug.Span expected)", idx);
	SpanUser *user = static_cast<SpanUser *>(memory);
	if (user->magic != SPAN_MAGIC)
		throw love::Exception("invalid lovex.debug.Span");
	return user;
}

SpanUser *pushSpan(lua_State *L, uint64_t id)
{
	SpanUser *user = static_cast<SpanUser *>(lua_newuserdatauv(L, sizeof(SpanUser), 0));
	user->id = id;
	user->magic = SPAN_MAGIC;
	luaL_setmetatable(L, SPAN_MT);
	return user;
}

std::string numberText(double value)
{
	if (std::isnan(value))
		return "nan";
	if (std::isinf(value))
		return value < 0 ? "-inf" : "inf";
	if (std::floor(value) == value && value >= -9007199254740992.0 && value <= 9007199254740992.0)
	{
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%.0f", value);
		return buffer;
	}
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.17g", value);
	return buffer;
}

std::string luaValueString(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	switch (lua_type(L, idx))
	{
		case LUA_TSTRING:
		{
			size_t len = 0;
			const char *text = lua_tolstring(L, idx, &len);
			return std::string(text, len);
		}
		case LUA_TNUMBER:
			return numberText(lua_tonumber(L, idx));
		case LUA_TBOOLEAN:
			return lua_toboolean(L, idx) ? "true" : "false";
		case LUA_TNIL:
			return "nil";
		default:
			return luaL_typename(L, idx);
	}
}

bool hasField(lua_State *L, int table, const char *name)
{
	table = lua_absindex(L, table);
	lua_getfield(L, table, name);
	bool present = !lua_isnil(L, -1);
	lua_pop(L, 1);
	return present;
}

void checkKnownFields(lua_State *L, int table, const char *const *allowed, size_t count, const char *context)
{
	table = lua_absindex(L, table);
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("%s keys must be strings", context);
		}
		size_t len = 0;
		const char *text = lua_tolstring(L, -2, &len);
		std::string key(text, len);
		bool known = false;
		for (size_t i = 0; i < count; i++)
		{
			if (key == allowed[i])
			{
				known = true;
				break;
			}
		}
		if (!known)
		{
			lua_pop(L, 2);
			throw love::Exception("unknown %s field '%s'", context, key.c_str());
		}
		lua_pop(L, 1);
	}
}

std::string readStringField(lua_State *L, int table, const char *name, bool &present)
{
	table = lua_absindex(L, table);
	lua_getfield(L, table, name);
	present = !lua_isnil(L, -1);
	std::string result;
	if (present)
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be a string", name);
		}
		size_t len = 0;
		const char *text = lua_tolstring(L, -1, &len);
		result.assign(text, len);
	}
	lua_pop(L, 1);
	return result;
}

bool readBoolField(lua_State *L, int table, const char *name, bool defaultValue)
{
	table = lua_absindex(L, table);
	lua_getfield(L, table, name);
	bool result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TBOOLEAN)
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be a boolean", name);
		}
		result = lua_toboolean(L, -1) != 0;
	}
	lua_pop(L, 1);
	return result;
}

int readIntField(lua_State *L, int table, const char *name, int defaultValue, int minimum, const char *label)
{
	table = lua_absindex(L, table);
	lua_getfield(L, table, name);
	int result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (!lua_isinteger(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be a positive integer", label);
		}
		lua_Integer value = lua_tointeger(L, -1);
		if (value < minimum || value > INT32_MAX)
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be at least %d", label, minimum);
		}
		result = (int) value;
	}
	lua_pop(L, 1);
	return result;
}

double readNumberField(lua_State *L, int table, const char *name, double defaultValue, const char *label)
{
	table = lua_absindex(L, table);
	lua_getfield(L, table, name);
	double result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TNUMBER)
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be a finite number", label);
		}
		result = lua_tonumber(L, -1);
		if (!std::isfinite(result))
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be a finite number", label);
		}
	}
	lua_pop(L, 1);
	return result;
}

double checkFiniteNumber(lua_State *L, int idx, const char *label)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		throw love::Exception("%s must be a finite number", label);
	double value = lua_tonumber(L, idx);
	if (!std::isfinite(value))
		throw love::Exception("%s must be a finite number", label);
	return value;
}

int checkInteger(lua_State *L, int idx, const char *label, int minimum)
{
	if (!lua_isinteger(L, idx))
		throw love::Exception("%s must be an integer", label);
	lua_Integer value = lua_tointeger(L, idx);
	if (value < minimum || value > INT32_MAX)
		throw love::Exception("%s must be at least %d", label, minimum);
	return (int) value;
}

void invokeSink(lua_State *L, const std::string &line)
{
	DebugState &state = getDebugState(L);
	if (state.sinkRef != LUA_NOREF)
	{
		DebugReplState *repl = state.repl;
		if (repl)
			repl->suppressDepth++;
		int top = lua_gettop(L);
		lua_rawgeti(L, LUA_REGISTRYINDEX, state.sinkRef);
		if (lua_isfunction(L, -1))
		{
			lua_pushlstring(L, line.data(), line.size());
			if (lua_pcall(L, 1, 0, 0) != LUA_OK)
			{
				std::string err = debugLuaErrorString(L, -1);
				fprintf(stderr, "lovex.debug sink error: %s\n", err.c_str());
				fflush(stderr);
			}
		}
		lua_settop(L, top);
		if (repl)
			repl->suppressDepth--;
	}
	else
	{
		fprintf(stdout, "%s\n", line.c_str());
		fflush(stdout);
	}
}

std::string formatLogDataForLine(const DebugLogEntry &entry)
{
	if (!entry.hasData)
		return "";
	return prettyDebugValue(entry.data, 3, 64, 256, true, true);
}

void writeLogEntry(lua_State *L, DebugLogEntry entry)
{
	DebugState &state = getDebugState(L);
	if ((int) entry.level < (int) state.level || state.level == DebugLogLevel::Off)
		return;

	entry.id = state.nextLogId++;
	entry.time = state.time;
	entry.frame = state.frame;

	if (state.activeCapture && state.activeCapture->active && state.activeCapture->options.includeLogs && state.activeCapture->logs.size() < DEBUG_CAPTURE_LOG_LIMIT)
		state.activeCapture->logs.push_back(entry);

	state.logs.push_back(entry);
	while (state.logs.size() > DEBUG_LOG_RING_LIMIT)
		state.logs.pop_front();

	std::string line = std::string("[") + debugLogLevelName(entry.level) + "] " + entry.message;
	if (entry.hasStack && !entry.stack.empty())
	{
		line += "\n";
		line += entry.stack;
	}
	invokeSink(L, line);
}

DebugTraceEvent *findTraceInState(DebugState &state, uint64_t id)
{
	for (auto it = state.traces.rbegin(); it != state.traces.rend(); ++it)
	{
		if (it->id == id)
			return &*it;
	}
	return nullptr;
}

void validateTraceOptions(lua_State *L, int table, bool &hasCategory, std::string &category, bool &hasFields, DebugValue &fields)
{
	static const char *allowed[] = {"category", "fields"};
	table = lua_absindex(L, table);
	checkKnownFields(L, table, allowed, 2, "trace options");

	hasCategory = false;
	category.clear();
	lua_getfield(L, table, "category");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("trace category must be a string");
		}
		size_t len = 0;
		const char *text = lua_tolstring(L, -1, &len);
		category.assign(text, len);
		hasCategory = true;
	}
	lua_pop(L, 1);

	hasFields = false;
	lua_getfield(L, table, "fields");
	if (!lua_isnil(L, -1))
	{
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("trace fields must be a table");
		}
		fields = debugValueFromLua(L, -1);
		hasFields = true;
	}
	lua_pop(L, 1);
}

DebugTraceEvent &beginSpanInternal(lua_State *L, const std::string &name, bool hasCategory, const std::string &category, bool hasFields, const DebugValue &fields)
{
	if (name.empty())
		throw love::Exception("span name must be a non-empty string");
	DebugState &state = getDebugState(L);
	DebugTraceEvent event;
	event.id = state.nextTraceId++;
	event.isSpan = true;
	event.name = name;
	event.hasCategory = hasCategory;
	event.category = category;
	event.time = state.time;
	event.frame = state.frame;
	event.finished = false;
	event.hasDuration = false;
	event.hasFields = hasFields;
	event.fields = fields;
	event.steadyStart = debugSteadySeconds();
	state.traces.push_back(event);
	while (state.traces.size() > DEBUG_TRACE_RING_LIMIT)
		state.traces.pop_front();
	if (state.activeCapture && state.activeCapture->active && state.activeCapture->options.includeTraces && state.activeCapture->traces.size() < DEBUG_CAPTURE_TRACE_LIMIT)
		state.activeCapture->traces.push_back(event);
	return findTraceInState(state, event.id) ? *findTraceInState(state, event.id) : state.traces.back();
}

void finishSpanInternal(lua_State *L, uint64_t id, bool hasExtraFields, const DebugValue &extraFields, bool hasError, const std::string &error)
{
	DebugState &state = getDebugState(L);
	DebugTraceEvent *event = findTraceInState(state, id);
	if (event == nullptr)
		throw love::Exception("span is no longer tracked");
	if (event->finished)
		throw love::Exception("span is already finished");
	event->finished = true;
	event->duration = debugSteadySeconds() - event->steadyStart;
	event->hasDuration = true;
	if (hasError)
	{
		event->hasError = true;
		event->error = error;
	}
	if (hasExtraFields)
	{
		if (extraFields.kind == DebugKind::Object)
		{
			if (!event->hasFields || event->fields.kind != DebugKind::Object)
			{
				event->fields = DebugValue::makeObject();
				event->hasFields = true;
			}
			for (const auto &entry : extraFields.object)
				event->fields.setField(entry.first, entry.second);
		}
		else
		{
			event->fields = extraFields;
			event->hasFields = true;
		}
	}
	if (state.activeCapture && state.activeCapture->active)
	{
		for (auto &captured : state.activeCapture->traces)
		{
			if (captured.id == id)
			{
				captured = *event;
				break;
			}
		}
	}
}

std::string formatFrameLocation(lua_State *L, int level)
{
	lua_Debug ar;
	if (!lua_getstack(L, level, &ar))
		return "unknown";
	lua_getinfo(L, "Sl", &ar);
	return std::string(ar.short_src) + ":" + std::to_string(ar.currentline);
}

} // namespace

std::string debugLuaErrorString(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	if (lua_type(L, idx) == LUA_TSTRING)
	{
		size_t len = 0;
		const char *text = lua_tolstring(L, idx, &len);
		return std::string(text, len);
	}
	if (lua_type(L, idx) == LUA_TNUMBER)
		return numberText(lua_tonumber(L, idx));
	if (lua_isnil(L, idx))
		return "nil";
	return std::string("<") + luaL_typename(L, idx) + ">";
}

namespace
{
std::map<lua_State *, std::unique_ptr<DebugState>> debugStates;
thread_local DebugState *activeDebugState = nullptr;

lua_State *debugStateKey(lua_State *L)
{
	if (L == nullptr)
		return nullptr;
	lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_MAINTHREAD);
	lua_State *key = lua_tothread(L, -1);
	lua_pop(L, 1);
	return key != nullptr ? key : L;
}
}

DebugState &getDebugState(lua_State *L)
{
	if (L != nullptr)
	{
		lua_State *key = debugStateKey(L);
		auto it = debugStates.find(key);
		if (it == debugStates.end())
		{
			auto state = std::make_unique<DebugState>();
			state->L = key;
			it = debugStates.emplace(key, std::move(state)).first;
		}
		activeDebugState = it->second.get();
		return *it->second;
	}
	if (activeDebugState != nullptr)
		return *activeDebugState;
	static DebugState fallback;
	return fallback;
}

double debugSteadySeconds()
{
	using clock = std::chrono::steady_clock;
	static const clock::time_point start = clock::now();
	return std::chrono::duration<double>(clock::now() - start).count();
}

const char *debugLogLevelName(DebugLogLevel level)
{
	switch (level)
	{
		case DebugLogLevel::Trace: return "trace";
		case DebugLogLevel::Info: return "info";
		case DebugLogLevel::Warn: return "warn";
		case DebugLogLevel::Error: return "error";
		case DebugLogLevel::Off: return "off";
	}
	return "info";
}

bool parseDebugLogLevel(const std::string &name, DebugLogLevel &level)
{
	if (name == "trace") level = DebugLogLevel::Trace;
	else if (name == "info") level = DebugLogLevel::Info;
	else if (name == "warn") level = DebugLogLevel::Warn;
	else if (name == "error") level = DebugLogLevel::Error;
	else if (name == "off") level = DebugLogLevel::Off;
	else return false;
	return true;
}

std::string debugFormatLuaValueForLog(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	switch (lua_type(L, idx))
	{
		case LUA_TTABLE:
		{
			DebugValue value = debugValueFromLua(L, idx);
			return prettyDebugValue(value, 3, 64, 256, true, false);
		}
		case LUA_TFUNCTION:
		case LUA_TUSERDATA:
		case LUA_TTHREAD:
		{
			DebugValue value = debugValueFromLua(L, idx);
			return value.kind == DebugKind::String ? value.string : prettyDebugValue(value, 3, 64, 256, true, false);
		}
		default:
			return luaValueString(L, idx);
	}
}

std::string debugFormatLuaArgsForLog(lua_State *L, int firstIndex, int lastIndex, DebugValue *dataOut, bool &hasData)
{
	std::string message;
	hasData = false;
	int count = lastIndex >= firstIndex ? lastIndex - firstIndex + 1 : 0;
	if (count > 0)
	{
		if (dataOut != nullptr)
		{
			hasData = true;
			if (count == 1)
				*dataOut = debugValueFromLua(L, firstIndex);
			else
			{
				*dataOut = DebugValue::makeArray();
				for (int i = firstIndex; i <= lastIndex; i++)
					dataOut->array.push_back(debugValueFromLua(L, i));
			}
		}
		for (int i = firstIndex; i <= lastIndex; i++)
		{
			if (i > firstIndex)
				message += "\t";
			message += debugFormatLuaValueForLog(L, i);
		}
	}
	return message;
}

void debugLog(DebugLogLevel level, const std::string &message, const DebugValue *data, bool hasData, const std::string *stack, bool hasStack)
{
	DebugState &state = getDebugState(nullptr);
	if (state.L == nullptr)
		return;
	DebugLogEntry entry;
	entry.level = level;
	entry.message = message;
	entry.hasData = hasData && data != nullptr;
	if (entry.hasData)
		entry.data = *data;
	entry.hasStack = hasStack && stack != nullptr;
	if (entry.hasStack)
		entry.stack = *stack;
	writeLogEntry(state.L, std::move(entry));
}

void debugLogWithArgs(lua_State *L, DebugLogLevel level, int firstArg, int lastArg, const std::string *stack, bool hasStack)
{
	DebugState &state = getDebugState(L);
	DebugValue data;
	bool hasData = false;
	std::string message = debugFormatLuaArgsForLog(L, firstArg, lastArg, &data, hasData);
	if (state.L == nullptr)
		return;
	DebugLogEntry entry;
	entry.level = level;
	entry.message = std::move(message);
	entry.hasData = hasData;
	if (hasData)
		entry.data = data;
	entry.hasStack = hasStack && stack != nullptr;
	if (entry.hasStack)
		entry.stack = *stack;
	writeLogEntry(state.L, std::move(entry));
}

std::string debugTracebackString(lua_State *L, int level)
{
	luaL_traceback(L, L, nullptr, level);
	std::string result;
	if (lua_type(L, -1) == LUA_TSTRING)
	{
		size_t len = 0;
		const char *text = lua_tolstring(L, -1, &len);
		result.assign(text, len);
	}
	lua_pop(L, 1);
	return result;
}

DebugValue debugLogEntryToValue(const DebugLogEntry &entry)
{
	DebugValue result = DebugValue::makeObject();
	result.setField("id", DebugValue::makeNumber((double) entry.id));
	result.setField("time", DebugValue::makeNumber(entry.time));
	result.setField("frame", DebugValue::makeNumber((double) entry.frame));
	result.setField("level", DebugValue::makeString(debugLogLevelName(entry.level)));
	result.setField("message", DebugValue::makeString(entry.message));
	if (entry.hasData)
		result.setField("data", entry.data);
	if (entry.hasStack)
		result.setField("stack", DebugValue::makeString(entry.stack));
	return result;
}

void pushDebugLogEntry(lua_State *L, const DebugLogEntry &entry)
{
	int top = lua_gettop(L);
	(void) top;
	lua_createtable(L, 0, 7);
	lua_pushinteger(L, (lua_Integer) entry.id);
	lua_setfield(L, -2, "id");
	lua_pushnumber(L, entry.time);
	lua_setfield(L, -2, "time");
	lua_pushinteger(L, (lua_Integer) entry.frame);
	lua_setfield(L, -2, "frame");
	lua_pushstring(L, debugLogLevelName(entry.level));
	lua_setfield(L, -2, "level");
	lua_pushlstring(L, entry.message.data(), entry.message.size());
	lua_setfield(L, -2, "message");
	if (entry.hasData)
	{
		pushDebugValue(L, entry.data);
		lua_setfield(L, -2, "data");
	}
	if (entry.hasStack)
	{
		lua_pushlstring(L, entry.stack.data(), entry.stack.size());
		lua_setfield(L, -2, "stack");
	}
}

DebugValue debugTraceEventToValue(const DebugTraceEvent &entry)
{
	DebugValue result = DebugValue::makeObject();
	result.setField("id", DebugValue::makeNumber((double) entry.id));
	result.setField("kind", DebugValue::makeString(entry.isSpan ? "span" : "event"));
	result.setField("name", DebugValue::makeString(entry.name));
	if (entry.hasCategory)
		result.setField("category", DebugValue::makeString(entry.category));
	result.setField("time", DebugValue::makeNumber(entry.time));
	result.setField("frame", DebugValue::makeNumber((double) entry.frame));
	result.setField("finished", DebugValue::makeBoolean(entry.finished));
	if (entry.hasDuration)
		result.setField("duration", DebugValue::makeNumber(entry.duration));
	if (entry.hasFields)
		result.setField("fields", entry.fields);
	if (entry.hasError)
		result.setField("error", DebugValue::makeString(entry.error));
	return result;
}

void pushDebugTraceEvent(lua_State *L, const DebugTraceEvent &entry)
{
	lua_createtable(L, 0, 8);
	lua_pushinteger(L, (lua_Integer) entry.id);
	lua_setfield(L, -2, "id");
	lua_pushstring(L, entry.isSpan ? "span" : "event");
	lua_setfield(L, -2, "kind");
	lua_pushlstring(L, entry.name.data(), entry.name.size());
	lua_setfield(L, -2, "name");
	if (entry.hasCategory)
	{
		lua_pushlstring(L, entry.category.data(), entry.category.size());
		lua_setfield(L, -2, "category");
	}
	lua_pushnumber(L, entry.time);
	lua_setfield(L, -2, "time");
	lua_pushinteger(L, (lua_Integer) entry.frame);
	lua_setfield(L, -2, "frame");
	lua_pushboolean(L, entry.finished ? 1 : 0);
	lua_setfield(L, -2, "finished");
	if (entry.hasDuration)
	{
		lua_pushnumber(L, entry.duration);
		lua_setfield(L, -2, "duration");
	}
	if (entry.hasFields)
	{
		pushDebugValue(L, entry.fields);
		lua_setfield(L, -2, "fields");
	}
	if (entry.hasError)
	{
		lua_pushlstring(L, entry.error.data(), entry.error.size());
		lua_setfield(L, -2, "error");
	}
}

DebugTraceEvent &addDebugTraceEvent(const DebugTraceEvent &source)
{
	DebugState &state = getDebugState(nullptr);
	DebugTraceEvent event = source;
	if (event.id == 0)
		event.id = state.nextTraceId++;
	state.traces.push_back(event);
	while (state.traces.size() > DEBUG_TRACE_RING_LIMIT)
		state.traces.pop_front();
	if (state.activeCapture && state.activeCapture->active && state.activeCapture->options.includeTraces && state.activeCapture->traces.size() < DEBUG_CAPTURE_TRACE_LIMIT)
		state.activeCapture->traces.push_back(event);
	return state.traces.back();
}

DebugTraceEvent *findDebugTraceEvent(uint64_t id)
{
	DebugState &state = getDebugState(nullptr);
	return findTraceInState(state, id);
}

void finishDebugTraceEvent(uint64_t id, const DebugValue *extraFields, bool hasExtraFields, const std::string *error, bool hasError)
{
	DebugState &state = getDebugState(nullptr);
	DebugTraceEvent *event = findTraceInState(state, id);
	if (event == nullptr)
		return;
	event->finished = true;
	event->duration = debugSteadySeconds() - event->steadyStart;
	event->hasDuration = true;
	if (hasError && error != nullptr)
	{
		event->hasError = true;
		event->error = *error;
	}
	if (hasExtraFields && extraFields != nullptr && extraFields->kind == DebugKind::Object)
	{
		if (!event->hasFields || event->fields.kind != DebugKind::Object)
		{
			event->fields = DebugValue::makeObject();
			event->hasFields = true;
		}
		for (const auto &entry : extraFields->object)
			event->fields.setField(entry.first, entry.second);
	}
	if (state.activeCapture && state.activeCapture->active)
	{
		for (auto &captured : state.activeCapture->traces)
		{
			if (captured.id == id)
			{
				captured = *event;
				break;
			}
		}
	}
}

const DebugProvider *findDebugProvider(const DebugState &state, const std::string &name)
{
	for (const auto &provider : state.providers)
	{
		if (provider.name == name)
			return &provider;
	}
	return nullptr;
}

const DebugQuestion *findDebugQuestion(const DebugState &state, const std::string &name)
{
	for (const auto &question : state.questions)
	{
		if (question.name == name)
			return &question;
	}
	return nullptr;
}

void removeDebugProviderReferences(DebugState &state)
{
	if (state.L == nullptr)
		return;
	for (auto &provider : state.providers)
		luaL_unref(state.L, LUA_REGISTRYINDEX, provider.ref);
	state.providers.clear();
}

void removeDebugQuestionReferences(DebugState &state)
{
	if (state.L == nullptr)
		return;
	for (auto &question : state.questions)
		luaL_unref(state.L, LUA_REGISTRYINDEX, question.ref);
	state.questions.clear();
}

DebugValue sampleDebugProviders(lua_State *L, const std::vector<std::string> &providers, const DebugSerializeOptions &options, DebugValue *errorsOut, bool &hasErrors, int *sampledCount)
{
	DebugState &state = getDebugState(L);
	DebugValue values = DebugValue::makeObject();
	DebugValue errors = DebugValue::makeObject();
	hasErrors = false;
	int count = 0;

	for (const std::string &name : providers)
	{
		const DebugProvider *provider = findDebugProvider(state, name);
		if (provider == nullptr)
		{
			errors.setField(name, DebugValue::makeString("unknown debug provider '" + name + "'"));
			hasErrors = true;
			continue;
		}
		int oldTop = lua_gettop(L);
		lua_rawgeti(L, LUA_REGISTRYINDEX, provider->ref);
		if (!lua_isfunction(L, -1))
		{
			lua_settop(L, oldTop);
			errors.setField(name, DebugValue::makeString("provider callback is not a function"));
			hasErrors = true;
			continue;
		}
		int status = lua_pcall(L, 0, 1, 0);
		if (status != LUA_OK)
		{
			std::string message = debugLuaErrorString(L, -1);
			lua_settop(L, oldTop);
			errors.setField(name, DebugValue::makeString(message));
			hasErrors = true;
			continue;
		}
		DebugValue value = debugValueFromLua(L, -1, options);
		lua_settop(L, oldTop);
		values.setField(name, std::move(value));
		count++;
	}
	if (errorsOut != nullptr)
		*errorsOut = errors;
	if (sampledCount != nullptr)
		*sampledCount = count;
	return values;
}

DebugValue askDebugQuestionValue(lua_State *L, const std::string &name, const DebugValue *args, bool hasArgs)
{
	DebugState &state = getDebugState(L);
	const DebugQuestion *question = findDebugQuestion(state, name);
	if (question == nullptr)
		throw love::Exception("unknown debug question '%s'", name.c_str());

	int oldTop = lua_gettop(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, question->ref);
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, oldTop);
		throw love::Exception("debug question '%s' callback is not a function", name.c_str());
	}
	if (hasArgs && args != nullptr)
		pushDebugValue(L, *args);
	else
		lua_pushnil(L);
	int status = lua_pcall(L, 1, 1, 0);
	if (status != LUA_OK)
	{
		std::string message = debugLuaErrorString(L, -1);
		lua_settop(L, oldTop);
		throw love::Exception("question '%s' failed: %s", name.c_str(), message.c_str());
	}
	DebugValue result = debugValueFromLua(L, -1);
	lua_settop(L, oldTop);
	return result;
}

int RawImplementQuestion(lua_State *L, DebugState &state, const DebugQuestion &question)
{
	int top = lua_gettop(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, question.ref);
	if (!lua_isfunction(L, -1))
	{
		lua_settop(L, top);
		throw love::Exception("debug question '%s' callback is not a function", question.name.c_str());
	}
	int nargs = top >= 2 ? 1 : 0;
	if (nargs == 1)
		lua_pushvalue(L, 2);
	int status = lua_pcall(L, nargs, LUA_MULTRET, 0);
	if (status != LUA_OK)
	{
		std::string message = debugLuaErrorString(L, -1);
		lua_settop(L, top);
		throw love::Exception("question '%s' failed: %s", question.name.c_str(), message.c_str());
	}
	int results = lua_gettop(L) - top;
	return results;
}

namespace
{

int w_pretty(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		int depth = 3;
		int maxItems = 64;
		int maxString = 256;
		bool sorted = true;
		bool compact = false;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("pretty options must be a table");
			static const char *allowed[] = {"depth", "maxItems", "maxString", "sorted", "compact"};
			checkKnownFields(L, 2, allowed, 5, "pretty options");
			lua_getfield(L, 2, "depth");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 0 || lua_tointeger(L, -1) > 512)
				{
					lua_pop(L, 1);
					throw love::Exception("pretty depth must be an integer between 0 and 512");
				}
				depth = (int) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 2, "maxItems");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 || lua_tointeger(L, -1) > 100000)
				{
					lua_pop(L, 1);
					throw love::Exception("pretty maxItems must be a positive integer");
				}
				maxItems = (int) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 2, "maxString");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 || lua_tointeger(L, -1) > 10000000)
				{
					lua_pop(L, 1);
					throw love::Exception("pretty maxString must be a positive integer");
				}
				maxString = (int) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);
			sorted = readBoolField(L, 2, "sorted", true);
			compact = readBoolField(L, 2, "compact", false);
		}

		DebugSerializeOptions options;
		options.depth = std::min(64, depth + 2);
		options.maxItems = std::max(256, maxItems);
		options.maxString = std::max(1024, maxString);
		DebugValue value = debugValueFromLua(L, 1, options);
		std::string text = prettyDebugValue(value, depth, maxItems, maxString, sorted, compact);
		lua_pushlstring(L, text.data(), text.size());
		resultCount = 1;
	});
	return resultCount;
}

int w_pp(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		// Reuse pretty formatting by calling the same logic via a temporary stack.
		int top = lua_gettop(L);
		DebugValue value = debugValueFromLua(L, 1);
		std::string text = prettyDebugValue(value, 3, 64, 256, true, false);
		(void) top;
		debugLog(DebugLogLevel::Info, text);
	});
	return 0;
}

int w_log(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("log level must be a string");
		std::string name = lua_tostring(L, 1);
		DebugLogLevel level;
		if (!parseDebugLogLevel(name, level))
			throw love::Exception("unknown log level '%s'", name.c_str());
		if (level == DebugLogLevel::Off)
			return;
		debugLogWithArgs(L, level, 2, lua_gettop(L));
	});
	return 0;
}

int w_trace(lua_State *L)
{
	luax_catchexcept(L, [&]() { debugLogWithArgs(L, DebugLogLevel::Trace, 1, lua_gettop(L)); });
	return 0;
}

int w_info(lua_State *L)
{
	luax_catchexcept(L, [&]() { debugLogWithArgs(L, DebugLogLevel::Info, 1, lua_gettop(L)); });
	return 0;
}

int w_warn(lua_State *L)
{
	luax_catchexcept(L, [&]() { debugLogWithArgs(L, DebugLogLevel::Warn, 1, lua_gettop(L)); });
	return 0;
}

int w_error(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		int top = lua_gettop(L);
		DebugValue data;
		bool hasData = false;
		std::string message;
		if (top == 0)
			message = "error";
		else
			message = debugFormatLuaArgsForLog(L, 1, top, &data, hasData);
		std::string trace = debugTracebackString(L, 1);
		DebugLogEntry entry;
		entry.level = DebugLogLevel::Error;
		entry.message = message;
		entry.hasData = hasData;
		entry.data = data;
		entry.hasStack = true;
		entry.stack = trace;
		writeLogEntry(L, std::move(entry));
		DebugState &state = getDebugState(L);
		if (state.repl && state.repl->enabled && state.repl->breakOnError)
			debugReplBreak(L, "error", 1);
		throw love::Exception("%s", message.c_str());
	});
	return 0;
}

int w_assert(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (lua_toboolean(L, 1))
		{
			resultCount = lua_gettop(L);
			return;
		}
		int top = lua_gettop(L);
		std::string message = "assertion failed!";
		DebugValue data;
		bool hasData = false;
		if (top >= 2)
		{
			message = debugFormatLuaValueForLog(L, 2);
			if (top == 2)
			{
				data = debugValueFromLua(L, 2);
				hasData = true;
			}
			else
			{
				data = DebugValue::makeArray();
				hasData = true;
				for (int i = 2; i <= top; i++)
					data.array.push_back(debugValueFromLua(L, i));
			}
		}
		std::string trace = debugTracebackString(L, 1);
		DebugLogEntry entry;
		entry.level = DebugLogLevel::Error;
		entry.message = message;
		entry.hasData = hasData;
		entry.data = data;
		entry.hasStack = true;
		entry.stack = trace;
		writeLogEntry(L, std::move(entry));
		DebugState &state = getDebugState(L);
		if (state.repl && state.repl->enabled && state.repl->breakOnAssert)
			debugReplBreak(L, "assert", 1);
		throw love::Exception("%s", message.c_str());
	});
	return resultCount;
}

int w_call(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (lua_gettop(L) < 1 || !lua_isfunction(L, 1))
			throw love::Exception("call expects a function");
		int base = lua_gettop(L);
		int nargs = base - 1;
		lua_pushvalue(L, 1);
		for (int i = 2; i <= base; i++)
			lua_pushvalue(L, i);
		int status = lua_pcall(L, nargs, LUA_MULTRET, 0);
		if (status == LUA_OK)
		{
			int results = lua_gettop(L) - base;
			lua_pushboolean(L, 1);
			lua_insert(L, base + 1);
			resultCount = results + 1;
			return;
		}
		std::string message = debugLuaErrorString(L, -1);
		lua_pop(L, 1);
		std::string trace = debugTracebackString(L, 1);
		DebugLogEntry entry;
		entry.level = DebugLogLevel::Error;
		entry.message = message;
		entry.hasStack = true;
		entry.stack = trace;
		writeLogEntry(L, std::move(entry));
		DebugState &state = getDebugState(L);
		if (state.repl && state.repl->enabled && state.repl->breakOnError)
			debugReplBreak(L, "error", 1);
		lua_pushboolean(L, 0);
		lua_pushlstring(L, message.data(), message.size());
		resultCount = 2;
	});
	return resultCount;
}

int w_update(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		double dt = 0.0;
		if (!lua_isnoneornil(L, 1))
			dt = checkFiniteNumber(L, 1, "update dt");
		if (dt < 0.0)
			throw love::Exception("update dt must be at least 0");
		DebugState &state = getDebugState(L);
		state.time += dt;
		state.lastDt = dt;
		state.frame += 1;
		if (state.activeCapture && state.activeCapture->active && state.activeCapture->options.autoSample)
		{
			auto &capture = *state.activeCapture;
			if (capture.samples.size() < (size_t) capture.options.maxSamples && capture.options.sampleEvery > 0)
			{
				uint64_t delta = state.frame - capture.frameStart;
				if (delta > 0 && delta % (uint64_t) capture.options.sampleEvery == 0)
				{
					try
					{
						addDebugCaptureSample(L, capture, nullptr, nullptr);
					}
					catch (const std::exception &e)
					{
						debugLog(DebugLogLevel::Warn, std::string("auto sample failed: ") + e.what());
					}
				}
			}
		}
		std::vector<std::shared_ptr<DebugServer>> servers = state.servers;
		for (const auto &server : servers)
		{
			if (server != nullptr)
				server->update();
		}
	});
	return 0;
}

int w_setLevel(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("log level must be a string");
		std::string name = lua_tostring(L, 1);
		DebugLogLevel level;
		if (!parseDebugLogLevel(name, level))
			throw love::Exception("unknown log level '%s'", name.c_str());
		getDebugState(L).level = level;
	});
	return 0;
}

int w_getLevel(lua_State *L)
{
	lua_pushstring(L, debugLogLevelName(getDebugState(L).level));
	return 1;
}

int w_setSink(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		DebugState &state = getDebugState(L);
		if (!lua_isnoneornil(L, 1) && !lua_isfunction(L, 1))
			throw love::Exception("sink must be a function or nil");
		if (state.sinkRef != LUA_NOREF)
		{
			luaL_unref(L, LUA_REGISTRYINDEX, state.sinkRef);
			state.sinkRef = LUA_NOREF;
		}
		if (lua_isfunction(L, 1))
		{
			lua_pushvalue(L, 1);
			state.sinkRef = luaL_ref(L, LUA_REGISTRYINDEX);
		}
	});
	return 0;
}

int w_traceback(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		int level = 1;
		if (!lua_isnoneornil(L, 1))
			level = checkInteger(L, 1, "traceback level", 0);
		std::string text = debugTracebackString(L, level);
		lua_pushlstring(L, text.data(), text.size());
		resultCount = 1;
	});
	return resultCount;
}

int w_provide(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("provide name must be a non-empty string");
		size_t nameLen = 0;
		const char *nameText = lua_tolstring(L, 1, &nameLen);
		if (nameLen == 0)
			throw love::Exception("provide name must be a non-empty string");
		std::string name(nameText, nameLen);
		if (!lua_isfunction(L, 2))
			throw love::Exception("provide function must be a function");
		std::string description;
		std::string group;
		if (!lua_isnoneornil(L, 3))
		{
			if (!lua_istable(L, 3))
				throw love::Exception("provide options must be a table");
			static const char *allowed[] = {"description", "group"};
			checkKnownFields(L, 3, allowed, 2, "provide options");
			bool present = false;
			description = readStringField(L, 3, "description", present);
			group = readStringField(L, 3, "group", present);
		}
		DebugState &state = getDebugState(L);
		if (findDebugProvider(state, name) != nullptr)
			throw love::Exception("debug provider '%s' already exists", name.c_str());
		lua_pushvalue(L, 2);
		int ref = luaL_ref(L, LUA_REGISTRYINDEX);
		DebugProvider provider;
		provider.name = name;
		provider.description = description;
		provider.group = group;
		provider.ref = ref;
		state.providers.push_back(std::move(provider));
	});
	return 0;
}

int w_unprovide(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("unprovide name must be a string");
		std::string name = lua_tostring(L, 1);
		DebugState &state = getDebugState(L);
		for (auto it = state.providers.begin(); it != state.providers.end(); ++it)
		{
			if (it->name == name)
			{
				luaL_unref(L, LUA_REGISTRYINDEX, it->ref);
				state.providers.erase(it);
				return;
			}
		}
		throw love::Exception("unknown debug provider '%s'", name.c_str());
	});
	return 0;
}

int w_question(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("question name must be a non-empty string");
		size_t nameLen = 0;
		const char *nameText = lua_tolstring(L, 1, &nameLen);
		if (nameLen == 0)
			throw love::Exception("question name must be a non-empty string");
		std::string name(nameText, nameLen);
		if (!lua_isfunction(L, 2))
			throw love::Exception("question function must be a function");
		std::string description;
		std::string argsDoc;
		if (!lua_isnoneornil(L, 3))
		{
			if (!lua_istable(L, 3))
				throw love::Exception("question options must be a table");
			static const char *allowed[] = {"description", "args"};
			checkKnownFields(L, 3, allowed, 2, "question options");
			bool present = false;
			description = readStringField(L, 3, "description", present);
			argsDoc = readStringField(L, 3, "args", present);
		}
		DebugState &state = getDebugState(L);
		if (findDebugQuestion(state, name) != nullptr)
			throw love::Exception("debug question '%s' already exists", name.c_str());
		lua_pushvalue(L, 2);
		int ref = luaL_ref(L, LUA_REGISTRYINDEX);
		DebugQuestion question;
		question.name = name;
		question.description = description;
		question.argsDoc = argsDoc;
		question.ref = ref;
		state.questions.push_back(std::move(question));
	});
	return 0;
}

int w_unquestion(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("unquestion name must be a string");
		std::string name = lua_tostring(L, 1);
		DebugState &state = getDebugState(L);
		for (auto it = state.questions.begin(); it != state.questions.end(); ++it)
		{
			if (it->name == name)
			{
				luaL_unref(L, LUA_REGISTRYINDEX, it->ref);
				state.questions.erase(it);
				return;
			}
		}
		throw love::Exception("unknown debug question '%s'", name.c_str());
	});
	return 0;
}

int w_ask(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("ask name must be a string");
		std::string name = lua_tostring(L, 1);
		DebugState &state = getDebugState(L);
		const DebugQuestion *question = findDebugQuestion(state, name);
		if (question == nullptr)
			throw love::Exception("unknown debug question '%s'", name.c_str());
		resultCount = RawImplementQuestion(L, state, *question);
	});
	return resultCount;
}

int w_beginSpan(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("span name must be a non-empty string");
		size_t len = 0;
		const char *text = lua_tolstring(L, 1, &len);
		std::string name(text, len);
		if (name.empty())
			throw love::Exception("span name must be a non-empty string");
		bool hasCategory = false;
		std::string category;
		bool hasFields = false;
		DebugValue fields;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("beginSpan options must be a table");
			validateTraceOptions(L, 2, hasCategory, category, hasFields, fields);
		}
		DebugTraceEvent &event = beginSpanInternal(L, name, hasCategory, category, hasFields, fields);
		pushSpan(L, event.id);
		resultCount = 1;
	});
	return resultCount;
}

int w_Span_finish(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		SpanUser *user = checkSpan(L, 1);
		bool hasFields = false;
		DebugValue fields;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("span finish fields must be a table");
			fields = debugValueFromLua(L, 2);
			hasFields = true;
		}
		DebugState &state = getDebugState(L);
		DebugTraceEvent *event = findTraceInState(state, user->id);
		if (event == nullptr)
			throw love::Exception("span is no longer tracked");
		if (event->finished)
			throw love::Exception("span is already finished");
		finishSpanInternal(L, user->id, hasFields, fields, false, "");
	});
	lua_pushvalue(L, 1);
	return 1;
}

int w_Span_getElapsed(lua_State *L)
{
	double value = 0.0;
	luax_catchexcept(L, [&]() {
		SpanUser *user = checkSpan(L, 1);
		DebugState &state = getDebugState(L);
		DebugTraceEvent *event = findTraceInState(state, user->id);
		if (event == nullptr)
			throw love::Exception("span is no longer tracked");
		value = event->finished ? event->duration : debugSteadySeconds() - event->steadyStart;
	});
	lua_pushnumber(L, value);
	return 1;
}

int w_Span_isFinished(lua_State *L)
{
	bool finished = false;
	luax_catchexcept(L, [&]() {
		SpanUser *user = checkSpan(L, 1);
		DebugState &state = getDebugState(L);
		DebugTraceEvent *event = findTraceInState(state, user->id);
		if (event == nullptr)
			throw love::Exception("span is no longer tracked");
		finished = event->finished;
	});
	lua_pushboolean(L, finished ? 1 : 0);
	return 1;
}

int w_span(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("span name must be a non-empty string");
		size_t len = 0;
		const char *text = lua_tolstring(L, 1, &len);
		std::string name(text, len);
		if (name.empty())
			throw love::Exception("span name must be a non-empty string");

		int fnIndex = 2;
		bool hasCategory = false;
		std::string category;
		bool hasFields = false;
		DebugValue fields;
		if (!lua_isfunction(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("span options must be a table or a function must follow the name");
			validateTraceOptions(L, 2, hasCategory, category, hasFields, fields);
			fnIndex = 3;
		}
		if (!lua_isfunction(L, fnIndex))
			throw love::Exception("span function expected");

		DebugTraceEvent &event = beginSpanInternal(L, name, hasCategory, category, hasFields, fields);
		uint64_t id = event.id;
		int base = lua_gettop(L);
		int nargs = base - fnIndex;
		lua_pushvalue(L, fnIndex);
		for (int i = fnIndex + 1; i <= base; i++)
			lua_pushvalue(L, i);
		int status = lua_pcall(L, nargs, LUA_MULTRET, 0);
		if (status != LUA_OK)
		{
			std::string message = debugLuaErrorString(L, -1);
			lua_pop(L, 1);
			finishSpanInternal(L, id, false, DebugValue(), true, message);
			throw love::Exception("%s", message.c_str());
		}
		int results = lua_gettop(L) - base;
		finishSpanInternal(L, id, false, DebugValue(), false, "");
		resultCount = results;
	});
	return resultCount;
}

int w_event(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		if (lua_type(L, 1) != LUA_TSTRING)
			throw love::Exception("event name must be a non-empty string");
		size_t len = 0;
		const char *text = lua_tolstring(L, 1, &len);
		std::string name(text, len);
		if (name.empty())
			throw love::Exception("event name must be a non-empty string");
		bool hasCategory = false;
		std::string category;
		bool hasFields = false;
		DebugValue fields;
		if (!lua_isnoneornil(L, 2))
		{
			if (!lua_istable(L, 2))
				throw love::Exception("event options must be a table");
			validateTraceOptions(L, 2, hasCategory, category, hasFields, fields);
		}
		DebugState &state = getDebugState(L);
		DebugTraceEvent event;
		event.id = state.nextTraceId++;
		event.isSpan = false;
		event.name = name;
		event.hasCategory = hasCategory;
		event.category = category;
		event.time = state.time;
		event.frame = state.frame;
		event.finished = true;
		event.hasFields = hasFields;
		event.fields = fields;
		addDebugTraceEvent(event);
	});
	return 0;
}

int w_getFrame(lua_State *L)
{
	lua_pushinteger(L, (lua_Integer) getDebugState(L).frame);
	return 1;
}

int w_getTime(lua_State *L)
{
	lua_pushnumber(L, getDebugState(L).time);
	return 1;
}

int w_breakpoint(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		std::string label;
		if (!lua_isnoneornil(L, 1))
		{
			if (lua_type(L, 1) != LUA_TSTRING)
				throw love::Exception("breakpoint label must be a string");
			label = lua_tostring(L, 1);
		}
		if (!lua_isnoneornil(L, 2))
		{
			if (lua_type(L, 2) != LUA_TBOOLEAN)
				throw love::Exception("breakpoint condition must be a boolean");
			if (!lua_toboolean(L, 2))
				return;
		}

		lua_Debug ar;
		std::string source = "?";
		int line = -1;
		if (lua_getstack(L, 1, &ar))
		{
			lua_getinfo(L, "Sl", &ar);
			source = ar.short_src;
			line = ar.currentline;
		}

		std::string name = label.empty() ? "breakpoint" : label;
		DebugState &state = getDebugState(L);
		DebugTraceEvent event;
		event.id = state.nextTraceId++;
		event.isSpan = false;
		event.name = "breakpoint";
		event.hasCategory = true;
		event.category = "debug";
		event.time = state.time;
		event.frame = state.frame;
		event.finished = true;
		event.hasFields = true;
		event.fields = DebugValue::makeObject();
		event.fields.setField("label", label.empty() ? DebugValue::makeNull() : DebugValue::makeString(label));
		event.fields.setField("source", DebugValue::makeString(source));
		event.fields.setField("line", DebugValue::makeNumber((double) line));
		addDebugTraceEvent(event);

		std::string message = "breakpoint";
		if (!label.empty())
			message += " '" + label + "'";
		message += " at " + source + ":" + std::to_string(line);
		debugLog(DebugLogLevel::Info, message);
		debugReplBreak(L, name, 1);
	});
	return 0;
}

void initDebugLua(lua_State *L, int moduleIndex)
{
	moduleIndex = lua_absindex(L, moduleIndex);

	if (luaL_newmetatable(L, SPAN_MT))
	{
		lua_newtable(L);
		lua_pushcfunction(L, w_Span_finish);
		lua_setfield(L, -2, "finish");
		lua_pushcfunction(L, w_Span_getElapsed);
		lua_setfield(L, -2, "getElapsed");
		lua_pushcfunction(L, w_Span_isFinished);
		lua_setfield(L, -2, "isFinished");
		lua_setfield(L, -2, "__index");
	}
	lua_pop(L, 1);

	const luaL_Reg functions[] = {
		{"pretty", w_pretty},
		{"pp", w_pp},
		{"log", w_log},
		{"trace", w_trace},
		{"info", w_info},
		{"warn", w_warn},
		{"error", w_error},
		{"assert", w_assert},
		{"call", w_call},
		{"update", w_update},
		{"setLevel", w_setLevel},
		{"getLevel", w_getLevel},
		{"setSink", w_setSink},
		{"traceback", w_traceback},
		{"provide", w_provide},
		{"unprovide", w_unprovide},
		{"question", w_question},
		{"unquestion", w_unquestion},
		{"ask", w_ask},
		{"beginSpan", w_beginSpan},
		{"span", w_span},
		{"event", w_event},
		{"getFrame", w_getFrame},
		{"getTime", w_getTime},
		{"breakpoint", w_breakpoint},
		{nullptr, nullptr}
	};
	luaL_setfuncs(L, functions, 0);
}

} // namespace

extern "C" int luaopen_lovex_debug(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	initDebugLua(L, moduleIndex);
	registerDebugCaptureLua(L, moduleIndex);
	registerDebugReplLua(L, moduleIndex);
	registerDebugServerLua(L, moduleIndex);
	registerDebugUILua(L, moduleIndex);

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "debug");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
