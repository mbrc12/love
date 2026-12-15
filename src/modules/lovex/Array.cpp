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

#include "wrap_Array.h"
#include "wrap_Math.h"
#include "Vec.h"

// LOVE
#include "common/runtime.h"

// STD
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <type_traits>
#include <vector>

namespace love
{
namespace lovex
{

namespace
{

constexpr uint32_t MAGIC_INT = 0x41727201u;
constexpr uint32_t MAGIC_INT64 = 0x41727202u;
constexpr uint32_t MAGIC_FLOAT64 = 0x41727203u;
constexpr uint32_t MAGIC_BOOL = 0x41727204u;
constexpr uint32_t MAGIC_VEC2 = 0x41727205u;
constexpr uint32_t MAGIC_VEC3 = 0x41727206u;
constexpr uint32_t MAGIC_VEC4 = 0x41727207u;

template <typename T>
struct ArrayData
{
	std::vector<T> values;
	uint32_t magic;

	explicit ArrayData(uint32_t m)
		: magic(m)
	{
	}

	size_t size() const { return values.size(); }
	const T &get(size_t i) const { return values[i]; }
	void reserve(size_t n) { values.reserve(n); }
	void pushBack(const T &v) { values.push_back(v); }
	void set(size_t i, const T &v) { values[i] = v; }
	void resize(size_t n, const T &fill) { values.resize(n, fill); }
	void fill(const T &v) { std::fill(values.begin(), values.end(), v); }
	void clear() { values.clear(); }
	void copyFrom(const ArrayData &other) { values = other.values; }
};

// One byte per bit would be simpler, but boolean grids and masks are common enough
// to make packed storage worthwhile. Bits beyond count are kept zero.
struct BoolData
{
	std::vector<uint64_t> words;
	size_t count = 0;
	uint32_t magic;

	explicit BoolData(uint32_t m)
		: magic(m)
	{
	}

	size_t size() const { return count; }

	bool get(size_t i) const
	{
		return ((words[i >> 6] >> (i & 63)) & 1u) != 0;
	}

	void set(size_t i, bool v)
	{
		size_t word = i >> 6;
		uint64_t mask = uint64_t(1) << (i & 63);
		if (v)
			words[word] |= mask;
		else
			words[word] &= ~mask;
	}

	void resize(size_t n, bool fill)
	{
		size_t oldCount = count;
		size_t oldWords = words.size();
		size_t newWords = (n + 63) / 64;

		words.resize(newWords, fill ? ~uint64_t(0) : uint64_t(0));

		if (n > oldCount && fill && oldWords > 0)
		{
			// bits.resize only fills newly added words; fill any spare bits in the
			// old last word too.
			size_t end = std::min(n, oldWords * 64);
			for (size_t i = oldCount; i < end; i++)
				set(i, true);
		}

		if (newWords > 0 && (n & 63) != 0)
			words[newWords - 1] &= (uint64_t(1) << (n & 63)) - 1;

		count = n;
	}

	void fill(bool v)
	{
		std::fill(words.begin(), words.end(), v ? ~uint64_t(0) : uint64_t(0));
		if (!words.empty() && (count & 63) != 0)
			words.back() &= (uint64_t(1) << (count & 63)) - 1;
	}

	void clear()
	{
		words.clear();
		count = 0;
	}

	void reserveBits(size_t n)
	{
		words.assign((n + 63) / 64, 0);
		count = n;
	}

	void copyFrom(const BoolData &other)
	{
		words = other.words;
		count = other.count;
	}
};

template <typename T>
struct ArrayTraits;

template <>
struct ArrayTraits<int32_t>
{
	using Data = ArrayData<int32_t>;
	static constexpr const char *name = "IntArray";
	static constexpr const char *metatable = "lovex.IntArray";
	static constexpr const char *constructor = "newIntArray";
	static constexpr uint32_t magic = MAGIC_INT;

	static int32_t defaultValue() { return 0; }

	static int32_t read(lua_State *L, int idx)
	{
		if (lua_type(L, idx) != LUA_TNUMBER)
		{
			luaL_error(L, "bad argument #%d (number expected)", idx);
			return 0;
		}
		lua_Integer v = luaL_checkinteger(L, idx);
		if (v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max())
		{
			luaL_error(L, "bad argument #%d (integer out of range for IntArray)", idx);
			return 0;
		}
		return static_cast<int32_t>(v);
	}

	static void push(lua_State *L, int32_t v)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(v));
	}
};

template <>
struct ArrayTraits<int64_t>
{
	using Data = ArrayData<int64_t>;
	static constexpr const char *name = "Int64Array";
	static constexpr const char *metatable = "lovex.Int64Array";
	static constexpr const char *constructor = "newInt64Array";
	static constexpr uint32_t magic = MAGIC_INT64;

	static int64_t defaultValue() { return 0; }

	static int64_t read(lua_State *L, int idx)
	{
		if (lua_type(L, idx) != LUA_TNUMBER)
		{
			luaL_error(L, "bad argument #%d (number expected)", idx);
			return 0;
		}
		return static_cast<int64_t>(luaL_checkinteger(L, idx));
	}

	static void push(lua_State *L, int64_t v)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(v));
	}
};

template <>
struct ArrayTraits<double>
{
	using Data = ArrayData<double>;
	static constexpr const char *name = "Float64Array";
	static constexpr const char *metatable = "lovex.Float64Array";
	static constexpr const char *constructor = "newFloat64Array";
	static constexpr uint32_t magic = MAGIC_FLOAT64;

	static double defaultValue() { return 0.0; }

	static double read(lua_State *L, int idx)
	{
		if (lua_type(L, idx) != LUA_TNUMBER)
		{
			luaL_error(L, "bad argument #%d (number expected)", idx);
			return 0.0;
		}
		return luaL_checknumber(L, idx);
	}

	static void push(lua_State *L, double v)
	{
		lua_pushnumber(L, v);
	}
};

template <>
struct ArrayTraits<bool>
{
	using Data = BoolData;
	static constexpr const char *name = "BoolArray";
	static constexpr const char *metatable = "lovex.BoolArray";
	static constexpr const char *constructor = "newBoolArray";
	static constexpr uint32_t magic = MAGIC_BOOL;

	static bool defaultValue() { return false; }

	static bool read(lua_State *L, int idx)
	{
		if (lua_type(L, idx) != LUA_TBOOLEAN)
		{
			luaL_error(L, "bad argument #%d (boolean expected)", idx);
			return false;
		}
		return lua_toboolean(L, idx) != 0;
	}

	static void push(lua_State *L, bool v)
	{
		lua_pushboolean(L, v ? 1 : 0);
	}
};

template <>
struct ArrayTraits<Vec<2>>
{
	using Data = ArrayData<Vec<2>>;
	static constexpr const char *name = "Vec2Array";
	static constexpr const char *metatable = "lovex.Vec2Array";
	static constexpr const char *constructor = "newVec2Array";
	static constexpr uint32_t magic = MAGIC_VEC2;

	static Vec<2> defaultValue() { return Vec<2>(); }

	static Vec<2> read(lua_State *L, int idx)
	{
		return *checkVec2(L, idx);
	}

	static void push(lua_State *L, const Vec<2> &v)
	{
		pushVec2(L, v);
	}
};

template <>
struct ArrayTraits<Vec<3>>
{
	using Data = ArrayData<Vec<3>>;
	static constexpr const char *name = "Vec3Array";
	static constexpr const char *metatable = "lovex.Vec3Array";
	static constexpr const char *constructor = "newVec3Array";
	static constexpr uint32_t magic = MAGIC_VEC3;

	static Vec<3> defaultValue() { return Vec<3>(); }

	static Vec<3> read(lua_State *L, int idx)
	{
		return *checkVec3(L, idx);
	}

	static void push(lua_State *L, const Vec<3> &v)
	{
		pushVec3(L, v);
	}
};

template <>
struct ArrayTraits<Vec<4>>
{
	using Data = ArrayData<Vec<4>>;
	static constexpr const char *name = "Vec4Array";
	static constexpr const char *metatable = "lovex.Vec4Array";
	static constexpr const char *constructor = "newVec4Array";
	static constexpr uint32_t magic = MAGIC_VEC4;

	static Vec<4> defaultValue() { return Vec<4>(); }

	static Vec<4> read(lua_State *L, int idx)
	{
		return *checkVec4(L, idx);
	}

	static void push(lua_State *L, const Vec<4> &v)
	{
		pushVec4(L, v);
	}
};

// Per-type registry marker, used to attach the metatable without a string lookup.
template <typename T>
inline char ARRAY_MARKER = 0;

template <typename T>
using DataFor = typename ArrayTraits<T>::Data;

template <typename T>
DataFor<T> *tryCheck(lua_State *L, int idx)
{
	void *mem = lua_touserdata(L, idx);
	if (mem == nullptr || lua_rawlen(L, idx) != sizeof(DataFor<T>))
		return nullptr;

	DataFor<T> *data = static_cast<DataFor<T> *>(mem);
	if (data->magic != ArrayTraits<T>::magic)
		return nullptr;

	return data;
}

template <typename T>
DataFor<T> *check(lua_State *L, int idx)
{
	if (DataFor<T> *data = tryCheck<T>(L, idx))
		return data;

	luaL_error(L, "bad argument #%d (%s expected)", idx, ArrayTraits<T>::name);
	return nullptr;
}

template <typename T>
DataFor<T> *pushArray(lua_State *L)
{
	void *mem = lua_newuserdatauv(L, sizeof(DataFor<T>), 0);
	DataFor<T> *data = new (mem) DataFor<T>(ArrayTraits<T>::magic);
	lua_rawgetp(L, LUA_REGISTRYINDEX, &ARRAY_MARKER<T>);
	lua_setmetatable(L, -2);
	return data;
}

template <typename T>
int arrayGC(lua_State *L)
{
	DataFor<T> *data = static_cast<DataFor<T> *>(lua_touserdata(L, 1));
	if (data != nullptr && lua_rawlen(L, 1) == sizeof(DataFor<T>) && data->magic == ArrayTraits<T>::magic)
	{
		data->magic = 0;
		data->~DataFor<T>();
	}
	return 0;
}

template <typename T>
int arrayLen(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	lua_pushinteger(L, static_cast<lua_Integer>(data->size()));
	return 1;
}

template <typename T>
int arrayToString(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	lua_pushfstring(L, "%s(%I)", ArrayTraits<T>::name, static_cast<lua_Integer>(data->size()));
	return 1;
}

bool checkIndex(lua_State *L, int idx, size_t size, size_t &out)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
	{
		luaL_error(L, "array index must be an integer");
		return false;
	}

	int isnum = 0;
	lua_Integer value = lua_tointegerx(L, idx, &isnum);
	if (!isnum)
	{
		luaL_error(L, "array index must be an integer");
		return false;
	}

	if (value < 1 || static_cast<lua_Unsigned>(value) > size)
	{
		luaL_error(L, "array index %I out of range [1, %I]", value, static_cast<lua_Integer>(size));
		return false;
	}

	out = static_cast<size_t>(value - 1);
	return true;
}

template <typename T>
int arrayIndex(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);

	if (lua_type(L, 2) == LUA_TNUMBER)
	{
		size_t index = 0;
		checkIndex(L, 2, data->size(), index);
		ArrayTraits<T>::push(L, data->get(index));
		return 1;
	}

	if (lua_type(L, 2) == LUA_TSTRING)
	{
		lua_rawget(L, lua_upvalueindex(1));
		return 1;
	}

	return luaL_error(L, "array index must be an integer or method name");
}

template <typename T>
int arrayNewIndex(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	size_t index = 0;
	checkIndex(L, 2, data->size(), index);
	T value = ArrayTraits<T>::read(L, 3);
	data->set(index, value);
	return 0;
}

template <typename T>
T optionalFill(lua_State *L, int idx)
{
	if (lua_isnoneornil(L, idx))
		return ArrayTraits<T>::defaultValue();
	return ArrayTraits<T>::read(L, idx);
}

template <typename T>
int arrayGetLength(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	lua_pushinteger(L, static_cast<lua_Integer>(data->size()));
	return 1;
}

template <typename T>
int arrayResize(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	lua_Integer count = luaL_checkinteger(L, 2);
	if (count < 0)
		return luaL_error(L, "array size cannot be negative");

	if (static_cast<uint64_t>(count) > std::numeric_limits<size_t>::max())
		return luaL_error(L, "array size is too large");

	T fill = optionalFill<T>(L, 3);
	size_t n = static_cast<size_t>(count);
	luax_catchexcept(L, [&]() { data->resize(n, fill); });
	lua_pushvalue(L, 1);
	return 1;
}

template <typename T>
int arrayFill(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	T value = ArrayTraits<T>::read(L, 2);
	data->fill(value);
	lua_pushvalue(L, 1);
	return 1;
}

template <typename T>
int arrayClear(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	data->clear();
	lua_pushvalue(L, 1);
	return 1;
}

template <typename T>
int arrayCopy(lua_State *L)
{
	DataFor<T> *source = check<T>(L, 1);
	DataFor<T> *dest = nullptr;
	luax_catchexcept(L, [&]() {
		dest = pushArray<T>(L);
		dest->copyFrom(*source);
	});
	return 1;
}

template <typename T>
int arrayToTable(lua_State *L)
{
	DataFor<T> *data = check<T>(L, 1);
	size_t n = data->size();
	int table = lua_gettop(L) + 1;
	lua_createtable(L, n <= static_cast<size_t>(INT32_MAX) ? static_cast<int>(n) : 0, 0);
	for (size_t i = 0; i < n; i++)
	{
		ArrayTraits<T>::push(L, data->get(i));
		lua_rawseti(L, table, static_cast<lua_Integer>(i) + 1);
	}
	return 1;
}

template <typename T>
int arrayConstruct(lua_State *L)
{
	using Traits = ArrayTraits<T>;

	if (lua_type(L, 1) == LUA_TTABLE)
	{
		if (lua_gettop(L) > 1 && !lua_isnil(L, 2))
			return luaL_error(L, "%s table constructor takes one argument", Traits::name);

		int table = lua_absindex(L, 1);
		lua_Unsigned count = lua_rawlen(L, table);

		// Reject holes and extra keys before allocating the native buffer.
		lua_Unsigned seen = 0;
		lua_pushnil(L);
		while (lua_next(L, table) != 0)
		{
			if (lua_type(L, -2) != LUA_TNUMBER)
			{
				lua_pop(L, 2);
				return luaL_error(L, "%s table constructor requires a sequence", Traits::name);
			}

			int isnum = 0;
			lua_Integer key = lua_tointegerx(L, -2, &isnum);
			if (!isnum || key < 1 || static_cast<lua_Unsigned>(key) > count)
			{
				lua_pop(L, 2);
				return luaL_error(L, "%s table constructor requires a sequence", Traits::name);
			}
			seen++;
			lua_pop(L, 1);
		}

		if (seen != count)
		{
			for (lua_Unsigned i = 0; i < count; i++)
			{
				lua_rawgeti(L, table, static_cast<lua_Integer>(i) + 1);
				bool missing = lua_isnil(L, -1);
				lua_pop(L, 1);
				if (missing)
					return luaL_error(L, "%s table constructor has a hole at index %I", Traits::name, static_cast<lua_Integer>(i) + 1);
			}
		}

		DataFor<T> *data = nullptr;
		luax_catchexcept(L, [&]() {
			data = pushArray<T>(L);
			if constexpr (std::is_same_v<T, bool>)
				data->reserveBits(static_cast<size_t>(count));
			else
				data->reserve(static_cast<size_t>(count));
		});

		for (lua_Unsigned i = 0; i < count; i++)
		{
			lua_rawgeti(L, table, static_cast<lua_Integer>(i) + 1);
			T value = Traits::read(L, -1);
			if constexpr (std::is_same_v<T, bool>)
			{
				if (value)
					data->set(static_cast<size_t>(i), true);
			}
			else
			{
				data->pushBack(value);
			}
			lua_pop(L, 1);
		}
		return 1;
	}

	lua_Integer count = luaL_optinteger(L, 1, 0);
	if (count < 0)
		return luaL_error(L, "array size cannot be negative");

	if (static_cast<uint64_t>(count) > std::numeric_limits<size_t>::max())
		return luaL_error(L, "array size is too large");

	T fill = optionalFill<T>(L, 2);
	size_t n = static_cast<size_t>(count);
	DataFor<T> *data = nullptr;
	luax_catchexcept(L, [&]() {
		data = pushArray<T>(L);
		data->resize(n, fill);
	});
	return 1;
}

template <typename T>
void registerArrayType(lua_State *L, int moduleIndex)
{
	lua_newtable(L);
	int methods = lua_gettop(L);

	lua_pushcfunction(L, arrayGetLength<T>);
	lua_setfield(L, -2, "getLength");
	lua_pushcfunction(L, arrayResize<T>);
	lua_setfield(L, -2, "resize");
	lua_pushcfunction(L, arrayFill<T>);
	lua_setfield(L, -2, "fill");
	lua_pushcfunction(L, arrayClear<T>);
	lua_setfield(L, -2, "clear");
	lua_pushcfunction(L, arrayCopy<T>);
	lua_setfield(L, -2, "copy");
	lua_pushcfunction(L, arrayToTable<T>);
	lua_setfield(L, -2, "toTable");

	luaL_newmetatable(L, ArrayTraits<T>::metatable);

	lua_pushvalue(L, methods);
	lua_pushcclosure(L, arrayIndex<T>, 1);
	lua_setfield(L, -2, "__index");
	lua_pushcfunction(L, arrayNewIndex<T>);
	lua_setfield(L, -2, "__newindex");
	lua_pushcfunction(L, arrayLen<T>);
	lua_setfield(L, -2, "__len");
	lua_pushcfunction(L, arrayToString<T>);
	lua_setfield(L, -2, "__tostring");
	lua_pushcfunction(L, arrayGC<T>);
	lua_setfield(L, -2, "__gc");
	lua_pushstring(L, ArrayTraits<T>::metatable);
	lua_setfield(L, -2, "__name");

	lua_pushvalue(L, -1);
	lua_rawsetp(L, LUA_REGISTRYINDEX, &ARRAY_MARKER<T>);
	lua_pop(L, 1);
	lua_remove(L, methods);

	lua_pushcfunction(L, arrayConstruct<T>);
	lua_setfield(L, moduleIndex, ArrayTraits<T>::constructor);
}

} // namespace

extern "C" int luaopen_lovex_array(lua_State *L)
{
	luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_newtable(L);
	int moduleIndex = lua_gettop(L);

	registerArrayType<int32_t>(L, moduleIndex);
	registerArrayType<int64_t>(L, moduleIndex);
	registerArrayType<double>(L, moduleIndex);
	registerArrayType<bool>(L, moduleIndex);
	registerArrayType<Vec<2>>(L, moduleIndex);
	registerArrayType<Vec<3>>(L, moduleIndex);
	registerArrayType<Vec<4>>(L, moduleIndex);

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "array");
	lua_remove(L, lovexIndex);
	return 1;
}

} // lovex
} // love
