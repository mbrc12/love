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

#include "DebugValue.h"

#include "common/Exception.h"

// RapidJSON
#include "rapidjson/document.h"
#include "rapidjson/error/en.h"
#include "rapidjson/prettywriter.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

// STD
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <set>
#include <sstream>

namespace love
{
namespace lovex
{

namespace
{

std::string numberToString(double value)
{
	if (std::isnan(value))
		return "nan";
	if (std::isinf(value))
		return value < 0 ? "-inf" : "inf";
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.17g", value);
	return buffer;
}

std::string truncateString(const std::string &value, int maxString)
{
	if (maxString <= 0 || (int) value.size() <= maxString)
		return value;
	size_t limit = (size_t) maxString;
	// Do not cut a UTF-8 sequence in half when possible.
	while (limit > 0 && ((unsigned char) value[limit] & 0xC0) == 0x80)
		limit--;
	return value.substr(0, limit) + "...";
}

bool tableLookupRaw(lua_State *L, int idx, const char *key)
{
	idx = lua_absindex(L, idx);
	lua_pushstring(L, key);
	lua_rawget(L, idx);
	return !lua_isnil(L, -1);
}

bool isTostringMetamethod(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	if (!lua_getmetatable(L, idx))
		return false;
	lua_pushliteral(L, "__tostring");
	lua_rawget(L, -2);
	bool result = lua_isfunction(L, -1) != 0;
	lua_pop(L, 2);
	return result;
}

int luaSafeTostring(lua_State *L)
{
	luaL_tolstring(L, 1, nullptr);
	return 1;
}

std::string safeTostring(lua_State *L, int idx)
{
	idx = lua_absindex(L, idx);
	if (!lua_checkstack(L, 4))
		return "<stack overflow>";
	lua_pushcfunction(L, luaSafeTostring);
	lua_pushvalue(L, idx);
	if (lua_pcall(L, 1, 1, 0) != LUA_OK)
	{
		lua_pop(L, 1);
		return "<!!error in __tostring metamethod!!>";
	}
	std::string result = "<value>";
	if (lua_type(L, -1) == LUA_TSTRING)
	{
		size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		result.assign(text, length);
	}
	lua_pop(L, 1);
	return result;
}

std::string keyToString(lua_State *L, int idx, int maxString)
{
	idx = lua_absindex(L, idx);
	std::string result;
	switch (lua_type(L, idx))
	{
		case LUA_TSTRING:
		{
			size_t length = 0;
			const char *text = lua_tolstring(L, idx, &length);
			result.assign(text, length);
			break;
		}
		case LUA_TNUMBER:
			if (lua_isinteger(L, idx))
				result = "number:" + std::to_string((long long) lua_tointeger(L, idx));
			else
				result = "number:" + numberToString(lua_tonumber(L, idx));
			break;
		case LUA_TBOOLEAN:
			result = std::string("boolean:") + (lua_toboolean(L, idx) ? "true" : "false");
			break;
		default:
			result = "value:" + safeTostring(L, idx);
			break;
	}
	return truncateString(result, maxString);
}

struct LuaConvertState
{
	const DebugSerializeOptions &options;
	std::vector<const void *> active;
	std::vector<int> depth;
};

DebugValue convertLuaValue(lua_State *L, int idx, LuaConvertState &state)
{
	idx = lua_absindex(L, idx);
	if (!lua_checkstack(L, 6))
		throw love::Exception("Lua stack is too full to inspect debug values");
	int type = lua_type(L, idx);

	switch (type)
	{
		case LUA_TNIL:
			return DebugValue::makeNull();
		case LUA_TBOOLEAN:
			return DebugValue::makeBoolean(lua_toboolean(L, idx) != 0);
		case LUA_TNUMBER:
			return DebugValue::makeNumber(lua_tonumber(L, idx));
		case LUA_TSTRING:
		{
			size_t length = 0;
			const char *text = lua_tolstring(L, idx, &length);
			return DebugValue::makeString(truncateString(std::string(text, length), state.options.maxString));
		}
		case LUA_TTABLE:
		{
			int depth = state.depth.empty() ? 0 : state.depth.back();
			const void *ptr = lua_topointer(L, idx);
			if (std::find(state.active.begin(), state.active.end(), ptr) != state.active.end())
				return DebugValue::makeString("<cycle>");
			if (depth >= state.options.depth)
				return DebugValue::makeString("<max depth>");

			if (isTostringMetamethod(L, idx))
				return DebugValue::makeString(truncateString(safeTostring(L, idx), state.options.maxString));

			state.active.push_back(ptr);
			state.depth.push_back(depth + 1);

			struct Pair
			{
				int keyType = LUA_TNIL;
				lua_Integer integerKey = 0;
				std::string key;
				DebugValue value;
				bool isIndex = false;
			};

			std::vector<Pair> pairs;
			bool truncated = false;
			bool allArray = true;
			int count = 0;
			lua_pushnil(L);
			while (lua_next(L, idx) != 0)
			{
				if (count >= state.options.maxItems)
				{
					truncated = true;
					lua_pop(L, 2);
					break;
				}
				Pair pair;
				if (lua_isinteger(L, -2))
				{
					lua_Integer key = lua_tointeger(L, -2);
					if (key >= 1)
					{
						pair.isIndex = true;
						pair.integerKey = key;
					}
					else
						allArray = false;
				}
				else
					allArray = false;

				pair.keyType = lua_type(L, -2);
				pair.key = keyToString(L, -2, state.options.maxString);
				pair.value = convertLuaValue(L, -1, state);
				pairs.push_back(std::move(pair));
				count++;
				lua_pop(L, 1);
			}

			state.depth.pop_back();
			state.active.pop_back();

			// Empty tables are objects. This keeps `{}` stable for state tables.
			if (!pairs.empty() && allArray)
			{
				bool contiguous = true;
				std::vector<lua_Integer> keys;
				keys.reserve(pairs.size());
				for (const Pair &pair : pairs)
				{
					if (!pair.isIndex)
					{
						contiguous = false;
						break;
					}
					keys.push_back(pair.integerKey);
				}
				if (contiguous)
				{
					std::sort(keys.begin(), keys.end());
					for (size_t i = 0; i < keys.size(); i++)
					{
						if (keys[i] != (lua_Integer) i + 1)
						{
							contiguous = false;
							break;
						}
					}
				}

				if (contiguous)
				{
					std::vector<size_t> order(pairs.size());
					for (size_t i = 0; i < order.size(); i++)
						order[i] = i;
					std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
						return pairs[a].integerKey < pairs[b].integerKey;
					});
					DebugValue result = DebugValue::makeArray();
					result.array.reserve(pairs.size() + (truncated ? 1 : 0));
					for (size_t index : order)
						result.array.push_back(std::move(pairs[index].value));
					if (truncated)
						result.array.push_back(DebugValue::makeString("<truncated>"));
					return result;
				}
			}

			DebugValue result = DebugValue::makeObject();
			result.object.reserve(pairs.size() + (truncated ? 1 : 0));
			for (Pair &pair : pairs)
				result.object.emplace_back(std::move(pair.key), std::move(pair.value));
			std::sort(result.object.begin(), result.object.end(), [](const auto &a, const auto &b) {
				return a.first < b.first;
			});
			if (truncated)
				result.object.emplace_back("<truncated>", DebugValue::makeString("<truncated>"));
			return result;
		}
		default:
			return DebugValue::makeString(truncateString(safeTostring(L, idx), state.options.maxString));
	}
}

bool parsePathIndex(const std::string &token, size_t &out)
{
	if (token.empty())
		return false;
	size_t value = 0;
	const size_t maxValue = static_cast<size_t>(-1);
	for (char c : token)
	{
		if (c < '0' || c > '9')
			return false;
		size_t digit = static_cast<size_t>(c - '0');
		if (value > (maxValue - digit) / 10)
			return false;
		value = value * 10 + digit;
	}
	out = value;
	return true;
}

const DebugValue *lookupPathValue(const DebugValue &value, const std::string &path, std::string &error)
{
	if (path.empty())
		return &value;

	const DebugValue *current = &value;
	size_t i = 0;
	while (i < path.size())
	{
		if (path[i] == '.')
		{
			i++;
			if (i >= path.size())
			{
				error = "path ends with '.'";
				return nullptr;
			}
			continue;
		}

		bool bracket = path[i] == '[';
		if (bracket)
		{
			size_t end = path.find(']', i + 1);
			if (end == std::string::npos)
			{
				error = "path has an unclosed '['";
				return nullptr;
			}
			std::string token = path.substr(i + 1, end - i - 1);
			if (token.empty())
			{
				error = "path has an empty index";
				return nullptr;
			}
			for (char c : token)
			{
				if (c < '0' || c > '9')
				{
					error = "path index must be a positive integer";
					return nullptr;
				}
			}
			size_t index = 0;
			if (!parsePathIndex(token, index) || index < 1 || current->kind != DebugKind::Array || index > current->array.size())
			{
				error = "path index out of range";
				return nullptr;
			}
			current = &current->array[index - 1];
			i = end + 1;
		}
		else
		{
			size_t start = i;
			while (i < path.size() && path[i] != '.' && path[i] != '[')
				i++;
			std::string key = path.substr(start, i - start);
			if (key.empty())
			{
				error = "path has an empty key";
				return nullptr;
			}
			if (current->kind == DebugKind::Object)
			{
				const DebugValue *next = current->find(key);
				if (next == nullptr)
				{
					error = "path key '" + key + "' not found";
					return nullptr;
				}
				current = next;
			}
			else if (current->kind == DebugKind::Array)
			{
				bool numeric = !key.empty();
				for (char c : key)
				{
					if (c < '0' || c > '9')
					{
						numeric = false;
						break;
					}
				}
				if (!numeric)
				{
					error = "cannot use key '" + key + "' on an array";
					return nullptr;
				}
				size_t index = 0;
				if (!parsePathIndex(key, index) || index < 1 || index > current->array.size())
				{
					error = "path index out of range";
					return nullptr;
				}
				current = &current->array[index - 1];
			}
			else
			{
				error = "cannot descend into a scalar value";
				return nullptr;
			}
		}

		if (i < path.size() && path[i] != '.' && path[i] != '[')
		{
			error = "path needs '.' or '[' between components";
			return nullptr;
		}
	}

	return current;
}

void diffRecursive(const DebugValue &before, const DebugValue &after, const std::string &path, std::vector<DebugDiffEntry> &out)
{
	if (debugValuesEqual(before, after))
		return;

	if (before.kind == DebugKind::Object && after.kind == DebugKind::Object)
	{
		std::set<std::string> keys;
		for (const auto &entry : before.object)
			keys.insert(entry.first);
		for (const auto &entry : after.object)
			keys.insert(entry.first);

		for (const std::string &key : keys)
		{
			const DebugValue *a = before.find(key);
			const DebugValue *b = after.find(key);
			std::string childPath = path.empty() ? key : path + "." + key;
			if (a == nullptr)
			{
				DebugDiffEntry entry;
				entry.path = childPath;
				entry.kind = "added";
				entry.hasAfter = true;
				entry.after = *b;
				out.push_back(std::move(entry));
			}
			else if (b == nullptr)
			{
				DebugDiffEntry entry;
				entry.path = childPath;
				entry.kind = "removed";
				entry.hasBefore = true;
				entry.before = *a;
				out.push_back(std::move(entry));
			}
			else
				diffRecursive(*a, *b, childPath, out);
		}
		return;
	}

	if (before.kind == DebugKind::Array && after.kind == DebugKind::Array)
	{
		size_t maxSize = std::max(before.array.size(), after.array.size());
		for (size_t i = 0; i < maxSize; i++)
		{
			std::string childPath = path + "[" + std::to_string(i + 1) + "]";
			if (i >= before.array.size())
			{
				DebugDiffEntry entry;
				entry.path = childPath;
				entry.kind = "added";
				entry.hasAfter = true;
				entry.after = after.array[i];
				out.push_back(std::move(entry));
			}
			else if (i >= after.array.size())
			{
				DebugDiffEntry entry;
				entry.path = childPath;
				entry.kind = "removed";
				entry.hasBefore = true;
				entry.before = before.array[i];
				out.push_back(std::move(entry));
			}
			else
				diffRecursive(before.array[i], after.array[i], childPath, out);
		}
		return;
	}

	DebugDiffEntry entry;
	entry.path = path;
	entry.kind = "changed";
	entry.hasBefore = true;
	entry.hasAfter = true;
	entry.before = before;
	entry.after = after;
	out.push_back(std::move(entry));
}

} // namespace

DebugValue DebugValue::makeNull()
{
	return DebugValue();
}

DebugValue DebugValue::makeBoolean(bool value)
{
	DebugValue result;
	result.kind = DebugKind::Boolean;
	result.boolean = value;
	return result;
}

DebugValue DebugValue::makeNumber(double value)
{
	DebugValue result;
	result.kind = DebugKind::Number;
	result.number = value;
	return result;
}

DebugValue DebugValue::makeString(const std::string &value)
{
	DebugValue result;
	result.kind = DebugKind::String;
	result.string = value;
	return result;
}

DebugValue DebugValue::makeArray()
{
	DebugValue result;
	result.kind = DebugKind::Array;
	return result;
}

DebugValue DebugValue::makeObject()
{
	DebugValue result;
	result.kind = DebugKind::Object;
	return result;
}

const DebugValue *DebugValue::find(const std::string &key) const
{
	for (const auto &entry : object)
	{
		if (entry.first == key)
			return &entry.second;
	}
	return nullptr;
}

DebugValue *DebugValue::findMutable(const std::string &key)
{
	for (auto &entry : object)
	{
		if (entry.first == key)
			return &entry.second;
	}
	return nullptr;
}

void DebugValue::setField(const std::string &key, DebugValue value)
{
	if (kind != DebugKind::Object)
	{
		kind = DebugKind::Object;
		object.clear();
	}
	for (auto &entry : object)
	{
		if (entry.first == key)
		{
			entry.second = std::move(value);
			return;
		}
	}
	object.emplace_back(key, std::move(value));
	std::sort(object.begin(), object.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
}

DebugValue debugValueFromLua(lua_State *L, int idx, const DebugSerializeOptions &options)
{
	LuaConvertState state{options, {}, {}};
	return convertLuaValue(L, idx, state);
}

void pushDebugValue(lua_State *L, const DebugValue &value)
{
	if (!lua_checkstack(L, 4))
		throw love::Exception("Lua stack is too full to push debug value");
	switch (value.kind)
	{
		case DebugKind::Null:
			lua_pushnil(L);
			break;
		case DebugKind::Boolean:
			lua_pushboolean(L, value.boolean ? 1 : 0);
			break;
		case DebugKind::Number:
			lua_pushnumber(L, value.number);
			break;
		case DebugKind::String:
			lua_pushlstring(L, value.string.data(), value.string.size());
			break;
		case DebugKind::Array:
			lua_createtable(L, (int) value.array.size(), 0);
			for (size_t i = 0; i < value.array.size(); i++)
			{
				pushDebugValue(L, value.array[i]);
				lua_rawseti(L, -2, (lua_Integer) i + 1);
			}
			break;
		case DebugKind::Object:
			lua_createtable(L, 0, (int) value.object.size());
			for (const auto &entry : value.object)
			{
				lua_pushlstring(L, entry.first.data(), entry.first.size());
				pushDebugValue(L, entry.second);
				lua_rawset(L, -3);
			}
			break;
	}
}

void pushDebugValueTable(lua_State *L, const DebugValue &value)
{
	pushDebugValue(L, value);
}

std::string debugStringEscape(const std::string &value)
{
	std::string out = "\"";
	for (unsigned char c : value)
	{
		switch (c)
		{
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			case '\b': out += "\\b"; break;
			case '\f': out += "\\f"; break;
			default:
				if (c < 0x20)
				{
					char buffer[8];
					snprintf(buffer, sizeof(buffer), "\\x%02x", c);
					out += buffer;
				}
				else
					out.push_back((char) c);
				break;
		}
	}
	out += "\"";
	return out;
}

namespace
{

void prettyRecursive(const DebugValue &value, int depth, int maxDepth, int maxItems, int maxString, bool sorted, bool compact, std::string &out)
{
	switch (value.kind)
	{
		case DebugKind::Null:
			out += "nil";
			break;
		case DebugKind::Boolean:
			out += value.boolean ? "true" : "false";
			break;
		case DebugKind::Number:
			out += numberToString(value.number);
			break;
		case DebugKind::String:
			out += debugStringEscape(truncateString(value.string, maxString));
			break;
		case DebugKind::Array:
		case DebugKind::Object:
		{
			const bool isArray = value.kind == DebugKind::Array;
			size_t count = isArray ? value.array.size() : value.object.size();
			if (depth >= maxDepth && count > 0)
			{
				out += isArray ? "{...}" : "{...}";
				break;
			}
			out += "{";
			size_t limit = std::min<size_t>(count, (size_t) std::max(0, maxItems));
			std::vector<size_t> order;
			size_t sortedCount = count;
			if (sorted && !isArray)
			{
				order.resize(sortedCount);
				for (size_t i = 0; i < sortedCount; i++)
					order[i] = i;
				std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
					return value.object[a].first < value.object[b].first;
				});
			}
			for (size_t n = 0; n < limit; n++)
			{
				if (n > 0)
					out += compact ? "," : ", ";
				if (isArray)
				{
					prettyRecursive(value.array[n], depth + 1, maxDepth, maxItems, maxString, sorted, compact, out);
				}
				else
				{
					size_t index = sorted ? order[n] : n;
					out += debugStringEscape(value.object[index].first);
					out += " = ";
					prettyRecursive(value.object[index].second, depth + 1, maxDepth, maxItems, maxString, sorted, compact, out);
				}
			}
			if (count > limit)
			{
				if (limit > 0)
					out += compact ? "," : ", ";
				out += "...";
			}
			out += "}";
			break;
		}
	}
}

} // namespace

std::string prettyDebugValue(const DebugValue &value, int maxDepth, int maxItems, int maxString, bool sorted, bool compact)
{
	std::string out;
	prettyRecursive(value, 0, maxDepth, maxItems, maxString, sorted, compact, out);
	return out;
}

std::string jsonDebugValue(const DebugValue &value)
{
	rapidjson::StringBuffer buffer;
	rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);

	std::function<void(const DebugValue &)> write;
	write = [&](const DebugValue &v) {
		switch (v.kind)
		{
			case DebugKind::Null:
				writer.Null();
				break;
			case DebugKind::Boolean:
				writer.Bool(v.boolean);
				break;
			case DebugKind::Number:
				if (!std::isfinite(v.number))
				{
					std::string text = numberToString(v.number);
					writer.String(text.data(), (rapidjson::SizeType) text.size());
				}
				else
				{
					if (std::floor(v.number) == v.number && v.number >= -9007199254740992.0 && v.number <= 9007199254740992.0)
						writer.Int64((int64_t) v.number);
					else
						writer.Double(v.number);
				}
				break;
			case DebugKind::String:
				writer.String(v.string.data(), (rapidjson::SizeType) v.string.size());
				break;
			case DebugKind::Array:
				writer.StartArray();
				for (const DebugValue &child : v.array)
					write(child);
				writer.EndArray();
				break;
			case DebugKind::Object:
				writer.StartObject();
				for (const auto &entry : v.object)
				{
					writer.Key(entry.first.data(), (rapidjson::SizeType) entry.first.size());
					write(entry.second);
				}
				writer.EndObject();
				break;
		}
	};
	write(value);
	return std::string(buffer.GetString(), buffer.GetSize());
}

bool parseJsonDebugValue(const std::string &text, DebugValue &out, std::string &error)
{
	rapidjson::Document document;
	document.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(text.data(), text.size());
	if (document.HasParseError())
	{
		error = std::string("invalid JSON: ") + rapidjson::GetParseError_En(document.GetParseError());
		return false;
	}

	std::function<bool(const rapidjson::Value &, DebugValue &, int)> convert;
	convert = [&](const rapidjson::Value &node, DebugValue &target, int depth) -> bool {
		if (depth > 512)
		{
			error = "JSON is nested too deeply";
			return false;
		}
		if (node.IsNull())
			target = DebugValue::makeNull();
		else if (node.IsBool())
			target = DebugValue::makeBoolean(node.GetBool());
		else if (node.IsNumber())
		{
			if (node.IsInt64())
				target = DebugValue::makeNumber((double) node.GetInt64());
			else if (node.IsUint64())
				target = DebugValue::makeNumber((double) node.GetUint64());
			else
				target = DebugValue::makeNumber(node.GetDouble());
		}
		else if (node.IsString())
			target = DebugValue::makeString(std::string(node.GetString(), node.GetStringLength()));
		else if (node.IsArray())
		{
			target = DebugValue::makeArray();
			target.array.resize(node.Size());
			for (rapidjson::SizeType i = 0; i < node.Size(); i++)
			{
				if (!convert(node[i], target.array[i], depth + 1))
					return false;
			}
		}
		else if (node.IsObject())
		{
			target = DebugValue::makeObject();
			target.object.reserve(node.MemberCount());
			for (auto it = node.MemberBegin(); it != node.MemberEnd(); ++it)
			{
				DebugValue child;
				if (!convert(it->value, child, depth + 1))
					return false;
				target.object.emplace_back(std::string(it->name.GetString(), it->name.GetStringLength()), std::move(child));
			}
			std::sort(target.object.begin(), target.object.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
		}
		return true;
	};

	if (!convert(document, out, 0))
		return false;
	return true;
}

bool debugValuesEqual(const DebugValue &a, const DebugValue &b)
{
	if (a.kind != b.kind)
		return false;
	switch (a.kind)
	{
		case DebugKind::Null: return true;
		case DebugKind::Boolean: return a.boolean == b.boolean;
		case DebugKind::Number: return a.number == b.number;
		case DebugKind::String: return a.string == b.string;
		case DebugKind::Array:
			if (a.array.size() != b.array.size())
				return false;
			for (size_t i = 0; i < a.array.size(); i++)
				if (!debugValuesEqual(a.array[i], b.array[i]))
					return false;
			return true;
		case DebugKind::Object:
			if (a.object.size() != b.object.size())
				return false;
			for (const auto &entry : a.object)
			{
				const DebugValue *other = b.find(entry.first);
				if (other == nullptr || !debugValuesEqual(entry.second, *other))
					return false;
			}
			return true;
	}
	return false;
}

bool lookupDebugPath(const DebugValue &root, const std::string &path, const DebugValue *&out, std::string &error)
{
	const DebugValue *value = lookupPathValue(root, path, error);
	if (value == nullptr)
		return false;
	out = value;
	return true;
}

std::vector<DebugDiffEntry> diffDebugValues(const DebugValue &before, const DebugValue &after)
{
	std::vector<DebugDiffEntry> result;
	diffRecursive(before, after, "", result);
	return result;
}

} // lovex
} // love
