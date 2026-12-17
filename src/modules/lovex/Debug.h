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

#pragma once

#include "DebugValue.h"

#include "common/runtime.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

constexpr size_t DEBUG_LOG_RING_LIMIT = 1000;
constexpr size_t DEBUG_TRACE_RING_LIMIT = 1000;
constexpr size_t DEBUG_CAPTURE_LOG_LIMIT = 4096;
constexpr size_t DEBUG_CAPTURE_TRACE_LIMIT = 4096;
constexpr size_t DEBUG_CAPTURE_HISTORY_LIMIT = 16;

enum class DebugLogLevel
{
	Trace = 0,
	Info = 1,
	Warn = 2,
	Error = 3,
	Off = 4
};

struct DebugLogEntry
{
	uint64_t id = 0;
	double time = 0.0;
	uint64_t frame = 0;
	DebugLogLevel level = DebugLogLevel::Info;
	std::string message;
	bool hasData = false;
	DebugValue data;
	bool hasStack = false;
	std::string stack;
};

struct DebugTraceEvent
{
	uint64_t id = 0;
	bool isSpan = false;
	std::string name;
	std::string category;
	bool hasCategory = false;
	double time = 0.0;
	uint64_t frame = 0;
	bool finished = true;
	double duration = 0.0;
	bool hasDuration = false;
	bool hasFields = false;
	DebugValue fields;
	bool hasError = false;
	std::string error;
	double steadyStart = 0.0; // internal monotonic timestamp for active spans
};

struct DebugProvider
{
	std::string name;
	std::string description;
	std::string group;
	int ref = LUA_NOREF;
};

struct DebugQuestion
{
	std::string name;
	std::string description;
	std::string argsDoc;
	int ref = LUA_NOREF;
};

struct DebugSample
{
	int index = 1;
	std::string label;
	bool hasLabel = false;
	double time = 0.0;
	uint64_t frame = 0;
	DebugValue values;
	DebugValue errors;
	bool hasErrors = false;
};

struct DebugCaptureOptions
{
	std::string name;
	bool hasName = false;
	std::vector<std::string> providers;
	bool allProviders = true;
	bool autoSample = false;
	int sampleEvery = 1;
	int maxSamples = 256;
	bool includeLogs = true;
	bool includeTraces = true;
	DebugSerializeOptions serializeOptions;
};

class DebugCapture
{
public:
	uint64_t id = 0;
	std::string name;
	std::string reason;
	bool hasReason = false;
	double startedAt = 0.0;
	double endedAt = 0.0;
	bool hasEnded = false;
	double duration = 0.0;
	uint64_t frameStart = 0;
	uint64_t frameEnd = 0;
	bool active = true;

	DebugCaptureOptions options;
	std::vector<DebugSample> samples;
	std::vector<DebugLogEntry> logs;
	std::vector<DebugTraceEvent> traces;

	DebugValue getSummary() const;
};

struct DebugReplState;
struct DebugUIState;
class DebugServer;

struct DebugState
{
	lua_State *L = nullptr;

	double time = 0.0;
	double lastDt = 0.0;
	uint64_t frame = 0;

	DebugLogLevel level = DebugLogLevel::Trace;
	int sinkRef = LUA_NOREF;

	std::deque<DebugLogEntry> logs;
	uint64_t nextLogId = 1;

	std::vector<DebugProvider> providers;
	std::vector<DebugQuestion> questions;

	std::deque<DebugTraceEvent> traces;
	uint64_t nextTraceId = 1;

	std::deque<std::shared_ptr<DebugCapture>> captures;
	std::shared_ptr<DebugCapture> activeCapture;
	uint64_t nextCaptureId = 1;

	DebugReplState *repl = nullptr;
	DebugUIState *ui = nullptr;
	std::vector<std::shared_ptr<DebugServer>> servers;
};

DebugState &getDebugState(lua_State *L);
std::string debugLuaErrorString(lua_State *L, int idx);

// Time helpers.
double debugSteadySeconds();

// Log levels and logging.
const char *debugLogLevelName(DebugLogLevel level);
bool parseDebugLogLevel(const std::string &name, DebugLogLevel &level);
std::string debugFormatLuaValueForLog(lua_State *L, int idx);
std::string debugFormatLuaArgsForLog(lua_State *L, int firstIndex, int lastIndex, DebugValue *dataOut, bool &hasData);
void debugLog(DebugLogLevel level, const std::string &message, const DebugValue *data = nullptr, bool hasData = false, const std::string *stack = nullptr, bool hasStack = false);
void debugLogWithArgs(lua_State *L, DebugLogLevel level, int firstArg, int lastArg, const std::string *stack = nullptr, bool hasStack = false);
std::string debugTracebackString(lua_State *L, int level);

DebugValue debugLogEntryToValue(const DebugLogEntry &entry);
void pushDebugLogEntry(lua_State *L, const DebugLogEntry &entry);
DebugValue debugTraceEventToValue(const DebugTraceEvent &entry);
void pushDebugTraceEvent(lua_State *L, const DebugTraceEvent &entry);

// Tracing.
DebugTraceEvent &addDebugTraceEvent(const DebugTraceEvent &event);
DebugTraceEvent *findDebugTraceEvent(uint64_t id);
void finishDebugTraceEvent(uint64_t id, const DebugValue *extraFields, bool hasExtraFields, const std::string *error, bool hasError);
DebugTraceEvent *findCapturedTraceEvent(const std::string &name, bool isSpan);

// Providers and questions.
const DebugProvider *findDebugProvider(const DebugState &state, const std::string &name);
const DebugQuestion *findDebugQuestion(const DebugState &state, const std::string &name);
void removeDebugProviderReferences(DebugState &state);
void removeDebugQuestionReferences(DebugState &state);

DebugValue sampleDebugProviders(lua_State *L, const std::vector<std::string> &providers, const DebugSerializeOptions &options, DebugValue *errorsOut, bool &hasErrors, int *sampledCount = nullptr);
DebugValue askDebugQuestionValue(lua_State *L, const std::string &name, const DebugValue *args, bool hasArgs);

// Captures.
std::shared_ptr<DebugCapture> startDebugCapture(lua_State *L, const DebugCaptureOptions &options);
bool addDebugCaptureSample(lua_State *L, DebugCapture &capture, const std::string *label, int *indexOut);
void finishDebugCapture(DebugState &state, DebugCapture &capture, const std::string *reason);
std::shared_ptr<DebugCapture> findDebugCapture(DebugState &state, uint64_t id, bool includeActive = true);
void removeDebugCapture(DebugState &state, uint64_t id);
DebugValue debugSampleToValue(const DebugSample &sample);
void pushDebugSample(lua_State *L, const DebugSample &sample);
DebugValue debugCaptureSummaryValue(const DebugCapture &capture);
std::shared_ptr<DebugCapture> pushDebugCapture(lua_State *L, std::shared_ptr<DebugCapture> capture);

// Registration hooks implemented by the other Debug*.cpp files.
void registerDebugCaptureLua(lua_State *L, int moduleIndex);
void registerDebugReplLua(lua_State *L, int moduleIndex);
void registerDebugServerLua(lua_State *L, int moduleIndex);
void registerDebugUILua(lua_State *L, int moduleIndex);

} // lovex
} // love
