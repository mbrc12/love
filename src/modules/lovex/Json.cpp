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

#include "wrap_Json.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "common/runtime.h"
#include "filesystem/Filesystem.h"
#include "filesystem/FileData.h"

// RapidJSON
#include "rapidjson/document.h"
#include "rapidjson/error/en.h"
#include "rapidjson/prettywriter.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

// STD
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr uint32_t NULL_MAGIC = 0x4e756c6cu;
constexpr int MARKER_ARRAY = 1;
constexpr int MARKER_OBJECT = 2;
constexpr int MAX_NESTING = 512;

char NULL_REGISTRY_KEY = 0;
char NULL_METATABLE_KEY = 0;
char MARKERS_REGISTRY_KEY = 0;

struct JsonNull
{
	uint32_t magic;
};

struct EncodeOptions
{
	bool pretty = false;
	unsigned indent = 2;
	bool sortKeys = true;
};

struct EncodeState
{
	bool sortKeys = true;
	std::vector<const void *> activeTables;
};

bool isNullValue(lua_State *L, int idx)
{
	void *mem = lua_touserdata(L, idx);
	if (mem == nullptr || lua_rawlen(L, idx) != sizeof(JsonNull))
		return false;
	return static_cast<JsonNull *>(mem)->magic == NULL_MAGIC;
}

int jsonNullToString(lua_State *L)
{
	lua_pushliteral(L, "null");
	return 1;
}

void createNullMetatable(lua_State *L)
{
	luaL_newmetatable(L, "lovex.JsonNull");
	lua_pushcfunction(L, jsonNullToString);
	lua_setfield(L, -2, "__tostring");
	lua_pushstring(L, "lovex.JsonNull");
	lua_setfield(L, -2, "__name");
	lua_pushvalue(L, -1);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &NULL_METATABLE_KEY);
	lua_pop(L, 1);
}

void pushNull(lua_State *L)
{
	lua_rawgetp(L, LUA_REGISTRYINDEX, &NULL_REGISTRY_KEY);
	if (!lua_isnil(L, -1))
		return;

	lua_pop(L, 1);
	lua_rawgetp(L, LUA_REGISTRYINDEX, &NULL_METATABLE_KEY);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		createNullMetatable(L);
		lua_rawgetp(L, LUA_REGISTRYINDEX, &NULL_METATABLE_KEY);
	}

	void *mem = lua_newuserdatauv(L, sizeof(JsonNull), 0);
	static_cast<JsonNull *>(mem)->magic = NULL_MAGIC;
	lua_insert(L, -2);
	lua_setmetatable(L, -2);

	lua_pushvalue(L, -1);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &NULL_REGISTRY_KEY);
}

void createMarkers(lua_State *L)
{
	lua_newtable(L);
	lua_newtable(L);
	lua_pushliteral(L, "k");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &MARKERS_REGISTRY_KEY);
}

void pushMarkers(lua_State *L)
{
	lua_rawgetp(L, LUA_REGISTRYINDEX, &MARKERS_REGISTRY_KEY);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		createMarkers(L);
		lua_rawgetp(L, LUA_REGISTRYINDEX, &MARKERS_REGISTRY_KEY);
	}
}

void markTable(lua_State *L, int tableIndex, int kind)
{
	tableIndex = lua_absindex(L, tableIndex);
	pushMarkers(L);
	lua_pushvalue(L, tableIndex);
	lua_pushinteger(L, kind);
	lua_rawset(L, -3);
	lua_pop(L, 1);
}

int getTableMarker(lua_State *L, int tableIndex)
{
	tableIndex = lua_absindex(L, tableIndex);
	pushMarkers(L);
	lua_pushvalue(L, tableIndex);
	lua_rawget(L, -2);
	int kind = 0;
	if (lua_isinteger(L, -1))
		kind = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 2);
	return kind;
}

bool isValidUtf8(const char *s, size_t len)
{
	const unsigned char *p = reinterpret_cast<const unsigned char *>(s);
	const unsigned char *end = p + len;

	while (p < end)
	{
		while (static_cast<size_t>(end - p) >= 8)
		{
			uint64_t word = 0;
			std::memcpy(&word, p, sizeof(word));
			if ((word & 0x8080808080808080ULL) != 0)
				break;
			p += 8;
		}
		if (p >= end)
			break;

		unsigned char c = *p++;
		if (c < 0x80)
			continue;

		size_t extra = 0;
		uint32_t code = 0;

		if ((c & 0xe0) == 0xc0)
		{
			extra = 1;
			code = c & 0x1f;
			if (code == 0)
				return false;
		}
		else if ((c & 0xf0) == 0xe0)
		{
			extra = 2;
			code = c & 0x0f;
		}
		else if ((c & 0xf8) == 0xf0)
		{
			extra = 3;
			code = c & 0x07;
			if (code > 4)
				return false;
		}
		else
		{
			return false;
		}

		if (static_cast<size_t>(end - p) < extra)
			return false;

		for (size_t i = 0; i < extra; i++)
		{
			unsigned char next = *p++;
			if ((next & 0xc0) != 0x80)
				return false;
			code = (code << 6) | (next & 0x3f);
		}

		if (extra == 1 && code < 0x80)
			return false;
		if (extra == 2 && code < 0x800)
			return false;
		if (extra == 3 && code < 0x10000)
			return false;
		if (code > 0x10ffff)
			return false;
		if (code >= 0xd800 && code <= 0xdfff)
			return false;
	}

	return true;
}

void pushDecodedScalar(lua_State *L, const rapidjson::Value &value)
{
	if (value.IsNull())
	{
		pushNull(L);
	}
	else if (value.IsBool())
	{
		lua_pushboolean(L, value.GetBool() ? 1 : 0);
	}
	else if (value.IsInt64())
	{
		int64_t v = value.GetInt64();
		if (v >= static_cast<int64_t>(std::numeric_limits<lua_Integer>::min()) &&
			v <= static_cast<int64_t>(std::numeric_limits<lua_Integer>::max()))
			lua_pushinteger(L, static_cast<lua_Integer>(v));
		else
			lua_pushnumber(L, static_cast<double>(v));
	}
	else if (value.IsUint64())
	{
		uint64_t u = value.GetUint64();
		if (u <= static_cast<uint64_t>(std::numeric_limits<lua_Integer>::max()))
			lua_pushinteger(L, static_cast<lua_Integer>(u));
		else
			lua_pushnumber(L, static_cast<double>(u));
	}
	else if (value.IsDouble())
	{
		lua_pushnumber(L, value.GetDouble());
	}
	else if (value.IsString())
	{
		lua_pushlstring(L, value.GetString(), value.GetStringLength());
	}
	else
	{
		throw love::Exception("unexpected JSON container where a value was expected");
	}
}

int createDecodedTable(lua_State *L, const rapidjson::Value &value)
{
	bool isArray = value.IsArray();
	rapidjson::SizeType count = isArray ? value.Size() : value.MemberCount();
	int arrayHint = isArray && count <= static_cast<rapidjson::SizeType>(INT32_MAX) ? static_cast<int>(count) : 0;
	int objectHint = !isArray && count <= static_cast<rapidjson::SizeType>(INT32_MAX) ? static_cast<int>(count) : 0;
	int table = lua_gettop(L) + 1;
	lua_createtable(L, arrayHint, objectHint);
	if (count == 0)
		markTable(L, table, isArray ? MARKER_ARRAY : MARKER_OBJECT);
	return table;
}

struct DecodeFrame
{
	const rapidjson::Value *node = nullptr;
	rapidjson::SizeType next = 0;
	int table = 0;
	int parentTable = -1;
	bool parentIsArray = false;
	rapidjson::SizeType parentSlot = 0;
	const char *parentKey = nullptr;
	size_t parentKeyLength = 0;
};

struct DecodeFrameScope
{
	std::vector<DecodeFrame> &frames;
	explicit DecodeFrameScope(std::vector<DecodeFrame> &f) : frames(f) { frames.clear(); }
	~DecodeFrameScope() { frames.clear(); }
};

// Iterative conversion avoids deep C++ recursion on the web build, where the wasm
// stack is much smaller than the desktop stack.
void pushDecodedDocument(lua_State *L, const rapidjson::Value &root)
{
	if (!lua_checkstack(L, 16))
		throw love::Exception("Lua stack is too full to decode JSON");

	if (!root.IsArray() && !root.IsObject())
	{
		pushDecodedScalar(L, root);
		return;
	}

	std::vector<DecodeFrame> frameStorage;
	DecodeFrameScope frameScope(frameStorage);
	std::vector<DecodeFrame> &frames = frameStorage;
	frames.reserve(32);

	DecodeFrame rootFrame;
	rootFrame.node = &root;
	rootFrame.table = createDecodedTable(L, root);
	frames.push_back(std::move(rootFrame));

	while (!frames.empty())
	{
		// Check as depth grows instead of reserving the maximum stack up front.
		if (!lua_checkstack(L, 8))
			throw love::Exception("Lua stack is too full to decode JSON");

		DecodeFrame &frame = frames.back();
		bool isArray = frame.node->IsArray();
		rapidjson::SizeType count = isArray ? frame.node->Size() : frame.node->MemberCount();

		if (frame.next < count)
		{
			rapidjson::SizeType slot = frame.next++;
			const rapidjson::Value *child = nullptr;
			const char *keyText = nullptr;
			size_t keyLength = 0;

			if (isArray)
			{
				child = &((*frame.node)[slot]);
			}
			else
			{
				const auto &member = *(frame.node->MemberBegin() + slot);
				child = &member.value;
				keyText = member.name.GetString();
				keyLength = member.name.GetStringLength();
			}

			if (child->IsArray() || child->IsObject())
			{
				if (frames.size() >= static_cast<size_t>(MAX_NESTING))
					throw love::Exception("JSON nesting is too deep (maximum %d)", MAX_NESTING);

				DecodeFrame childFrame;
				childFrame.node = child;
				childFrame.table = createDecodedTable(L, *child);
				childFrame.parentTable = frame.table;
				childFrame.parentIsArray = isArray;
				childFrame.parentSlot = slot;
				if (!isArray)
				{
					childFrame.parentKey = keyText;
					childFrame.parentKeyLength = keyLength;
				}
				frames.push_back(std::move(childFrame));
			}
			else if (isArray)
			{
				pushDecodedScalar(L, *child);
				lua_rawseti(L, frame.table, static_cast<lua_Integer>(slot) + 1);
			}
			else
			{
				lua_pushlstring(L, keyText, keyLength);
				pushDecodedScalar(L, *child);
				lua_rawset(L, frame.table);
			}
			continue;
		}

		DecodeFrame finished = std::move(frames.back());
		frames.pop_back();

		if (frames.empty())
			break;

		if (finished.parentIsArray)
		{
			lua_rawseti(L, finished.parentTable, static_cast<lua_Integer>(finished.parentSlot) + 1);
		}
		else
		{
			lua_pushlstring(L, finished.parentKey, finished.parentKeyLength);
			lua_insert(L, -2);
			lua_rawset(L, finished.parentTable);
		}
	}
}

void decodeData(lua_State *L, const char *data, size_t size)
{
	rapidjson::Document document;
	document.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(data, size);

	if (document.HasParseError())
	{
		size_t offset = document.GetErrorOffset();
		size_t limit = std::min(offset, size);
		size_t line = 1;
		size_t column = 1;
		for (size_t i = 0; i < limit; i++)
		{
			if (data[i] == '\n')
			{
				line++;
				column = 1;
			}
			else
			{
				column++;
			}
		}
		throw love::Exception(
			"JSON parse error: %s at line %llu, column %llu",
			rapidjson::GetParseError_En(document.GetParseError()),
			static_cast<unsigned long long>(line),
			static_cast<unsigned long long>(column));
	}

	pushDecodedDocument(L, document);
}


EncodeOptions readEncodeOptions(lua_State *L, int index)
{
	EncodeOptions options;
	if (lua_isnoneornil(L, index))
		return options;

	if (lua_type(L, index) != LUA_TTABLE)
		throw love::Exception("JSON encode options must be a table");

	int table = lua_absindex(L, index);
	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		if (lua_type(L, -2) != LUA_TSTRING)
		{
			lua_pop(L, 2);
			throw love::Exception("JSON encode option names must be strings");
		}

		const char *key = lua_tostring(L, -2);

		if (std::strcmp(key, "pretty") == 0)
		{
			if (lua_type(L, -1) != LUA_TBOOLEAN)
			{
				lua_pop(L, 2);
				throw love::Exception("JSON encode option 'pretty' must be a boolean");
			}
			options.pretty = lua_toboolean(L, -1) != 0;
		}
		else if (std::strcmp(key, "sortKeys") == 0)
		{
			if (lua_type(L, -1) != LUA_TBOOLEAN)
			{
				lua_pop(L, 2);
				throw love::Exception("JSON encode option 'sortKeys' must be a boolean");
			}
			options.sortKeys = lua_toboolean(L, -1) != 0;
		}
		else if (std::strcmp(key, "indent") == 0)
		{
			if (!lua_isinteger(L, -1))
			{
				lua_pop(L, 2);
				throw love::Exception("JSON encode option 'indent' must be an integer");
			}
			lua_Integer indent = lua_tointeger(L, -1);
			if (indent < 0 || indent > 32)
			{
				lua_pop(L, 2);
				throw love::Exception("JSON encode option 'indent' must be between 0 and 32");
			}
			options.indent = static_cast<unsigned>(indent);
		}
		else
		{
			std::string name(key);
			lua_pop(L, 2);
			throw love::Exception("unknown JSON encode option '%s'", name.c_str());
		}

		lua_pop(L, 1);
	}

	return options;
}

template <typename Writer>
void encodeValue(lua_State *L, int index, Writer &writer, EncodeState &state, int depth);

template <typename Writer>
void encodeTable(lua_State *L, int index, Writer &writer, EncodeState &state, int depth)
{
	int table = lua_absindex(L, index);
	const void *pointer = lua_topointer(L, table);
	if (std::find(state.activeTables.begin(), state.activeTables.end(), pointer) != state.activeTables.end())
		throw love::Exception("cannot encode a cyclic table as JSON");

	// Each nested table owns one Lua stack slot while its children are encoded.
	if (!lua_checkstack(L, 8))
		throw love::Exception("Lua stack is too full to encode JSON");

	state.activeTables.push_back(pointer);

	bool hasInteger = false;
	bool hasString = false;
	bool integerKeysValid = true;
	size_t entryCount = 0;
	lua_Integer maxKey = 0;

	struct KeyRef
	{
		const char *data = nullptr;
		size_t length = 0;
	};
	std::vector<KeyRef> objectKeys;

	lua_pushnil(L);
	while (lua_next(L, table) != 0)
	{
		int keyType = lua_type(L, -2);
		if (keyType == LUA_TNUMBER)
		{
			int isnum = 0;
			lua_Integer key = lua_tointegerx(L, -2, &isnum);
			if (!isnum)
			{
				lua_pop(L, 2);
				throw love::Exception("JSON table array indices must be integers");
			}
			hasInteger = true;
			entryCount++;
			if (key < 1)
				integerKeysValid = false;
			else if (key > maxKey)
				maxKey = key;
		}
		else if (keyType == LUA_TSTRING)
		{
			hasString = true;
			entryCount++;
			size_t keyLength = 0;
			const char *key = lua_tolstring(L, -2, &keyLength);
			if (!isValidUtf8(key, keyLength))
			{
				lua_pop(L, 2);
				throw love::Exception("cannot encode invalid UTF-8 object key as JSON");
			}
			if (keyLength > static_cast<size_t>(std::numeric_limits<rapidjson::SizeType>::max()))
			{
				lua_pop(L, 2);
				throw love::Exception("JSON object key is too long");
			}
			objectKeys.push_back({key, keyLength});
		}
		else
		{
			lua_pop(L, 2);
			throw love::Exception("JSON table keys must be strings or array indices");
		}

		lua_pop(L, 1);
	}

	if (hasInteger && hasString)
	{
		state.activeTables.pop_back();
		throw love::Exception("JSON tables cannot mix array and object keys");
	}

	if (entryCount == 0)
	{
		int marker = getTableMarker(L, table);
		if (marker == MARKER_ARRAY)
		{
			writer.StartArray();
			writer.EndArray();
		}
		else
		{
			writer.StartObject();
			writer.EndObject();
		}
		state.activeTables.pop_back();
		return;
	}

	if (hasInteger)
	{
		if (!integerKeysValid || maxKey != static_cast<lua_Integer>(entryCount))
		{
			state.activeTables.pop_back();
			throw love::Exception("JSON array tables must have contiguous integer keys starting at 1");
		}

		writer.StartArray();
		for (size_t i = 1; i <= entryCount; i++)
		{
			lua_rawgeti(L, table, static_cast<lua_Integer>(i));
			if (lua_isnil(L, -1))
			{
				lua_pop(L, 1);
				state.activeTables.pop_back();
				throw love::Exception("JSON array tables must not contain holes");
			}
			encodeValue(L, -1, writer, state, depth + 1);
			lua_pop(L, 1);
		}
		writer.EndArray();
		state.activeTables.pop_back();
		return;
	}

	if (state.sortKeys)
	{
		std::sort(objectKeys.begin(), objectKeys.end(), [](const KeyRef &a, const KeyRef &b) {
			size_t common = std::min(a.length, b.length);
			int cmp = common > 0 ? std::memcmp(a.data, b.data, common) : 0;
			if (cmp != 0)
				return cmp < 0;
			return a.length < b.length;
		});
	}

	writer.StartObject();
	for (const KeyRef &key : objectKeys)
	{
		lua_pushlstring(L, key.data, key.length);
		lua_rawget(L, table);
		if (lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			state.activeTables.pop_back();
			throw love::Exception("JSON object value disappeared during encoding");
		}

		writer.Key(key.data, static_cast<rapidjson::SizeType>(key.length));
		encodeValue(L, -1, writer, state, depth + 1);
		lua_pop(L, 1);
	}
	writer.EndObject();
	state.activeTables.pop_back();
}

template <typename Writer>
void encodeValue(lua_State *L, int index, Writer &writer, EncodeState &state, int depth)
{
	if (depth >= MAX_NESTING)
		throw love::Exception("JSON nesting is too deep (maximum %d)", MAX_NESTING);

	int type = lua_type(L, index);
	switch (type)
	{
		case LUA_TNIL:
			writer.Null();
			break;

		case LUA_TBOOLEAN:
			writer.Bool(lua_toboolean(L, index) != 0);
			break;

		case LUA_TNUMBER:
			if (lua_isinteger(L, index))
			{
				writer.Int64(static_cast<int64_t>(lua_tointeger(L, index)));
			}
			else
			{
				double value = lua_tonumber(L, index);
				if (!std::isfinite(value))
					throw love::Exception("cannot encode non-finite number as JSON");
				writer.Double(value);
			}
			break;

		case LUA_TSTRING:
		{
			size_t length = 0;
			const char *text = lua_tolstring(L, index, &length);
			if (!isValidUtf8(text, length))
				throw love::Exception("cannot encode invalid UTF-8 string as JSON");
			if (length > static_cast<size_t>(std::numeric_limits<rapidjson::SizeType>::max()))
				throw love::Exception("JSON string is too long");
			writer.String(text, static_cast<rapidjson::SizeType>(length));
			break;
		}

		case LUA_TUSERDATA:
			if (isNullValue(L, index))
				writer.Null();
			else
				throw love::Exception("cannot encode userdata as JSON");
			break;

		case LUA_TTABLE:
			encodeTable(L, index, writer, state, depth);
			break;

		default:
			throw love::Exception("cannot encode %s as JSON", lua_typename(L, type));
	}
}

void encodeIntoBuffer(lua_State *L, int valueIndex, int optionsIndex, rapidjson::StringBuffer &buffer)
{
	valueIndex = lua_absindex(L, valueIndex);
	buffer.Clear();
	if (!lua_checkstack(L, 16))
		throw love::Exception("Lua stack is too full to encode JSON");
	EncodeOptions options = readEncodeOptions(L, optionsIndex);
	EncodeState state;
	state.sortKeys = options.sortKeys;

	if (options.pretty)
	{
		rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
		writer.SetIndent(' ', options.indent);
		encodeValue(L, valueIndex, writer, state, 0);
	}
	else
	{
		rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
		encodeValue(L, valueIndex, writer, state, 0);
	}
}

int w_encode(lua_State *L)
{
	if (lua_gettop(L) == 0)
		lua_pushnil(L);

	int result = 0;
	luax_catchexcept(L, [&]() {
		rapidjson::StringBuffer buffer;
		encodeIntoBuffer(L, 1, 2, buffer);
		lua_pushlstring(L, buffer.GetString(), buffer.GetSize());
		result = 1;
	});
	return result;
}

int w_decode(lua_State *L)
{
	size_t length = 0;
	const char *text = luaL_checklstring(L, 1, &length);

	int result = 0;
	luax_catchexcept(L, [&]() {
		decodeData(L, text, length);
		result = 1;
	});
	return result;
}

int w_read(lua_State *L)
{
	const char *filename = luaL_checkstring(L, 1);

	int result = 0;
	luax_catchexcept(L, [&]() {
		auto filesystem = Module::getInstance<filesystem::Filesystem>(Module::M_FILESYSTEM);
		if (filesystem == nullptr)
			throw love::Exception("lovex.json.read requires the love.filesystem module");

		StrongRef<filesystem::FileData> fileData(filesystem->read(filename), Acquire::NORETAIN);
		if (fileData.get() == nullptr)
			throw love::Exception("Could not open JSON file: %s", filename);

		decodeData(L, static_cast<const char *>(fileData->getData()), fileData->getSize());
		result = 1;
	});
	return result;
}

int w_write(lua_State *L)
{
	const char *filename = luaL_checkstring(L, 1);

	int result = 0;
	luax_catchexcept(L, [&]() {
		auto filesystem = Module::getInstance<filesystem::Filesystem>(Module::M_FILESYSTEM);
		if (filesystem == nullptr)
			throw love::Exception("lovex.json.write requires the love.filesystem module");

		rapidjson::StringBuffer buffer;
		encodeIntoBuffer(L, 2, 3, buffer);
		filesystem->write(filename, buffer.GetString(), static_cast<int64_t>(buffer.GetSize()));
		lua_pushboolean(L, 1);
		result = 1;
	});
	return result;
}

int w_array(lua_State *L)
{
	if (lua_isnoneornil(L, 1))
		lua_newtable(L);
	else
	{
		luaL_checktype(L, 1, LUA_TTABLE);
		lua_pushvalue(L, 1);
	}
	markTable(L, lua_gettop(L), MARKER_ARRAY);
	return 1;
}

int w_object(lua_State *L)
{
	if (lua_isnoneornil(L, 1))
		lua_newtable(L);
	else
	{
		luaL_checktype(L, 1, LUA_TTABLE);
		lua_pushvalue(L, 1);
	}
	markTable(L, lua_gettop(L), MARKER_OBJECT);
	return 1;
}

const luaL_Reg moduleFunctions[] = {
	{"encode", w_encode},
	{"decode", w_decode},
	{"read", w_read},
	{"write", w_write},
	{"array", w_array},
	{"object", w_object},
	{0, 0}
};

} // namespace

extern "C" int luaopen_lovex_json(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, moduleFunctions, 0);

	createNullMetatable(L);
	pushNull(L);
	lua_setfield(L, moduleIndex, "null");
	createMarkers(L);

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "json");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
