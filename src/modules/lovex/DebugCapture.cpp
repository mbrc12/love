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

#include "common/Exception.h"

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

constexpr const char *CAPTURE_MT = "lovex.debug.Capture";
constexpr uint32_t CAPTURE_MAGIC = 0x44424743u;

struct CaptureUser
{
	uint32_t magic = CAPTURE_MAGIC;
	std::shared_ptr<DebugCapture> capture;
};

CaptureUser *toCaptureUser(lua_State *L, int idx)
{
	void *memory = lua_touserdata(L, idx);
	if (memory == nullptr || lua_rawlen(L, idx) != sizeof(CaptureUser))
		throw love::Exception("bad argument #%d (lovex.debug.Capture expected)", idx);
	CaptureUser *user = static_cast<CaptureUser *>(memory);
	if (user->magic != CAPTURE_MAGIC)
		throw love::Exception("invalid lovex.debug.Capture");
	return user;
}

std::shared_ptr<DebugCapture> &checkCapture(lua_State *L, int idx)
{
	CaptureUser *user = toCaptureUser(L, idx);
	if (!user->capture)
		throw love::Exception("invalid lovex.debug.Capture");
	return user->capture;
}

int captureGc(lua_State *L)
{
	CaptureUser *user = static_cast<CaptureUser *>(lua_touserdata(L, 1));
	if (user && user->magic == CAPTURE_MAGIC)
		user->~CaptureUser();
	return 0;
}

std::shared_ptr<DebugCapture> pushCaptureRaw(lua_State *L, std::shared_ptr<DebugCapture> capture)
{
	void *memory = lua_newuserdatauv(L, sizeof(CaptureUser), 0);
	CaptureUser *user = new (memory) CaptureUser();
	user->capture = std::move(capture);
	luaL_setmetatable(L, CAPTURE_MT);
	return user->capture;
}

void checkKnownOptions(lua_State *L, int table, const char *context)
{
	static const char *allowed[] = {"name", "providers", "autoSample", "sampleEvery", "maxSamples", "includeLogs", "includeTraces"};
	table = lua_absindex(L, table);
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("%s keys must be strings", context);
		}
		const char *key = lua_tostring(L, -2);
		bool known = false;
		for (const char *entry : allowed)
		{
			if (strcmp(key, entry) == 0)
			{
				known = true;
				break;
			}
		}
		if (!known)
		{
			lua_pop(L, 2);
			throw love::Exception("unknown %s field '%s'", context, key);
		}
		lua_pop(L, 1);
	}
}

bool optionBool(lua_State *L, int table, const char *name, bool defaultValue)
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

int optionInt(lua_State *L, int table, const char *name, int defaultValue, int minimum)
{
	table = lua_absindex(L, table);
	lua_getfield(L, table, name);
	int result = defaultValue;
	if (!lua_isnil(L, -1))
	{
		if (!lua_isinteger(L, -1))
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be an integer", name);
		}
		lua_Integer value = lua_tointeger(L, -1);
		if (value < minimum || value > INT32_MAX)
		{
			lua_pop(L, 1);
			throw love::Exception("%s must be at least %d", name, minimum);
		}
		result = (int) value;
	}
	lua_pop(L, 1);
	return result;
}

void parseCaptureOptions(lua_State *L, int optionsIndex, DebugCaptureOptions &options, const char *context)
{
	DebugState &state = getDebugState(L);
	options = DebugCaptureOptions();
	if (lua_isnoneornil(L, optionsIndex))
	{
		for (const auto &provider : state.providers)
			options.providers.push_back(provider.name);
		return;
	}
	if (!lua_istable(L, optionsIndex))
		throw love::Exception("%s options must be a table", context);
	checkKnownOptions(L, optionsIndex, context);

	lua_getfield(L, optionsIndex, "name");
	if (!lua_isnil(L, -1))
	{
		if (lua_type(L, -1) != LUA_TSTRING)
		{
			lua_pop(L, 1);
			throw love::Exception("capture name must be a non-empty string");
		}
		size_t len = 0;
		const char *text = lua_tolstring(L, -1, &len);
		options.name.assign(text, len);
		if (options.name.empty())
		{
			lua_pop(L, 1);
			throw love::Exception("capture name must be a non-empty string");
		}
		options.hasName = true;
	}
	lua_pop(L, 1);

	lua_getfield(L, optionsIndex, "providers");
	if (lua_isnil(L, -1))
	{
		for (const auto &provider : state.providers)
			options.providers.push_back(provider.name);
	}
	else if (lua_type(L, -1) == LUA_TSTRING && strcmp(lua_tostring(L, -1), "all") == 0)
	{
		for (const auto &provider : state.providers)
			options.providers.push_back(provider.name);
	}
	else if (lua_istable(L, -1))
	{
		int providersIdx = lua_absindex(L, -1);
		size_t length = lua_rawlen(L, providersIdx);
		options.allProviders = false;
		for (size_t i = 1; i <= length; i++)
		{
			lua_rawgeti(L, providersIdx, (lua_Integer) i);
			if (lua_type(L, -1) != LUA_TSTRING)
			{
				lua_pop(L, 2);
				throw love::Exception("capture providers must be an array of strings");
			}
			std::string name = lua_tostring(L, -1);
			lua_pop(L, 1);
			if (findDebugProvider(state, name) == nullptr)
			{
				lua_pop(L, 1);
				throw love::Exception("unknown debug provider '%s'", name.c_str());
			}
			options.providers.push_back(name);
		}
	}
	else
	{
		lua_pop(L, 1);
		throw love::Exception("capture providers must be an array of strings or 'all'");
	}
	lua_pop(L, 1);

	options.autoSample = optionBool(L, optionsIndex, "autoSample", false);
	options.sampleEvery = optionInt(L, optionsIndex, "sampleEvery", 1, 1);
	options.maxSamples = optionInt(L, optionsIndex, "maxSamples", 256, 1);
	options.includeLogs = optionBool(L, optionsIndex, "includeLogs", true);
	options.includeTraces = optionBool(L, optionsIndex, "includeTraces", true);
}

} // namespace

DebugValue DebugCapture::getSummary() const
{
	DebugValue result = DebugValue::makeObject();
	result.setField("id", DebugValue::makeNumber((double) id));
	result.setField("name", DebugValue::makeString(name));
	if (hasReason)
		result.setField("reason", DebugValue::makeString(reason));
	result.setField("startedAt", DebugValue::makeNumber(startedAt));
	if (hasEnded)
	{
		result.setField("endedAt", DebugValue::makeNumber(endedAt));
		result.setField("duration", DebugValue::makeNumber(duration));
	}
	result.setField("frameStart", DebugValue::makeNumber((double) frameStart));
	if (hasEnded)
		result.setField("frameEnd", DebugValue::makeNumber((double) frameEnd));
	result.setField("sampleCount", DebugValue::makeNumber((double) samples.size()));
	result.setField("providers", [&]() {
		DebugValue array = DebugValue::makeArray();
		for (const std::string &provider : options.providers)
			array.array.push_back(DebugValue::makeString(provider));
		return array;
	}());
	result.setField("logCount", DebugValue::makeNumber((double) logs.size()));
	result.setField("traceCount", DebugValue::makeNumber((double) traces.size()));
	result.setField("active", DebugValue::makeBoolean(active));
	return result;
}

DebugValue debugSampleToValue(const DebugSample &sample)
{
	DebugValue result = DebugValue::makeObject();
	result.setField("index", DebugValue::makeNumber((double) sample.index));
	if (sample.hasLabel)
		result.setField("label", DebugValue::makeString(sample.label));
	result.setField("time", DebugValue::makeNumber(sample.time));
	result.setField("frame", DebugValue::makeNumber((double) sample.frame));
	result.setField("values", sample.values);
	if (sample.hasErrors)
		result.setField("errors", sample.errors);
	return result;
}

void pushDebugSample(lua_State *L, const DebugSample &sample)
{
	lua_createtable(L, 0, 6);
	lua_pushinteger(L, sample.index);
	lua_setfield(L, -2, "index");
	if (sample.hasLabel)
	{
		lua_pushlstring(L, sample.label.data(), sample.label.size());
		lua_setfield(L, -2, "label");
	}
	lua_pushnumber(L, sample.time);
	lua_setfield(L, -2, "time");
	lua_pushinteger(L, (lua_Integer) sample.frame);
	lua_setfield(L, -2, "frame");
	pushDebugValue(L, sample.values);
	lua_setfield(L, -2, "values");
	if (sample.hasErrors)
	{
		pushDebugValue(L, sample.errors);
		lua_setfield(L, -2, "errors");
	}
}

DebugValue debugCaptureSummaryValue(const DebugCapture &capture)
{
	return capture.getSummary();
}

std::shared_ptr<DebugCapture> pushDebugCapture(lua_State *L, std::shared_ptr<DebugCapture> capture)
{
	return pushCaptureRaw(L, std::move(capture));
}

std::shared_ptr<DebugCapture> startDebugCapture(lua_State *L, const DebugCaptureOptions &options)
{
	DebugState &state = getDebugState(L);
	if (state.activeCapture && state.activeCapture->active)
		throw love::Exception("a debug capture is already active");

	auto capture = std::make_shared<DebugCapture>();
	capture->id = state.nextCaptureId++;
	capture->name = options.hasName ? options.name : ("capture " + std::to_string(capture->id));
	capture->startedAt = state.time;
	capture->frameStart = state.frame;
	capture->active = true;
	capture->options = options;
	state.activeCapture = capture;

	try
	{
		std::string startLabel = "start";
		addDebugCaptureSample(L, *capture, &startLabel, nullptr);
	}
	catch (...)
	{
		capture->active = false;
		state.activeCapture.reset();
		throw;
	}
	return capture;
}

bool addDebugCaptureSample(lua_State *L, DebugCapture &capture, const std::string *label, int *indexOut)
{
	if (!capture.active)
		throw love::Exception("capture is not active");
	if (capture.samples.size() >= (size_t) capture.options.maxSamples)
		throw love::Exception("capture sample limit reached");
	DebugState &state = getDebugState(L);
	DebugSample sample;
	sample.index = (int) capture.samples.size() + 1;
	sample.hasLabel = label != nullptr;
	if (label != nullptr)
		sample.label = *label;
	sample.time = state.time;
	sample.frame = state.frame;
	sample.hasErrors = false;
	sample.values = sampleDebugProviders(L, capture.options.providers, capture.options.serializeOptions, &sample.errors, sample.hasErrors);
	capture.samples.push_back(std::move(sample));
	if (indexOut != nullptr)
		*indexOut = capture.samples.back().index;
	return true;
}

void finishDebugCapture(DebugState &state, DebugCapture &capture, const std::string *reason)
{
	if (!capture.active)
		throw love::Exception("capture is not active");
	if (capture.samples.size() < (size_t) capture.options.maxSamples)
	{
		std::string endLabel = "end";
		try
		{
			addDebugCaptureSample(state.L, capture, &endLabel, nullptr);
		}
		catch (const std::exception &e)
		{
			// A provider failure is recorded in the sample; log unexpected failures instead of hiding them.
			debugLog(DebugLogLevel::Warn, std::string("debug capture end sample failed: ") + e.what());
		}
		catch (...)
		{
			debugLog(DebugLogLevel::Warn, "debug capture end sample failed");
		}
	}
	capture.active = false;
	capture.hasEnded = true;
	capture.endedAt = state.time;
	capture.frameEnd = state.frame;
	capture.duration = capture.endedAt - capture.startedAt;
	if (reason != nullptr)
	{
		capture.hasReason = true;
		capture.reason = *reason;
	}
	state.captures.push_back(state.activeCapture);
	while (state.captures.size() > DEBUG_CAPTURE_HISTORY_LIMIT)
		state.captures.pop_front();
	state.activeCapture.reset();
}

std::shared_ptr<DebugCapture> findDebugCapture(DebugState &state, uint64_t id, bool includeActive)
{
	if (includeActive && state.activeCapture && state.activeCapture->id == id)
		return state.activeCapture;
	for (auto it = state.captures.rbegin(); it != state.captures.rend(); ++it)
	{
		if ((*it)->id == id)
			return *it;
	}
	return nullptr;
}

void removeDebugCapture(DebugState &state, uint64_t id)
{
	if (state.activeCapture && state.activeCapture->id == id)
		throw love::Exception("cannot remove an active debug capture");
	for (auto it = state.captures.begin(); it != state.captures.end(); ++it)
	{
		if ((*it)->id == id)
		{
			state.captures.erase(it);
			return;
		}
	}
}

namespace
{

void pushFullCaptureData(lua_State *L, const DebugCapture &capture)
{
	lua_createtable(L, 0, 14);
	lua_pushinteger(L, (lua_Integer) capture.id);
	lua_setfield(L, -2, "id");
	lua_pushlstring(L, capture.name.data(), capture.name.size());
	lua_setfield(L, -2, "name");
	if (capture.hasReason)
	{
		lua_pushlstring(L, capture.reason.data(), capture.reason.size());
		lua_setfield(L, -2, "reason");
	}
	lua_pushnumber(L, capture.startedAt);
	lua_setfield(L, -2, "startedAt");
	if (capture.hasEnded)
	{
		lua_pushnumber(L, capture.endedAt);
		lua_setfield(L, -2, "endedAt");
		lua_pushnumber(L, capture.duration);
		lua_setfield(L, -2, "duration");
	}
	lua_pushinteger(L, (lua_Integer) capture.frameStart);
	lua_setfield(L, -2, "frameStart");
	if (capture.hasEnded)
	{
		lua_pushinteger(L, (lua_Integer) capture.frameEnd);
		lua_setfield(L, -2, "frameEnd");
	}
	lua_pushboolean(L, capture.active ? 1 : 0);
	lua_setfield(L, -2, "active");

	lua_createtable(L, (int) capture.options.providers.size(), 0);
	for (size_t i = 0; i < capture.options.providers.size(); i++)
	{
		lua_pushlstring(L, capture.options.providers[i].data(), capture.options.providers[i].size());
		lua_rawseti(L, -2, (lua_Integer) i + 1);
	}
	lua_setfield(L, -2, "providers");

	lua_createtable(L, (int) capture.samples.size(), 0);
	for (size_t i = 0; i < capture.samples.size(); i++)
	{
		pushDebugSample(L, capture.samples[i]);
		lua_rawseti(L, -2, (lua_Integer) i + 1);
	}
	lua_setfield(L, -2, "samples");

	lua_createtable(L, (int) capture.logs.size(), 0);
	for (size_t i = 0; i < capture.logs.size(); i++)
	{
		pushDebugLogEntry(L, capture.logs[i]);
		lua_rawseti(L, -2, (lua_Integer) i + 1);
	}
	lua_setfield(L, -2, "logs");

	lua_createtable(L, (int) capture.traces.size(), 0);
	for (size_t i = 0; i < capture.traces.size(); i++)
	{
		pushDebugTraceEvent(L, capture.traces[i]);
		lua_rawseti(L, -2, (lua_Integer) i + 1);
	}
	lua_setfield(L, -2, "traces");
}

int w_startCapture(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		DebugCaptureOptions options;
		parseCaptureOptions(L, 1, options, "startCapture");
		std::shared_ptr<DebugCapture> capture = startDebugCapture(L, options);
		pushDebugCapture(L, capture);
		resultCount = 1;
	});
	return resultCount;
}

int w_endCapture(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		DebugState &state = getDebugState(L);
		std::shared_ptr<DebugCapture> capture;
		if (!lua_isnoneornil(L, 1))
			capture = checkCapture(L, 1);
		else
		{
			if (!state.activeCapture || !state.activeCapture->active)
				throw love::Exception("there is no active debug capture");
			capture = state.activeCapture;
		}
		if (!capture->active)
			throw love::Exception("capture is not active");
		finishDebugCapture(state, *capture, nullptr);
		if (!lua_isnoneornil(L, 1))
		{
			lua_pushvalue(L, 1);
			resultCount = 1;
		}
		else
		{
			pushDebugCapture(L, capture);
			resultCount = 1;
		}
	});
	return resultCount;
}

int w_isCapturing(lua_State *L)
{
	DebugState &state = getDebugState(L);
	lua_pushboolean(L, state.activeCapture && state.activeCapture->active ? 1 : 0);
	return 1;
}

int w_getActiveCapture(lua_State *L)
{
	DebugState &state = getDebugState(L);
	if (state.activeCapture && state.activeCapture->active)
	{
		pushDebugCapture(L, state.activeCapture);
		return 1;
	}
	lua_pushnil(L);
	return 1;
}

int w_getCapture(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_isinteger(L, 1))
			throw love::Exception("capture id must be an integer");
		lua_Integer id = lua_tointeger(L, 1);
		if (id <= 0)
			throw love::Exception("capture id must be positive");
		auto capture = findDebugCapture(getDebugState(L), (uint64_t) id);
		if (!capture)
			lua_pushnil(L);
		else
			pushDebugCapture(L, capture);
		resultCount = 1;
	});
	return resultCount;
}

int w_listCaptures(lua_State *L)
{
	DebugState &state = getDebugState(L);
	size_t count = state.captures.size() + ((state.activeCapture && state.activeCapture->active) ? 1 : 0);
	lua_createtable(L, (int) count, 0);
	int index = 1;
	for (const auto &capture : state.captures)
	{
		pushDebugValue(L, capture->getSummary());
		lua_rawseti(L, -2, index++);
	}
	if (state.activeCapture && state.activeCapture->active)
	{
		pushDebugValue(L, state.activeCapture->getSummary());
		lua_rawseti(L, -2, index++);
	}
	return 1;
}

int w_removeCapture(lua_State *L)
{
	bool removed = false;
	luax_catchexcept(L, [&]() {
		if (!lua_isinteger(L, 1))
			throw love::Exception("capture id must be an integer");
		lua_Integer id = lua_tointeger(L, 1);
		if (id <= 0)
			throw love::Exception("capture id must be positive");
		DebugState &state = getDebugState(L);
		if (state.activeCapture && state.activeCapture->id == (uint64_t) id)
			throw love::Exception("cannot remove an active debug capture");
		for (auto it = state.captures.begin(); it != state.captures.end(); ++it)
		{
			if ((*it)->id == (uint64_t) id)
			{
				state.captures.erase(it);
				removed = true;
				break;
			}
		}
	});
	lua_pushboolean(L, removed ? 1 : 0);
	return 1;
}

int w_Capture_finish(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		auto &capture = checkCapture(L, 1);
		std::string reason;
		bool hasReason = false;
		if (!lua_isnoneornil(L, 2))
		{
			if (lua_type(L, 2) != LUA_TSTRING)
				throw love::Exception("capture finish reason must be a string");
			reason = lua_tostring(L, 2);
			hasReason = true;
		}
		if (!capture->active)
			throw love::Exception("capture is not active");
		finishDebugCapture(getDebugState(L), *capture, hasReason ? &reason : nullptr);
	});
	lua_pushvalue(L, 1);
	return 1;
}

int w_Capture_snapshot(lua_State *L)
{
	int index = 0;
	luax_catchexcept(L, [&]() {
		auto &capture = checkCapture(L, 1);
		std::string label;
		bool hasLabel = false;
		if (!lua_isnoneornil(L, 2))
		{
			if (lua_type(L, 2) != LUA_TSTRING)
				throw love::Exception("snapshot label must be a string");
			label = lua_tostring(L, 2);
			hasLabel = true;
		}
		addDebugCaptureSample(L, *capture, hasLabel ? &label : nullptr, &index);
	});
	lua_pushinteger(L, index);
	return 1;
}

int w_Capture_isActive(lua_State *L)
{
	lua_pushboolean(L, checkCapture(L, 1)->active ? 1 : 0);
	return 1;
}

int w_Capture_getId(lua_State *L)
{
	lua_pushinteger(L, (lua_Integer) checkCapture(L, 1)->id);
	return 1;
}

int w_Capture_getSummary(lua_State *L)
{
	pushDebugValue(L, checkCapture(L, 1)->getSummary());
	return 1;
}

int w_Capture_getSample(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		auto &capture = checkCapture(L, 1);
		if (!lua_isinteger(L, 2))
			throw love::Exception("sample index must be an integer");
		lua_Integer index = lua_tointeger(L, 2);
		if (index < 1 || (size_t) index > capture->samples.size())
			throw love::Exception("sample index out of range");
		pushDebugSample(L, capture->samples[(size_t) index - 1]);
		resultCount = 1;
	});
	return resultCount;
}

int w_Capture_getData(lua_State *L)
{
	pushFullCaptureData(L, *checkCapture(L, 1));
	return 1;
}

} // namespace

void registerDebugCaptureLua(lua_State *L, int moduleIndex)
{
	moduleIndex = lua_absindex(L, moduleIndex);

	if (luaL_newmetatable(L, CAPTURE_MT))
	{
		lua_pushcfunction(L, captureGc);
		lua_setfield(L, -2, "__gc");
		lua_newtable(L);
		lua_pushcfunction(L, w_Capture_finish);
		lua_setfield(L, -2, "finish");
		lua_pushcfunction(L, w_Capture_snapshot);
		lua_setfield(L, -2, "snapshot");
		lua_pushcfunction(L, w_Capture_isActive);
		lua_setfield(L, -2, "isActive");
		lua_pushcfunction(L, w_Capture_getId);
		lua_setfield(L, -2, "getId");
		lua_pushcfunction(L, w_Capture_getSummary);
		lua_setfield(L, -2, "getSummary");
		lua_pushcfunction(L, w_Capture_getSample);
		lua_setfield(L, -2, "getSample");
		lua_pushcfunction(L, w_Capture_getData);
		lua_setfield(L, -2, "getData");
		lua_setfield(L, -2, "__index");
	}
	lua_pop(L, 1);

	lua_pushcfunction(L, w_startCapture);
	lua_setfield(L, moduleIndex, "startCapture");
	lua_pushcfunction(L, w_endCapture);
	lua_setfield(L, moduleIndex, "endCapture");
	lua_pushcfunction(L, w_isCapturing);
	lua_setfield(L, moduleIndex, "isCapturing");
	lua_pushcfunction(L, w_getActiveCapture);
	lua_setfield(L, moduleIndex, "getActiveCapture");
	lua_pushcfunction(L, w_getCapture);
	lua_setfield(L, moduleIndex, "getCapture");
	lua_pushcfunction(L, w_listCaptures);
	lua_setfield(L, moduleIndex, "listCaptures");
	lua_pushcfunction(L, w_removeCapture);
	lua_setfield(L, moduleIndex, "removeCapture");
}

} // lovex
} // love
