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

#include "DebugServer.h"
#include "Debug.h"

#include "common/Exception.h"

#include <algorithm>
#include <cctype>
#include <new>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#define LOVEX_DEBUG_SERVER_SOCKETS 1
#else
#define LOVEX_DEBUG_SERVER_SOCKETS 0
#endif

namespace love
{
namespace lovex
{

namespace
{

struct HttpResponse
{
	int status = 200;
	std::string body;
};

std::string urlEncodeText(const std::string &text)
{
	return text;
}

std::string urlDecode(const std::string &text)
{
	std::string out;
	out.reserve(text.size());
	for (size_t i = 0; i < text.size(); i++)
	{
		char c = text[i];
		if (c == '+')
			out.push_back(' ');
		else if (c == '%' && i + 2 < text.size())
		{
			auto hex = [](char h) -> int {
				if (h >= '0' && h <= '9') return h - '0';
				if (h >= 'a' && h <= 'f') return h - 'a' + 10;
				if (h >= 'A' && h <= 'F') return h - 'A' + 10;
				return -1;
			};
			int a = hex(text[i + 1]);
			int b = hex(text[i + 2]);
			if (a >= 0 && b >= 0)
			{
				out.push_back((char) ((a << 4) | b));
				i += 2;
			}
			else
				out.push_back(c);
		}
		else
			out.push_back(c);
	}
	return out;
}

std::map<std::string, std::string> parseQuery(const std::string &query)
{
	std::map<std::string, std::string> result;
	size_t start = 0;
	while (start <= query.size())
	{
		size_t amp = query.find('&', start);
		std::string part = query.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
		if (!part.empty())
		{
			size_t eq = part.find('=');
			std::string key = urlDecode(part.substr(0, eq));
			std::string value = eq == std::string::npos ? "" : urlDecode(part.substr(eq + 1));
			result[key] = value;
		}
		if (amp == std::string::npos)
			break;
		start = amp + 1;
	}
	return result;
}

bool parseInt64(const std::string &text, long long &out)
{
	if (text.empty())
		return false;
	char *end = nullptr;
	errno = 0;
	long long value = std::strtoll(text.c_str(), &end, 10);
	if (errno != 0 || end == text.c_str() || *end != '\0')
		return false;
	out = value;
	return true;
}

std::string errorJson(const std::string &message)
{
	DebugValue value = DebugValue::makeObject();
	value.setField("error", DebugValue::makeString(message));
	return jsonDebugValue(value);
}

int exceptionStatus(const std::string &message)
{
	if (message.find("already active") != std::string::npos ||
		message.find("not active") != std::string::npos ||
		message.find("cannot remove an active") != std::string::npos ||
		message.find("sample limit reached") != std::string::npos)
		return 409;
	if (message.find("unknown debug capture") == 0)
		return 404;
	if (message.find("question '") == 0 && message.find("failed") != std::string::npos)
		return 500;
	if (message.find("provider") != std::string::npos && message.find("failed") != std::string::npos)
		return 500;
	return 400;
}

std::vector<std::string> splitPath(const std::string &path)
{
	std::vector<std::string> parts;
	size_t start = 0;
	while (start < path.size())
	{
		if (path[start] == '/')
		{
			start++;
			continue;
		}
		size_t end = path.find('/', start);
		if (end == std::string::npos)
			end = path.size();
		parts.push_back(urlDecode(path.substr(start, end - start)));
		start = end;
	}
	return parts;
}

DebugValue providersValue(const DebugState &state)
{
	DebugValue result = DebugValue::makeArray();
	for (const auto &provider : state.providers)
	{
		DebugValue item = DebugValue::makeObject();
		item.setField("name", DebugValue::makeString(provider.name));
		if (!provider.description.empty())
			item.setField("description", DebugValue::makeString(provider.description));
		if (!provider.group.empty())
			item.setField("group", DebugValue::makeString(provider.group));
		result.array.push_back(std::move(item));
	}
	return result;
}

DebugValue questionsValue(const DebugState &state)
{
	DebugValue result = DebugValue::makeArray();
	for (const auto &question : state.questions)
	{
		DebugValue item = DebugValue::makeObject();
		item.setField("name", DebugValue::makeString(question.name));
		if (!question.description.empty())
			item.setField("description", DebugValue::makeString(question.description));
		if (!question.argsDoc.empty())
			item.setField("args", DebugValue::makeString(question.argsDoc));
		result.array.push_back(std::move(item));
	}
	return result;
}

DebugValue capturesListValue(const DebugState &state)
{
	DebugValue result = DebugValue::makeArray();
	for (const auto &capture : state.captures)
		result.array.push_back(debugCaptureSummaryValue(*capture));
	if (state.activeCapture && state.activeCapture->active)
		result.array.push_back(debugCaptureSummaryValue(*state.activeCapture));
	return result;
}

DebugValue jsonObjectFromBody(const std::string &body, std::string &error)
{
	if (body.find_first_not_of(" \t\r\n") == std::string::npos)
		return DebugValue::makeObject();
	DebugValue value;
	if (!parseJsonDebugValue(body, value, error))
		return DebugValue();
	if (value.kind != DebugKind::Object)
	{
		error = "request body must be a JSON object";
		return DebugValue();
	}
	return value;
}

bool bodyInt(const DebugValue &object, const std::string &key, int &out, int minimum)
{
	const DebugValue *value = object.find(key);
	if (value == nullptr)
		return false;
	if (value->kind != DebugKind::Number || !std::isfinite(value->number) || std::floor(value->number) != value->number)
		throw love::Exception("%s must be an integer", key.c_str());
	if (value->number < minimum || value->number > INT32_MAX)
		throw love::Exception("%s must be at least %d", key.c_str(), minimum);
	out = (int) value->number;
	return true;
}

bool bodyBool(const DebugValue &object, const std::string &key, bool &out)
{
	const DebugValue *value = object.find(key);
	if (value == nullptr)
		return false;
	if (value->kind != DebugKind::Boolean)
		throw love::Exception("%s must be a boolean", key.c_str());
	out = value->boolean;
	return true;
}

DebugCaptureOptions captureOptionsFromValue(const DebugValue &object)
{
	DebugState &state = getDebugState(nullptr);
	DebugCaptureOptions options;
	options.allProviders = true;
	for (const auto &provider : state.providers)
		options.providers.push_back(provider.name);

	static const char *allowed[] = {"name", "providers", "autoSample", "sampleEvery", "maxSamples", "includeLogs", "includeTraces"};
	for (const auto &entry : object.object)
	{
		bool known = false;
		for (const char *name : allowed)
			if (entry.first == name) known = true;
		if (!known)
			throw love::Exception("unknown capture option '%s'", entry.first.c_str());
	}

	if (const DebugValue *name = object.find("name"))
	{
		if (name->kind != DebugKind::String || name->string.empty())
			throw love::Exception("capture name must be a non-empty string");
		options.name = name->string;
		options.hasName = true;
	}
	if (const DebugValue *providers = object.find("providers"))
	{
		options.providers.clear();
		if (providers->kind == DebugKind::String && providers->string == "all")
		{
			for (const auto &provider : state.providers)
				options.providers.push_back(provider.name);
		}
		else if (providers->kind == DebugKind::Array)
		{
			options.allProviders = false;
			for (const DebugValue &item : providers->array)
			{
				if (item.kind != DebugKind::String)
					throw love::Exception("capture providers must be an array of strings");
				if (findDebugProvider(state, item.string) == nullptr)
					throw love::Exception("unknown debug provider '%s'", item.string.c_str());
				options.providers.push_back(item.string);
			}
		}
		else
			throw love::Exception("capture providers must be an array of strings or 'all'");
	}
	int value = 0;
	if (bodyInt(object, "sampleEvery", value, 1))
		options.sampleEvery = value;
	if (bodyInt(object, "maxSamples", value, 1))
		options.maxSamples = value;
	bool flag = false;
	if (bodyBool(object, "autoSample", flag))
		options.autoSample = flag;
	if (bodyBool(object, "includeLogs", flag))
		options.includeLogs = flag;
	if (bodyBool(object, "includeTraces", flag))
		options.includeTraces = flag;
	return options;
}

std::shared_ptr<DebugCapture> requireCapture(DebugState &state, const std::string &text)
{
	long long id = 0;
	if (!parseInt64(text, id) || id <= 0)
		throw love::Exception("invalid capture id");
	auto capture = findDebugCapture(state, (uint64_t) id);
	if (!capture)
		throw love::Exception("unknown debug capture %lld", id);
	return capture;
}

std::string statusText(int status)
{
	switch (status)
	{
		case 200: return "OK";
		case 201: return "Created";
		case 400: return "Bad Request";
		case 404: return "Not Found";
		case 405: return "Method Not Allowed";
		case 409: return "Conflict";
		case 413: return "Payload Too Large";
		case 500: return "Internal Server Error";
		default: return "OK";
	}
}

HttpResponse routeRequest(const DebugServer *server, const std::string &method, const std::string &target, const std::string &body)
{
	DebugState &state = getDebugState(nullptr);
	lua_State *L = state.L;

	std::string path = target;
	std::string query;
	size_t q = target.find('?');
	if (q != std::string::npos)
	{
		path = target.substr(0, q);
		query = target.substr(q + 1);
	}
	auto params = parseQuery(query);
	auto parts = splitPath(path);

	auto jsonResponse = [](int status, const DebugValue &value) -> HttpResponse {
		return HttpResponse{status, jsonDebugValue(value)};
	};
	auto getParam = [&](const char *name, std::string &out) -> bool {
		auto it = params.find(name);
		if (it == params.end() || it->second.empty())
			return false;
		out = it->second;
		return true;
	};
	auto requestError = [&](int status, const std::string &message) -> HttpResponse {
		return HttpResponse{status, errorJson(message)};
	};

	if (parts.empty() || parts[0] != "api")
		return requestError(404, "not found");

	if (parts.size() == 1)
	{
		if (method != "GET")
			return requestError(405, "method not allowed");
		DebugValue result = DebugValue::makeObject();
		result.setField("name", DebugValue::makeString("lovex.debug"));
		result.setField("version", DebugValue::makeNumber(1));
		DebugValue endpoints = DebugValue::makeArray();
		for (const char *endpoint : {
			"/api/status", "/api/providers", "/api/questions", "/api/state", "/api/ask",
			"/api/captures", "/api/captures/:id", "/api/captures/:id/samples/:index",
			"/api/captures/:id/snapshots", "/api/captures/:id/diff", "/api/captures/:id/stop",
			"/api/logs", "/api/traces"})
			endpoints.array.push_back(DebugValue::makeString(endpoint));
		result.setField("endpoints", endpoints);
		return jsonResponse(200, result);
	}

	const std::string &resource = parts[1];

	if (resource == "status")
	{
		if (method != "GET") return requestError(405, "method not allowed");
		DebugValue result = DebugValue::makeObject();
		result.setField("version", DebugValue::makeNumber(1));
		result.setField("time", DebugValue::makeNumber(state.time));
		result.setField("frame", DebugValue::makeNumber((double) state.frame));
		result.setField("level", DebugValue::makeString(debugLogLevelName(state.level)));
		result.setField("activeCapture", (state.activeCapture && state.activeCapture->active) ? debugCaptureSummaryValue(*state.activeCapture) : DebugValue::makeNull());
		result.setField("providers", providersValue(state));
		result.setField("questions", questionsValue(state));
		result.setField("captures", capturesListValue(state));
		DebugValue serverInfo = DebugValue::makeObject();
		if (server != nullptr)
		{
			serverInfo.setField("url", DebugValue::makeString(server->getURL()));
			serverInfo.setField("port", DebugValue::makeNumber((double) server->getPort()));
		}
		result.setField("server", serverInfo);
		return jsonResponse(200, result);
	}
	if (resource == "providers")
	{
		if (method != "GET") return requestError(405, "method not allowed");
		DebugValue result = DebugValue::makeObject();
		result.setField("providers", providersValue(state));
		return jsonResponse(200, result);
	}
	if (resource == "questions")
	{
		if (method != "GET") return requestError(405, "method not allowed");
		DebugValue result = DebugValue::makeObject();
		result.setField("questions", questionsValue(state));
		return jsonResponse(200, result);
	}
	if (resource == "state")
	{
		if (method != "GET") return requestError(405, "method not allowed");
		std::string providerName;
		bool hasProvider = getParam("provider", providerName);
		if (hasProvider && findDebugProvider(state, providerName) == nullptr)
			return requestError(404, "unknown debug provider '" + providerName + "'");
		std::vector<std::string> names;
		if (hasProvider)
			names.push_back(providerName);
		else
			for (const auto &provider : state.providers)
				names.push_back(provider.name);

		DebugValue errors = DebugValue::makeObject();
		bool hasErrors = false;
		int sampled = 0;
		DebugValue values = sampleDebugProviders(L, names, DebugSerializeOptions(), &errors, hasErrors, &sampled);
		std::string pathFilter;
		if (getParam("path", pathFilter))
		{
			const DebugValue *root = &values;
			if (hasProvider)
			{
				root = values.find(providerName);
				if (root == nullptr)
					return requestError(404, "unknown debug provider '" + providerName + "'");
			}
			const DebugValue *subtree = nullptr;
			std::string error;
			if (!lookupDebugPath(*root, pathFilter, subtree, error))
				return requestError(400, error);
			if (hasProvider)
			{
				DebugValue filtered = DebugValue::makeObject();
				filtered.setField(providerName, *subtree);
				values = filtered;
			}
			else
				values = *subtree;
		}
		DebugValue result = DebugValue::makeObject();
		result.setField("frame", DebugValue::makeNumber((double) state.frame));
		result.setField("time", DebugValue::makeNumber(state.time));
		result.setField("values", values);
		if (hasErrors)
			result.setField("errors", errors);
		return jsonResponse(200, result);
	}
	if (resource == "ask")
	{
		if (method != "POST") return requestError(405, "method not allowed");
		std::string error;
		DebugValue object = jsonObjectFromBody(body, error);
		if (error.empty() == false)
			return requestError(400, error);
		const DebugValue *questionValue = object.find("question");
		if (questionValue == nullptr || questionValue->kind != DebugKind::String || questionValue->string.empty())
			return requestError(400, "ask question must be a non-empty string");
		const std::string &name = questionValue->string;
		if (findDebugQuestion(state, name) == nullptr)
			return requestError(404, "unknown debug question '" + name + "'");
		const DebugValue *args = object.find("args");
		DebugValue answer = askDebugQuestionValue(L, name, args, args != nullptr);
		DebugValue result = DebugValue::makeObject();
		result.setField("result", answer);
		return jsonResponse(200, result);
	}
	if (resource == "captures")
	{
		if (parts.size() == 2)
		{
			if (method == "GET")
			{
				DebugValue result = DebugValue::makeObject();
				result.setField("captures", capturesListValue(state));
				return jsonResponse(200, result);
			}
			if (method == "POST")
			{
				std::string error;
				DebugValue object = jsonObjectFromBody(body, error);
				if (!error.empty())
					return requestError(400, error);
				DebugCaptureOptions options = captureOptionsFromValue(object);
				auto capture = startDebugCapture(L, options);
				return jsonResponse(201, debugCaptureSummaryValue(*capture));
			}
			return requestError(405, "method not allowed");
		}

		auto capture = requireCapture(state, parts[2]);
		if (parts.size() == 3)
		{
			if (method == "GET")
				return jsonResponse(200, debugCaptureSummaryValue(*capture));
			if (method == "DELETE")
			{
				if (capture->active)
					return requestError(409, "cannot remove an active debug capture");
				removeDebugCapture(state, capture->id);
				DebugValue result = DebugValue::makeObject();
				result.setField("removed", DebugValue::makeBoolean(true));
				return jsonResponse(200, result);
			}
			return requestError(405, "method not allowed");
		}

		const std::string &action = parts[3];
		if (action == "samples" && parts.size() == 5)
		{
			if (method != "GET") return requestError(405, "method not allowed");
			int index = 0;
			if (parts[4] == "latest")
			{
				if (capture->samples.empty())
					return requestError(404, "capture has no samples");
				index = (int) capture->samples.size();
			}
			else
			{
				long long parsed = 0;
				if (!parseInt64(parts[4], parsed) || parsed < 1 || (size_t) parsed > capture->samples.size())
					return requestError(404, "sample not found");
				index = (int) parsed;
			}
			const DebugSample &sample = capture->samples[(size_t) index - 1];
			DebugValue sampleValue = debugSampleToValue(sample);
			std::string pathFilter;
			if (getParam("path", pathFilter))
			{
				const DebugValue *subtree = nullptr;
				std::string error;
				if (!lookupDebugPath(sample.values, pathFilter, subtree, error))
					return requestError(400, error);
				sampleValue.setField("values", *subtree);
			}
			return jsonResponse(200, sampleValue);
		}
		if (action == "snapshots" && parts.size() == 4)
		{
			if (method != "POST") return requestError(405, "method not allowed");
			std::string error;
			DebugValue object = jsonObjectFromBody(body, error);
			if (!error.empty())
				return requestError(400, error);
			std::string label;
			bool hasLabel = false;
			if (const DebugValue *labelValue = object.find("label"))
			{
				if (labelValue->kind != DebugKind::String)
					return requestError(400, "snapshot label must be a string");
				label = labelValue->string;
				hasLabel = true;
			}
			if (!capture->active)
				return requestError(409, "capture is not active");
			int index = 0;
			addDebugCaptureSample(L, *capture, hasLabel ? &label : nullptr, &index);
			DebugValue result = DebugValue::makeObject();
			result.setField("index", DebugValue::makeNumber(index));
			result.setField("sample", debugSampleToValue(capture->samples[(size_t) index - 1]));
			return jsonResponse(200, result);
		}
		if (action == "diff" && parts.size() == 4)
		{
			if (method != "GET") return requestError(405, "method not allowed");
			std::string fromText, toText;
			if (!getParam("from", fromText) || !getParam("to", toText))
				return requestError(400, "diff requires from and to sample indices");
			long long from = 0, to = 0;
			if (!parseInt64(fromText, from) || !parseInt64(toText, to) || from < 1 || to < 1 ||
				(size_t) from > capture->samples.size() || (size_t) to > capture->samples.size())
				return requestError(400, "diff sample index out of range");
			const DebugValue *before = &capture->samples[(size_t) from - 1].values;
			const DebugValue *after = &capture->samples[(size_t) to - 1].values;
			std::string pathFilter;
			if (getParam("path", pathFilter))
			{
				std::string error;
				const DebugValue *subBefore = nullptr;
				const DebugValue *subAfter = nullptr;
				if (!lookupDebugPath(*before, pathFilter, subBefore, error) ||
					!lookupDebugPath(*after, pathFilter, subAfter, error))
					return requestError(400, error.empty() ? "path not found" : error);
				before = subBefore;
				after = subAfter;
			}
			auto diff = diffDebugValues(*before, *after);
			DebugValue diffValue = DebugValue::makeArray();
			for (const auto &entry : diff)
			{
				DebugValue item = DebugValue::makeObject();
				item.setField("path", DebugValue::makeString(entry.path));
				item.setField("kind", DebugValue::makeString(entry.kind));
				if (entry.hasBefore)
					item.setField("before", entry.before);
				if (entry.hasAfter)
					item.setField("after", entry.after);
				diffValue.array.push_back(std::move(item));
			}
			DebugValue result = DebugValue::makeObject();
			result.setField("from", DebugValue::makeNumber((double) from));
			result.setField("to", DebugValue::makeNumber((double) to));
			result.setField("diff", diffValue);
			return jsonResponse(200, result);
		}
		if (action == "stop" && parts.size() == 4)
		{
			if (method != "POST") return requestError(405, "method not allowed");
			std::string error;
			DebugValue object = jsonObjectFromBody(body, error);
			if (!error.empty())
				return requestError(400, error);
			std::string reason;
			bool hasReason = false;
			if (const DebugValue *reasonValue = object.find("reason"))
			{
				if (reasonValue->kind != DebugKind::String)
					return requestError(400, "stop reason must be a string");
				reason = reasonValue->string;
				hasReason = true;
			}
			if (!capture->active)
				return requestError(409, "capture is not active");
			finishDebugCapture(state, *capture, hasReason ? &reason : nullptr);
			return jsonResponse(200, debugCaptureSummaryValue(*capture));
		}
		return requestError(404, "not found");
	}
	if (resource == "logs" || resource == "traces")
	{
		if (method != "GET") return requestError(405, "method not allowed");
		bool traces = resource == "traces";
		std::vector<DebugLogEntry> logs;
		std::vector<DebugTraceEvent> traceEvents;
		std::string captureText;
		if (getParam("capture", captureText))
		{
			auto capture = requireCapture(state, captureText);
			if (traces)
				traceEvents = capture->traces;
			else
				logs = capture->logs;
		}
		else if (traces)
			traceEvents.assign(state.traces.begin(), state.traces.end());
		else
			logs.assign(state.logs.begin(), state.logs.end());

		long long afterId = 0;
		std::string afterText;
		if (getParam("afterId", afterText) && !parseInt64(afterText, afterId))
			return requestError(400, "afterId must be an integer");
		int limit = 100;
		std::string limitText;
		if (getParam("limit", limitText))
		{
			long long parsed = 0;
			if (!parseInt64(limitText, parsed) || parsed < 1 || parsed > 1000)
				return requestError(400, "limit must be between 1 and 1000");
			limit = (int) parsed;
		}

		if (traces)
		{
			std::string category;
			bool hasCategory = getParam("category", category);
			DebugValue list = DebugValue::makeArray();
			uint64_t lastId = (uint64_t) afterId;
			for (const auto &entry : traceEvents)
			{
				if (entry.id <= (uint64_t) afterId)
					continue;
				if (hasCategory && (!entry.hasCategory || entry.category != category))
					continue;
				list.array.push_back(debugTraceEventToValue(entry));
				lastId = entry.id;
				if ((int) list.array.size() >= limit)
					break;
			}
			DebugValue result = DebugValue::makeObject();
			result.setField("traces", list);
			result.setField("nextId", DebugValue::makeNumber((double) lastId));
			return jsonResponse(200, result);
		}
		else
		{
			DebugLogLevel minLevel = DebugLogLevel::Trace;
			std::string levelText;
			if (getParam("level", levelText))
			{
				if (!parseDebugLogLevel(levelText, minLevel))
					return requestError(400, "unknown log level '" + levelText + "'");
			}
			if (minLevel == DebugLogLevel::Off)
				logs.clear();
			DebugValue list = DebugValue::makeArray();
			uint64_t lastId = (uint64_t) afterId;
			std::vector<DebugLogEntry> filtered;
			for (const auto &entry : logs)
			{
				if (entry.id <= (uint64_t) afterId)
					continue;
				if ((int) entry.level < (int) minLevel)
					continue;
				filtered.push_back(entry);
			}
			if ((int) filtered.size() > limit)
				filtered.erase(filtered.begin(), filtered.end() - limit);
			for (const auto &entry : filtered)
			{
				list.array.push_back(debugLogEntryToValue(entry));
				lastId = entry.id;
			}
			DebugValue result = DebugValue::makeObject();
			result.setField("logs", list);
			result.setField("nextId", DebugValue::makeNumber((double) lastId));
			return jsonResponse(200, result);
		}
	}
	return requestError(404, "not found");
}

} // namespace

struct DebugServer::Impl
{
	DebugServer *owner = nullptr;
#if LOVEX_DEBUG_SERVER_SOCKETS
	struct Client
	{
		int fd = -1;
		std::string input;
		std::string output;
		size_t sent = 0;
		bool headersDone = false;
		bool responding = false;
		bool closeNow = false;
		size_t bodyStart = 0;
		size_t contentLength = 0;
		std::string method;
		std::string target;
		std::string hostHeader;
		std::string originHeader;
		std::string contentTypeHeader;
	};

	int listenFd = -1;
	int port = 0;
	std::string host = "127.0.0.1";
	int maxClients = 8;
	size_t maxBodyBytes = 1048576;
	bool quiet = false;
	bool running = false;
	std::vector<Client> clients;

	static void setNonBlocking(int fd)
	{
		int flags = fcntl(fd, F_GETFL, 0);
		if (flags >= 0)
			fcntl(fd, F_SETFL, flags | O_NONBLOCK);
	}

	void closeClient(size_t index)
	{
		if (clients[index].fd >= 0)
			close(clients[index].fd);
		clients.erase(clients.begin() + (long) index);
	}

	void failClient(size_t index, int status, const std::string &message)
	{
		std::string body = errorJson(message);
		std::string response = "HTTP/1.1 " + std::to_string(status) + " " + statusText(status) +
			"\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: " +
			std::to_string(body.size()) + "\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n\r\n" + body;
		clients[index].output = response;
		clients[index].sent = 0;
		clients[index].responding = true;
	}

	void parseHeaders(size_t index)
	{
		Client &client = clients[index];
		size_t headerEnd = client.input.find("\r\n\r\n");
		if (headerEnd == std::string::npos)
			return;
		std::string headers = client.input.substr(0, headerEnd);
		size_t lineEnd = headers.find("\r\n");
		std::string requestLine = lineEnd == std::string::npos ? headers : headers.substr(0, lineEnd);
		size_t sp1 = requestLine.find(' ');
		size_t sp2 = sp1 == std::string::npos ? std::string::npos : requestLine.find(' ', sp1 + 1);
		if (sp1 == std::string::npos || sp2 == std::string::npos)
		{
			failClient(index, 400, "malformed request line");
			return;
		}
		client.method = requestLine.substr(0, sp1);
		client.target = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);

		size_t contentLength = 0;
		size_t pos = lineEnd == std::string::npos ? headers.size() : lineEnd + 2;
		while (pos < headers.size())
		{
			size_t next = headers.find("\r\n", pos);
			std::string line = headers.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
			size_t colon = line.find(':');
			if (colon != std::string::npos)
			{
				std::string key = line.substr(0, colon);
				std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return (char) std::tolower(c); });
				std::string value = line.substr(colon + 1);
				size_t first = value.find_first_not_of(" \t");
				if (first != std::string::npos)
					value = value.substr(first);
				if (key == "content-length")
				{
					long long parsed = 0;
					if (!parseInt64(value, parsed) || parsed < 0)
					{
						failClient(index, 400, "invalid Content-Length");
						return;
					}
					contentLength = (size_t) parsed;
				}
				else if (key == "host")
					client.hostHeader = value;
				else if (key == "origin")
					client.originHeader = value;
				else if (key == "content-type")
					client.contentTypeHeader = value;
			}
			if (next == std::string::npos)
				break;
			pos = next + 2;
		}
		if (contentLength > maxBodyBytes)
		{
			failClient(index, 413, "request body too large");
			return;
		}

		auto toLower = [](std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char) std::tolower(c); });
			return text;
		};
		std::string hostValue = toLower(client.hostHeader);
		auto hostIsLoopback = [](const std::string &hostHeader) {
			if (hostHeader.empty())
				return false;
			std::string host = hostHeader;
			if (!host.empty() && host[0] == '[')
			{
				size_t end = host.find(']');
				if (end == std::string::npos)
					return false;
				host = host.substr(1, end - 1);
				if (end + 1 < hostHeader.size() && hostHeader[end + 1] == ':')
				{
					std::string port = hostHeader.substr(end + 2);
					if (port.empty() || port.find_first_not_of("0123456789") != std::string::npos)
						return false;
				}
				return host == "::1";
			}
			size_t colon = host.find(':');
			if (colon != std::string::npos)
			{
				std::string port = host.substr(colon + 1);
				if (port.empty() || port.find_first_not_of("0123456789") != std::string::npos)
					return false;
				host = host.substr(0, colon);
			}
			return host == "127.0.0.1" || host == "localhost";
		};
		bool isRemoteBind = host == "0.0.0.0";
		if (!isRemoteBind && !hostIsLoopback(hostValue))
		{
			failClient(index, 403, "invalid Host header");
			return;
		}
		if (!client.originHeader.empty())
		{
			std::string origin = toLower(client.originHeader);
			std::string scheme = "http://";
			if (origin.compare(0, scheme.size(), scheme) != 0)
			{
				failClient(index, 403, "cross-origin requests are not allowed");
				return;
			}
			std::string originHost = origin.substr(scheme.size());
			if (!hostIsLoopback(originHost) || originHost.find(':') == std::string::npos ||
				originHost.substr(originHost.find(':') + 1) != std::to_string(port))
			{
				failClient(index, 403, "cross-origin requests are not allowed");
				return;
			}
		}
		if (client.method == "POST")
		{
			std::string contentType = toLower(client.contentTypeHeader);
			if (contentType.compare(0, 16, "application/json") != 0)
			{
				failClient(index, 415, "POST requests must use application/json");
				return;
			}
		}
		else if (client.method != "GET")
		{
			failClient(index, 405, "method not allowed");
			return;
		}

		client.bodyStart = headerEnd + 4;
		client.contentLength = contentLength;
		client.headersDone = true;
	}

	bool readClient(size_t index)
	{
		Client &client = clients[index];
		char buffer[8192];
		for (;;)
		{
			ssize_t got = recv(client.fd, buffer, sizeof(buffer), 0);
			if (got > 0)
			{
				client.input.append(buffer, (size_t) got);
				if (!client.headersDone && client.input.size() > maxBodyBytes + 65536)
				{
					failClient(index, 413, "request headers too large");
					return true;
				}
				if (client.responding)
					continue;
				if (!client.headersDone)
				{
					size_t headerEnd = client.input.find("\r\n\r\n");
					if (headerEnd == std::string::npos)
						continue;
					parseHeaders(index);
					if (client.responding)
						return true;
				}
				if (client.headersDone && client.input.size() >= client.bodyStart + client.contentLength)
				{
					const int clientFd = client.fd;
					const std::string method = client.method;
					const std::string target = client.target;
					const std::string body = client.input.substr(client.bodyStart, client.contentLength);
					int status = 500;
					std::string responseBody;
					try
					{
						responseBody = owner->handleRequest(method, target, body, status);
					}
					catch (const std::exception &e)
					{
						status = exceptionStatus(e.what());
						responseBody = errorJson(e.what());
					}
					if (!running)
						return true;
					size_t currentIndex = clients.size();
					for (size_t i = 0; i < clients.size(); i++)
					{
						if (clients[i].fd == clientFd)
						{
							currentIndex = i;
							break;
						}
					}
					if (currentIndex == clients.size())
						return true;
					Client &current = clients[currentIndex];
					std::string response = "HTTP/1.1 " + std::to_string(status) + " " + statusText(status) +
						"\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: " +
						std::to_string(responseBody.size()) + "\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n\r\n" + responseBody;
					current.output = response;
					current.sent = 0;
					current.responding = true;
					current.input.clear();
					return true;
				}
			}
			else if (got == 0)
			{
				client.closeNow = true;
				return true;
			}
			else
			{
				if (errno == EAGAIN || errno == EWOULDBLOCK)
					return true;
				if (errno == EINTR)
					continue;
				client.closeNow = true;
				return true;
			}
		}
	}

	bool writeClient(size_t index)
	{
		Client &client = clients[index];
		while (client.sent < client.output.size())
		{
			ssize_t sent = send(client.fd, client.output.data() + client.sent, client.output.size() - client.sent, 0);
			if (sent > 0)
				client.sent += (size_t) sent;
			else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
				return true;
			else if (sent < 0 && errno == EINTR)
				continue;
			else
			{
				client.closeNow = true;
				return true;
			}
		}
		client.closeNow = true;
		return true;
	}
#else
	int port = 0;
	bool running = false;
	std::string host = "127.0.0.1";
#endif

	void pump()
	{
#if LOVEX_DEBUG_SERVER_SOCKETS
		if (!running)
			return;
		for (;;)
		{
			int fd = accept(listenFd, nullptr, nullptr);
			if (fd < 0)
				break;
			if ((int) clients.size() >= maxClients)
			{
				close(fd);
				continue;
			}
			setNonBlocking(fd);
			Client client;
			client.fd = fd;
			clients.push_back(std::move(client));
		}
		for (size_t i = 0; i < clients.size();)
		{
			if (!running)
				return;
			readClient(i);
			if (!running || i >= clients.size())
				return;
			if (clients[i].responding)
				writeClient(i);
			if (!running || i >= clients.size())
				return;
			if (clients[i].closeNow)
				closeClient(i);
			else
				i++;
		}
#endif
	}
};

DebugServer::DebugServer() : impl(new Impl())
{
	impl->owner = this;
}

DebugServer::~DebugServer()
{
	stop();
}

void DebugServer::start(const std::string &hostIn, int portIn, int maxClientsIn, size_t maxBodyBytesIn, bool quietIn)
{
#if !LOVEX_DEBUG_SERVER_SOCKETS
	(void) hostIn;
	(void) portIn;
	(void) maxClientsIn;
	(void) maxBodyBytesIn;
	(void) quietIn;
	throw love::Exception("lovex.debug.startServer is not available on the web");
#else
	if (impl->running)
		throw love::Exception("debug server is already running");
	if (hostIn != "127.0.0.1" && hostIn != "localhost" && hostIn != "0.0.0.0")
		throw love::Exception("debug server host must be '127.0.0.1', 'localhost' or '0.0.0.0'");
	if (portIn < 0 || portIn > 65535)
		throw love::Exception("debug server port must be between 0 and 65535");

	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		throw love::Exception("could not create debug server socket");
	int reuse = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
	Impl::setNonBlocking(fd);

	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons((uint16_t) portIn);
	std::string bindHost = hostIn == "localhost" ? "127.0.0.1" : hostIn;
	if (inet_pton(AF_INET, bindHost.c_str(), &address.sin_addr) != 1)
	{
		close(fd);
		throw love::Exception("invalid debug server host");
	}
	if (bind(fd, (sockaddr *) &address, sizeof(address)) != 0)
	{
		close(fd);
		throw love::Exception("could not bind debug server to %s:%d", bindHost.c_str(), portIn);
	}
	if (listen(fd, 16) != 0)
	{
		close(fd);
		throw love::Exception("could not listen on debug server socket");
	}
	socklen_t len = sizeof(address);
	getsockname(fd, (sockaddr *) &address, &len);
	impl->listenFd = fd;
	impl->port = ntohs(address.sin_port);
	impl->host = hostIn;
	impl->maxClients = maxClientsIn;
	impl->maxBodyBytes = maxBodyBytesIn;
	impl->quiet = quietIn;
	impl->running = true;
	impl->pump();
	if (!impl->quiet)
		debugLog(DebugLogLevel::Info, "debug server listening at " + getURL());
#endif
}

void DebugServer::stop()
{
#if LOVEX_DEBUG_SERVER_SOCKETS
	if (impl->running)
	{
		for (auto &client : impl->clients)
			if (client.fd >= 0)
				close(client.fd);
		impl->clients.clear();
		if (impl->listenFd >= 0)
			close(impl->listenFd);
		impl->listenFd = -1;
		impl->running = false;
	}
#endif
	DebugState &state = getDebugState(nullptr);
	state.servers.erase(std::remove_if(state.servers.begin(), state.servers.end(),
		[this](const std::shared_ptr<DebugServer> &server) { return server.get() == this; }), state.servers.end());
}

void DebugServer::update()
{
	auto self = shared_from_this();
	impl->pump();
}

bool DebugServer::isRunning() const
{
	return impl->running;
}

int DebugServer::getPort() const
{
	return impl->port;
}

std::string DebugServer::getURL() const
{
	std::string host = impl->host;
	if (host.empty() || host == "0.0.0.0")
		host = "127.0.0.1";
	return "http://" + host + ":" + std::to_string(impl->port) + "/";
}

std::string DebugServer::handleRequest(const std::string &method, const std::string &target, const std::string &body, int &statusOut)
{
	try
	{
		HttpResponse response = routeRequest(this, method, target, body);
		statusOut = response.status;
		return response.body;
	}
	catch (const std::exception &e)
	{
		statusOut = exceptionStatus(e.what());
		return errorJson(e.what());
	}
}

namespace
{

#if LOVEX_DEBUG_SERVER_SOCKETS
constexpr uint32_t SERVER_MAGIC = 0x44424756u;
#else
constexpr uint32_t SERVER_MAGIC = 0x44424756u;
#endif

struct ServerUser
{
	uint32_t magic = SERVER_MAGIC;
	std::shared_ptr<DebugServer> *server = nullptr;
};

ServerUser *checkServer(lua_State *L, int idx)
{
	ServerUser *user = static_cast<ServerUser *>(luaL_testudata(L, idx, "lovex.debug.Server"));
	if (user == nullptr)
		throw love::Exception("bad argument #%d (lovex.debug.Server expected)", idx);
	if (user->magic != SERVER_MAGIC || user->server == nullptr || !*user->server)
		throw love::Exception("invalid lovex.debug.Server");
	return user;
}

int serverGc(lua_State *L)
{
	ServerUser *user = static_cast<ServerUser *>(luaL_testudata(L, 1, "lovex.debug.Server"));
	if (user && user->magic == SERVER_MAGIC && user->server != nullptr)
	{
		if (*user->server)
			(*user->server)->stop();
		delete user->server;
		user->server = nullptr;
	}
	return 0;
}

int w_startServer(lua_State *L)
{
	int resultCount = 0;
	(void) getDebugState(L);
	luax_catchexcept(L, [&]() {
		std::string host = "127.0.0.1";
		int port = 0;
		int maxClients = 8;
		size_t maxBodyBytes = 1048576;
		bool quiet = false;
		bool allowRemote = false;
		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_istable(L, 1))
				throw love::Exception("startServer settings must be a table");
			static const char *allowed[] = {"host", "port", "maxClients", "maxBodyBytes", "quiet", "allowRemote"};
			int table = 1;
			lua_pushnil(L);
			while (lua_next(L, table) != 0)
			{
				if (lua_type(L, -2) != LUA_TSTRING)
				{
					lua_pop(L, 2);
					throw love::Exception("startServer settings keys must be strings");
				}
				std::string key = lua_tostring(L, -2);
				bool known = false;
				for (const char *name : allowed)
					if (key == name) known = true;
				if (!known)
				{
					lua_pop(L, 2);
					throw love::Exception("unknown startServer field '%s'", key.c_str());
				}
				lua_pop(L, 1);
			}
			lua_getfield(L, 1, "host");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					throw love::Exception("startServer host must be a string");
				}
				host = lua_tostring(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "port");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1))
				{
					lua_pop(L, 1);
					throw love::Exception("startServer port must be an integer");
				}
				lua_Integer value = lua_tointeger(L, -1);
				if (value < 0 || value > 65535)
				{
					lua_pop(L, 1);
					throw love::Exception("startServer port must be between 0 and 65535");
				}
				port = (int) value;
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "maxClients");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 || lua_tointeger(L, -1) > 64)
				{
					lua_pop(L, 1);
					throw love::Exception("startServer maxClients must be between 1 and 64");
				}
				maxClients = (int) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "maxBodyBytes");
			if (!lua_isnil(L, -1))
			{
				if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 || lua_tointeger(L, -1) > 100000000)
				{
					lua_pop(L, 1);
					throw love::Exception("startServer maxBodyBytes must be a positive integer");
				}
				maxBodyBytes = (size_t) lua_tointeger(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "quiet");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TBOOLEAN)
				{
					lua_pop(L, 1);
					throw love::Exception("startServer quiet must be a boolean");
				}
				quiet = lua_toboolean(L, -1) != 0;
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "allowRemote");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TBOOLEAN)
				{
					lua_pop(L, 1);
					throw love::Exception("startServer allowRemote must be a boolean");
				}
				allowRemote = lua_toboolean(L, -1) != 0;
			}
			lua_pop(L, 1);
		}
		if (host == "0.0.0.0" && !allowRemote)
			throw love::Exception("debug server host '0.0.0.0' requires allowRemote = true");

		std::shared_ptr<DebugServer> server = std::make_shared<DebugServer>();
		server->start(host, port, maxClients, maxBodyBytes, quiet);
		DebugState &state = getDebugState(L);
		state.servers.push_back(server);
		ServerUser *user = static_cast<ServerUser *>(lua_newuserdatauv(L, sizeof(ServerUser), 0));
		user->magic = SERVER_MAGIC;
		user->server = new std::shared_ptr<DebugServer>(server);
		luaL_setmetatable(L, "lovex.debug.Server");
		resultCount = 1;
	});
	return resultCount;
}

int w_Server_getURL(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		std::string url = (*checkServer(L, 1)->server)->getURL();
		lua_pushlstring(L, url.data(), url.size());
		resultCount = 1;
	});
	return resultCount;
}

int w_Server_getPort(lua_State *L)
{
	lua_pushinteger(L, (*checkServer(L, 1)->server)->getPort());
	return 1;
}

int w_Server_isRunning(lua_State *L)
{
	lua_pushboolean(L, (*checkServer(L, 1)->server)->isRunning() ? 1 : 0);
	return 1;
}

int w_Server_stop(lua_State *L)
{
	(*checkServer(L, 1)->server)->stop();
	return 0;
}

} // namespace

void registerDebugServerLua(lua_State *L, int moduleIndex)
{
	moduleIndex = lua_absindex(L, moduleIndex);
	if (luaL_newmetatable(L, "lovex.debug.Server"))
	{
		lua_pushcfunction(L, serverGc);
		lua_setfield(L, -2, "__gc");
		lua_newtable(L);
		lua_pushcfunction(L, w_Server_getURL);
		lua_setfield(L, -2, "getURL");
		lua_pushcfunction(L, w_Server_getPort);
		lua_setfield(L, -2, "getPort");
		lua_pushcfunction(L, w_Server_isRunning);
		lua_setfield(L, -2, "isRunning");
		lua_pushcfunction(L, w_Server_stop);
		lua_setfield(L, -2, "stop");
		lua_setfield(L, -2, "__index");
	}
	lua_pop(L, 1);
	lua_pushcfunction(L, w_startServer);
	lua_setfield(L, moduleIndex, "startServer");
}

} // lovex
} // love
