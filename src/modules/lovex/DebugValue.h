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

#include "common/runtime.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

struct lua_State;

namespace love
{
namespace lovex
{

enum class DebugKind
{
	Null,
	Boolean,
	Number,
	String,
	Array,
	Object
};

struct DebugSerializeOptions
{
	int depth = 16;
	int maxItems = 1000;
	int maxString = 4096;
};

struct DebugValue
{
	DebugKind kind = DebugKind::Null;
	bool boolean = false;
	double number = 0.0;
	std::string string;
	std::vector<DebugValue> array;
	std::vector<std::pair<std::string, DebugValue>> object;

	static DebugValue makeNull();
	static DebugValue makeBoolean(bool value);
	static DebugValue makeNumber(double value);
	static DebugValue makeString(const std::string &value);
	static DebugValue makeArray();
	static DebugValue makeObject();

	const DebugValue *find(const std::string &key) const;
	DebugValue *findMutable(const std::string &key);
	void setField(const std::string &key, DebugValue value);
};

struct DebugDiffEntry
{
	std::string path;
	std::string kind;
	bool hasBefore = false;
	bool hasAfter = false;
	DebugValue before;
	DebugValue after;
};

DebugValue debugValueFromLua(lua_State *L, int idx, const DebugSerializeOptions &options = DebugSerializeOptions());
void pushDebugValue(lua_State *L, const DebugValue &value);
void pushDebugValueTable(lua_State *L, const DebugValue &value);

std::string prettyDebugValue(const DebugValue &value, int maxDepth = 3, int maxItems = 64, int maxString = 256, bool sorted = true, bool compact = false);
std::string jsonDebugValue(const DebugValue &value);
bool parseJsonDebugValue(const std::string &text, DebugValue &out, std::string &error);
bool debugValuesEqual(const DebugValue &a, const DebugValue &b);

bool lookupDebugPath(const DebugValue &root, const std::string &path, const DebugValue *&out, std::string &error);
std::vector<DebugDiffEntry> diffDebugValues(const DebugValue &before, const DebugValue &after);

std::string debugStringEscape(const std::string &value);

} // lovex
} // love
