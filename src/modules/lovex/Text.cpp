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

#include "common/runtime.h"
#include "wrap_Text.h"

// LOVE
#include "common/Color.h"
#include "common/Exception.h"
#include "common/Matrix.h"
#include "common/Module.h"
#include "common/Reference.h"
#include "font/TextShaper.h"
#include "graphics/Font.h"
#include "graphics/Graphics.h"
#include "graphics/TextBatch.h"
#include "timer/Timer.h"
#include "libraries/utf8/utf8.h"

// STD
#include <algorithm>
#include <cmath>
#include <functional>
#include <cstdint>
#include <cstdio>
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

constexpr const char *RENDERED_TEXT_MT = "lovex.text.RenderedText";
constexpr uint32_t RENDERED_TEXT_MAGIC = 0x54585400u;
constexpr const char *ANIMATED_TEXT_MT = "lovex.text.AnimatedText";
constexpr uint32_t ANIMATED_TEXT_MAGIC = 0x54414E00u;
constexpr size_t ALL_CHARACTERS = (size_t) -1;
constexpr float EPSILON = 0.001f;
constexpr double PI = 3.14159265358979323846;

enum class AlignMode
{
	LEFT,
	CENTER,
	RIGHT,
	JUSTIFY,
};

enum class StyleKind
{
	TABLE,
	FUNCTION,
};

struct StyleEntry
{
	StyleKind kind = StyleKind::TABLE;
	Colorf color;
	std::unique_ptr<Reference> snapshot;
	std::unique_ptr<Reference> drawFn;
};

struct LineSpan
{
	std::string text;
	int styleIndex = 0;
	size_t characterCount = 0;
	float x = 0.0f;
	float width = 0.0f;
};

struct LineData
{
	float y = 0.0f;
	float height = 0.0f;
	float width = 0.0f;
	float xOffset = 0.0f;
	bool endedByNewline = false;
	bool justified = false;
	bool hasStyleFunctions = false;
	std::vector<LineSpan> spans;
	StrongRef<graphics::TextBatch> batch;
};

struct RenderedTextData
{
	StrongRef<graphics::Font> font;
	double wrapWidth = 0.0;
	double lineGap = 0.0;
	float lineHeight = 0.0f;
	float totalHeight = 0.0f;
	std::string alignName = "left";
	AlignMode align = AlignMode::LEFT;
	bool hasStyleFunctions = false;
	size_t totalCharacters = 0;
	std::vector<StyleEntry> styles;
	std::vector<LineData> lines;
};

struct RenderedTextImpl
{
	std::shared_ptr<RenderedTextData> data;
	size_t visibleCharacters = ALL_CHARACTERS;

	// Cache for the single partially visible line while typewriting.
	size_t partialCacheVisible = ALL_CHARACTERS;
	size_t partialCacheLine = ALL_CHARACTERS;
	StrongRef<graphics::TextBatch> partialBatch;
};

struct RenderedTextUser
{
	RenderedTextImpl *impl = nullptr;
	uint32_t magic = RENDERED_TEXT_MAGIC;
};

struct AnimatedTextImpl
{
	enum class Kind
	{
		FUNCTION,
		TYPEWRITER,
	};

	Kind kind = Kind::FUNCTION;
	std::unique_ptr<Reference> fn;
	std::shared_ptr<RenderedTextData> data;
	double charsPerSec = 0.0;
	size_t totalCharacters = 0;

	bool hasCachedView = false;
	size_t cachedVisible = 0;
	std::unique_ptr<Reference> cachedView;
};

struct AnimatedTextUser
{
	AnimatedTextImpl *impl = nullptr;
	uint32_t magic = ANIMATED_TEXT_MAGIC;
};

struct Token
{
	enum Kind
	{
		WORD,
		SPACE,
		NEWLINE,
	};

	Kind kind = WORD;
	size_t start = 0;
	size_t end = 0;
	float width = 0.0f;
};

struct RawLine
{
	size_t start = 0;
	size_t end = 0;
	double width = 0.0;
	bool endedByNewline = false;
};

graphics::Graphics *requireGraphics(const char *message)
{
	graphics::Graphics *gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("%s", message);
	return gfx;
}

RenderedTextImpl *checkRenderedText(lua_State *L, int idx)
{
	RenderedTextUser *user = static_cast<RenderedTextUser *>(luaL_testudata(L, idx, RENDERED_TEXT_MT));
	if (user == nullptr)
		throw love::Exception("bad argument #%d (lovex.text.RenderedText expected)", idx);
	if (user->magic != RENDERED_TEXT_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.text.RenderedText");
	return user->impl;
}

int pushRenderedText(lua_State *L, RenderedTextImpl *impl)
{
	RenderedTextUser *user = static_cast<RenderedTextUser *>(lua_newuserdatauv(L, sizeof(RenderedTextUser), 0));
	user->impl = impl;
	user->magic = RENDERED_TEXT_MAGIC;
	luaL_setmetatable(L, RENDERED_TEXT_MT);
	return 1;
}

AnimatedTextImpl *checkAnimatedText(lua_State *L, int idx)
{
	AnimatedTextUser *user = static_cast<AnimatedTextUser *>(luaL_testudata(L, idx, ANIMATED_TEXT_MT));
	if (user == nullptr)
		throw love::Exception("bad argument #%d (lovex.text.AnimatedText expected)", idx);
	if (user->magic != ANIMATED_TEXT_MAGIC || user->impl == nullptr)
		throw love::Exception("invalid lovex.text.AnimatedText");
	return user->impl;
}

int pushAnimatedText(lua_State *L, AnimatedTextImpl *impl)
{
	AnimatedTextUser *user = static_cast<AnimatedTextUser *>(lua_newuserdatauv(L, sizeof(AnimatedTextUser), 0));
	user->impl = impl;
	user->magic = ANIMATED_TEXT_MAGIC;
	luaL_setmetatable(L, ANIMATED_TEXT_MT);
	return 1;
}

bool isRenderedTextUserdata(lua_State *L, int idx)
{
	RenderedTextUser *user = static_cast<RenderedTextUser *>(luaL_testudata(L, idx, RENDERED_TEXT_MT));
	return user != nullptr && user->magic == RENDERED_TEXT_MAGIC && user->impl != nullptr;
}

std::string utf8Prefix(const std::string &text, size_t count)
{
	if (count == 0)
		return std::string();
	size_t index = 0;
	try
	{
		utf8::iterator<std::string::const_iterator> it(text.begin(), text.begin(), text.end());
		utf8::iterator<std::string::const_iterator> end(text.end(), text.begin(), text.end());
		size_t seen = 0;
		while (it != end && seen < count)
		{
			++it;
			++seen;
		}
		index = (size_t) (it.base() - text.begin());
	}
	catch (utf8::exception &)
	{
		throw love::Exception("invalid UTF-8 in lovex.text span");
	}
	return text.substr(0, index);
}

void pushCloneValue(lua_State *L, int idx, int depth)
{
	idx = lua_absindex(L, idx);
	int type = lua_type(L, idx);
	if (type != LUA_TTABLE)
	{
		lua_pushvalue(L, idx);
		return;
	}
	if (depth >= 32)
		throw love::Exception("lovex.text style table nesting exceeds the maximum depth of 32");

	lua_newtable(L);
	int dst = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, idx) != 0)
	{
		int keyIdx = lua_gettop(L) - 1;
		int valIdx = lua_gettop(L);
		pushCloneValue(L, keyIdx, depth + 1);
		pushCloneValue(L, valIdx, depth + 1);
		lua_rawset(L, dst);
		lua_pop(L, 1); // pop value, keep key for lua_next
	}
}

void pushColorTable(lua_State *L, const float color[4])
{
	lua_createtable(L, 4, 0);
	for (int i = 0; i < 4; i++)
	{
		lua_pushnumber(L, color[i]);
		lua_rawseti(L, -2, i + 1);
	}
}

float readColorNumber(lua_State *L, int idx, const char *context, const char *component)
{
	if (lua_type(L, idx) != LUA_TNUMBER)
		throw love::Exception("%s %s must be a number", context, component);
	double value = lua_tonumber(L, idx);
	if (!std::isfinite(value))
		throw love::Exception("%s %s must be finite", context, component);
	if (value < 0.0 || value > 1.0)
		throw love::Exception("%s %s must be between 0 and 1", context, component);
	return (float) value;
}

void readColorValue(lua_State *L, int idx, const char *context, float out[4])
{
	if (!lua_istable(L, idx))
		throw love::Exception("%s must be a table", context);

	int table = lua_absindex(L, idx);
	lua_rawgeti(L, table, 1);
	bool positional = !lua_isnil(L, -1);
	lua_pop(L, 1);

	if (positional)
	{
		for (int i = 1; i <= 3; i++)
		{
			lua_rawgeti(L, table, i);
			out[i - 1] = readColorNumber(L, lua_gettop(L), context, i == 1 ? "red" : (i == 2 ? "green" : "blue"));
			lua_pop(L, 1);
		}
		lua_rawgeti(L, table, 4);
		if (lua_isnil(L, -1))
			out[3] = 1.0f;
		else
			out[3] = readColorNumber(L, lua_gettop(L), context, "alpha");
		lua_pop(L, 1);
		return;
	}

	const char *names[4] = {"r", "g", "b", "a"};
	const char *labels[4] = {"red", "green", "blue", "alpha"};
	for (int i = 0; i < 4; i++)
	{
		lua_getfield(L, table, names[i]);
		if (i < 3)
		{
			if (lua_isnil(L, -1))
			{
				lua_pop(L, 1);
				throw love::Exception("%s.%s must be a number", context, names[i]);
			}
			out[i] = readColorNumber(L, lua_gettop(L), context, labels[i]);
		}
		else if (lua_isnil(L, -1))
			out[i] = 1.0f;
		else
			out[i] = readColorNumber(L, lua_gettop(L), context, labels[i]);
		lua_pop(L, 1);
	}
}

StyleEntry parseStyle(lua_State *L, int styleIdx, int spanNumber, bool hasStyle)
{
	float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};

	if (hasStyle)
	{
		int table = lua_absindex(L, styleIdx);
		lua_pushnil(L);
		while (lua_next(L, table) != 0)
		{
			if (lua_type(L, -2) != LUA_TSTRING)
			{
				lua_pop(L, 2);
				throw love::Exception("lovex.text.render span %d style keys must be strings", spanNumber);
			}
			lua_pop(L, 1);
		}

		lua_getfield(L, table, "color");
		if (!lua_isnil(L, -1))
		{
			char context[160];
			snprintf(context, sizeof(context), "lovex.text.render span %d style color", spanNumber);
			readColorValue(L, lua_gettop(L), context, color);
		}
		lua_pop(L, 1);
	}

	lua_newtable(L);
	int snapshot = lua_gettop(L);
	pushColorTable(L, color);
	lua_setfield(L, snapshot, "color");

	if (hasStyle)
	{
		int table = lua_absindex(L, styleIdx);
		lua_pushnil(L);
		while (lua_next(L, table) != 0)
		{
			int keyIdx = lua_gettop(L) - 1;
			int valIdx = lua_gettop(L);
			const char *key = lua_tostring(L, keyIdx);
			if (std::strcmp(key, "color") != 0)
			{
				lua_pushvalue(L, keyIdx);
				pushCloneValue(L, valIdx, 0);
				lua_rawset(L, snapshot);
			}
			lua_pop(L, 1);
		}
	}

	StyleEntry entry;
	entry.kind = StyleKind::TABLE;
	entry.color = Colorf(color[0], color[1], color[2], color[3]);
	entry.snapshot = std::make_unique<Reference>(L); // pops snapshot
	return entry;
}

StyleEntry parseFunctionStyle(lua_State *L, int idx)
{
	StyleEntry entry;
	entry.kind = StyleKind::FUNCTION;
	entry.color = Colorf(1.0f, 1.0f, 1.0f, 1.0f);
	lua_pushvalue(L, idx);
	entry.drawFn = std::make_unique<Reference>(L); // pops function copy
	return entry;
}

std::string encodeSlice(const std::vector<uint32> &cps, size_t start, size_t end)
{
	std::string result;
	if (start >= end)
		return result;

	result.reserve((end - start) * 2);
	char buffer[8];
	for (size_t i = start; i < end; i++)
	{
		char *next = utf8::unchecked::append(cps[i], buffer);
		result.append(buffer, next - buffer);
	}
	return result;
}

float measureSlice(graphics::Font *font, const std::vector<uint32> &cps, size_t start, size_t end)
{
	if (start >= end)
		return 0.0f;
	std::string text = encodeSlice(cps, start, end);
	return font->getWidth(text);
}

std::vector<Token> buildTokens(graphics::Font *font, const std::vector<uint32> &cps)
{
	std::vector<Token> tokens;
	size_t i = 0;
	while (i < cps.size())
	{
		uint32 cp = cps[i];
		if (cp == '\n')
		{
			tokens.push_back({Token::NEWLINE, i, i + 1, 0.0f});
			i++;
		}
		else if (cp == ' ' || cp == '\t')
		{
			size_t start = i;
			while (i < cps.size() && (cps[i] == ' ' || cps[i] == '\t'))
				i++;
			tokens.push_back({Token::SPACE, start, i, measureSlice(font, cps, start, i)});
		}
		else
		{
			size_t start = i;
			while (i < cps.size() && cps[i] != ' ' && cps[i] != '\t' && cps[i] != '\n')
				i++;
			tokens.push_back({Token::WORD, start, i, measureSlice(font, cps, start, i)});
		}
	}
	return tokens;
}

std::vector<Token> splitLongWords(graphics::Font *font, const std::vector<uint32> &cps, std::vector<Token> tokens, double width)
{
	std::vector<Token> result;
	result.reserve(tokens.size());
	float limit = (float) width;

	for (const Token &token : tokens)
	{
		if (token.kind != Token::WORD || token.width <= limit + EPSILON || token.end - token.start <= 1)
		{
			result.push_back(token);
			continue;
		}

		size_t pos = token.start;
		while (pos < token.end)
		{
			size_t best = pos + 1;
			float bestWidth = measureSlice(font, cps, pos, best);
			if (bestWidth <= limit + EPSILON && best < token.end)
			{
				size_t lo = pos + 2;
				size_t hi = token.end;
				while (lo <= hi)
				{
					size_t mid = lo + (hi - lo) / 2;
					float candidate = measureSlice(font, cps, pos, mid);
					if (candidate <= limit + EPSILON)
					{
						best = mid;
						bestWidth = candidate;
						lo = mid + 1;
					}
					else
					{
						if (mid == 0)
							break;
						hi = mid - 1;
					}
				}
			}
			result.push_back({Token::WORD, pos, best, bestWidth});
			pos = best;
		}
	}
	return result;
}

std::vector<RawLine> wrapTokens(const std::vector<Token> &tokens, size_t codepointCount, double width)
{
	std::vector<RawLine> lines;
	if (codepointCount == 0)
		return lines;

	float limit = (float) width;
	size_t lineStart = 0;
	size_t lineEnd = 0;
	double lineWidth = 0.0;
	bool lineHasWord = false;

	bool hasPending = false;
	size_t pendingStart = 0;
	size_t pendingEnd = 0;
	double pendingWidth = 0.0;

	bool pendingEmptyAfterNewline = false;

	for (const Token &token : tokens)
	{
		switch (token.kind)
		{
			case Token::NEWLINE:
			{
				if (lineHasWord)
					lines.push_back({lineStart, lineEnd, lineWidth, true});
				else
					lines.push_back({lineStart, lineStart, 0.0, true});
				lineStart = token.end;
				lineEnd = lineStart;
				lineWidth = 0.0;
				lineHasWord = false;
				hasPending = false;
				pendingWidth = 0.0;
				pendingEmptyAfterNewline = true;
				break;
			}
			case Token::SPACE:
			{
				if (hasPending)
				{
					pendingEnd = token.end;
					pendingWidth += token.width;
				}
				else
				{
					hasPending = true;
					pendingStart = token.start;
					pendingEnd = token.end;
					pendingWidth = token.width;
				}
				break;
			}
			case Token::WORD:
			{
				double candidate = lineWidth + (hasPending ? pendingWidth : 0.0) + token.width;
				if (lineHasWord)
				{
					if (candidate <= width + EPSILON)
					{
						if (hasPending)
						{
							lineEnd = pendingEnd;
							lineWidth += pendingWidth;
							hasPending = false;
							pendingWidth = 0.0;
						}
						lineEnd = token.end;
						lineWidth += token.width;
					}
					else
					{
						lines.push_back({lineStart, lineEnd, lineWidth, false});
						hasPending = false;
						pendingWidth = 0.0;
						lineStart = token.start;
						lineEnd = token.end;
						lineWidth = token.width;
						lineHasWord = true;
					}
				}
				else
				{
					if (candidate <= width + EPSILON)
					{
						if (hasPending)
						{
							// Keep leading whitespace only when it fits with the word.
							lineStart = lineStart;
							lineEnd = token.end;
							lineWidth = candidate;
							hasPending = false;
							pendingWidth = 0.0;
						}
						else
						{
							lineStart = token.start;
							lineEnd = token.end;
							lineWidth = token.width;
						}
						lineHasWord = true;
						pendingEmptyAfterNewline = false;
					}
					else
					{
						hasPending = false;
						pendingWidth = 0.0;
						lineStart = token.start;
						lineEnd = token.end;
						lineWidth = token.width;
						lineHasWord = true;
						pendingEmptyAfterNewline = false;
					}
				}
				break;
			}
		}
	}

	if (lineHasWord)
		lines.push_back({lineStart, lineEnd, lineWidth, false});
	else if (!tokens.empty() && (lines.empty() || pendingEmptyAfterNewline))
		lines.push_back({lineStart, lineStart, 0.0, false});

	return lines;
}

bool parseAlign(lua_State *L, int idx, AlignMode &mode, std::string &name)
{
	if (lua_type(L, idx) != LUA_TSTRING)
		throw love::Exception("lovex.text.render align must be a string");

	size_t length = 0;
	const char *text = lua_tolstring(L, idx, &length);
	std::string value(text, length);
	if (value == "left")
		mode = AlignMode::LEFT;
	else if (value == "center")
		mode = AlignMode::CENTER;
	else if (value == "right")
		mode = AlignMode::RIGHT;
	else if (value == "justify")
		mode = AlignMode::JUSTIFY;
	else
		throw love::Exception("lovex.text.render align must be 'left', 'center', 'right' or 'justify'");
	name = value;
	return true;
}

void validateSpanEntry(lua_State *L, int entryIdx, int spanNumber)
{
	entryIdx = lua_absindex(L, entryIdx);
	lua_Integer length = (lua_Integer) lua_rawlen(L, entryIdx);
	if (length < 1 || length > 2)
		throw love::Exception("lovex.text.render span %d must be a list { text, style? }", spanNumber);

	lua_pushnil(L);
	while (lua_next(L, entryIdx) != 0)
	{
		if (!lua_isinteger(L, -2))
		{
			lua_pop(L, 2);
			throw love::Exception("lovex.text.render span %d must be a list { text, style? }", spanNumber);
		}
		lua_Integer key = lua_tointeger(L, -2);
		if (key < 1 || key > 2)
		{
			lua_pop(L, 2);
			throw love::Exception("lovex.text.render span %d must be a list { text, style? }", spanNumber);
		}
		lua_pop(L, 1);
	}
}

void pushLinesTable(lua_State *L, const RenderedTextImpl *view)
{
	const RenderedTextData &data = *view->data;
	size_t remaining = view->visibleCharacters;

	lua_createtable(L, (int) data.lines.size(), 0);
	int linesTable = lua_gettop(L);

	for (size_t i = 0; i < data.lines.size(); i++)
	{
		const LineData &line = data.lines[i];

		lua_createtable(L, 0, 4);
		int lineTable = lua_gettop(L);

		lua_pushnumber(L, line.y);
		lua_setfield(L, lineTable, "y");
		lua_pushnumber(L, line.width);
		lua_setfield(L, lineTable, "width");
		lua_pushnumber(L, line.height);
		lua_setfield(L, lineTable, "height");

		lua_createtable(L, (int) line.spans.size(), 0);
		int spansTable = lua_gettop(L);
		lua_Integer spanOut = 0;
		for (size_t j = 0; j < line.spans.size() && remaining > 0; j++)
		{
			const LineSpan &span = line.spans[j];
			size_t take = std::min(span.characterCount, remaining);
			if (take == 0)
				continue;

			lua_createtable(L, 0, 3);
			int spanTable = lua_gettop(L);
			std::string text = take == span.characterCount ? span.text : utf8Prefix(span.text, take);
			lua_pushlstring(L, text.data(), text.size());
			lua_setfield(L, spanTable, "text");

			const StyleEntry &style = data.styles[(size_t) span.styleIndex];
			if (style.kind == StyleKind::FUNCTION)
			{
				style.drawFn->push(L);
				lua_setfield(L, spanTable, "style");
			}
			else
			{
				style.snapshot->push(L);
				pushCloneValue(L, lua_gettop(L), 0);
				lua_remove(L, -2);
				lua_setfield(L, spanTable, "style");
			}

			lua_pushnumber(L, line.y);
			lua_setfield(L, spanTable, "y");

			lua_rawseti(L, spansTable, ++spanOut);
			remaining -= take;
		}
		lua_setfield(L, lineTable, "spans");

		lua_rawseti(L, linesTable, (lua_Integer) i + 1);
	}
}


std::shared_ptr<RenderedTextData> buildRenderedText(lua_State *L, int spansIdx, double width, double lineGap,
	graphics::Font *font, AlignMode alignMode, const std::string &alignName)
{
	spansIdx = lua_absindex(L, spansIdx);
	std::shared_ptr<RenderedTextData> impl = std::make_shared<RenderedTextData>();
	impl->font.set(font);
	impl->wrapWidth = width;
	impl->lineGap = lineGap;
	impl->align = alignMode;
	impl->alignName = alignName;

	lua_Integer spanCount = (lua_Integer) lua_rawlen(L, spansIdx);
	std::vector<uint32> cps;
	std::vector<int> cpStyle;
	std::vector<StyleEntry> styles;

	for (lua_Integer i = 1; i <= spanCount; i++)
	{
		int spanNumber = (int) i;
		lua_rawgeti(L, spansIdx, i);
		std::string spanText;
		StyleEntry style;

		if (lua_istable(L, -1))
		{
			int entry = lua_absindex(L, -1);
			validateSpanEntry(L, entry, spanNumber);

			lua_rawgeti(L, entry, 1);
			if (lua_type(L, -1) != LUA_TSTRING)
			{
				lua_pop(L, 2);
				throw love::Exception("lovex.text.render span %d text must be a string", spanNumber);
			}
			size_t textLength = 0;
			const char *text = lua_tolstring(L, -1, &textLength);
			spanText.assign(text, textLength);
			lua_pop(L, 1);

			lua_rawgeti(L, entry, 2);
			bool hasStyle = !lua_isnil(L, -1);
			if (hasStyle && lua_isfunction(L, -1))
				style = parseFunctionStyle(L, lua_gettop(L));
			else if (hasStyle && lua_istable(L, -1))
				style = parseStyle(L, lua_gettop(L), spanNumber, true);
			else if (hasStyle)
			{
				lua_pop(L, 2);
				throw love::Exception("lovex.text.render span %d style must be a function or table", spanNumber);
			}
			else
				style = parseStyle(L, 0, spanNumber, false);
			lua_pop(L, 1);
			lua_pop(L, 1); // pop span entry
		}
		else
		{
			lua_pop(L, 1);
			throw love::Exception("lovex.text.render span %d must be a list { text, style? }", spanNumber);
		}

		int styleIndex = (int) styles.size();
		styles.push_back(std::move(style));

		std::vector<uint32> spanCps;
		try
		{
			love::font::getCodepointsFromString(spanText, spanCps);
		}
		catch (love::Exception &e)
		{
			throw love::Exception("lovex.text.render span %d text %s", spanNumber, e.what());
		}
		for (uint32 cp : spanCps)
		{
			if (cp == '\r')
				continue;
			cps.push_back(cp);
			cpStyle.push_back(styleIndex);
		}
	}

	impl->styles = std::move(styles);
	if (cps.empty())
	{
		impl->totalHeight = 0.0f;
		return impl;
	}

	graphics::Graphics *gfx = requireGraphics("love.graphics must be created before calling lovex.text.render");
	float fontHeight = font->getHeight();
	impl->lineHeight = fontHeight;

	std::vector<Token> tokens = buildTokens(font, cps);
	tokens = splitLongWords(font, cps, std::move(tokens), width);
	std::vector<RawLine> rawLines = wrapTokens(tokens, cps.size(), width);

	double lineStep = (double) fontHeight + lineGap;
	impl->lines.reserve(rawLines.size());

	for (size_t i = 0; i < rawLines.size(); i++)
	{
		const RawLine &raw = rawLines[i];
		LineData line;
		line.endedByNewline = raw.endedByNewline;
		line.height = fontHeight;
		line.y = (float) (i * lineStep);

		std::vector<love::font::ColoredString> colored;
		bool hasSpace = false;
		bool functionStyle = false;
		for (size_t p = raw.start; p < raw.end;)
		{
			int styleIndex = cpStyle[p];
			size_t q = p + 1;
			while (q < raw.end && cpStyle[q] == styleIndex)
				q++;
			std::string slice = encodeSlice(cps, p, q);
			if (slice.find(' ') != std::string::npos)
				hasSpace = true;
			size_t characterCount = q - p;
			line.spans.push_back({slice, styleIndex, characterCount});
			impl->totalCharacters += characterCount;
			if (impl->styles[(size_t) styleIndex].kind == StyleKind::FUNCTION)
				functionStyle = true;
			love::font::ColoredString coloredString;
			coloredString.str = slice;
			coloredString.color = impl->styles[(size_t) styleIndex].color;
			colored.push_back(std::move(coloredString));
			p = q;
		}

		line.hasStyleFunctions = functionStyle;
		if (functionStyle)
		{
			impl->hasStyleFunctions = true;
			// Precompute each span's shaped cursor and width once at build time.
			size_t spanStart = raw.start;
			for (LineSpan &span : line.spans)
			{
				span.x = spanStart == raw.start ? 0.0f : font->getWidth(encodeSlice(cps, raw.start, spanStart));
				span.width = span.text.empty() ? 0.0f : font->getWidth(span.text);
				spanStart += span.characterCount;
			}
			std::string lineText = encodeSlice(cps, raw.start, raw.end);
			float naturalWidth = lineText.empty() ? 0.0f : font->getWidth(lineText);
			line.width = naturalWidth;
			if (alignMode == AlignMode::CENTER)
				line.xOffset = floorf((float) ((width - naturalWidth) / 2.0));
			else if (alignMode == AlignMode::RIGHT)
				line.xOffset = floorf((float) (width - naturalWidth));
			else
				line.xOffset = 0.0f;
		}
		else if (!colored.empty())
		{
			line.batch.set(gfx->newTextBatch(font, colored), Acquire::NORETAIN);
			float naturalWidth = line.batch->getWidth();
			line.width = naturalWidth;

			bool justify = alignMode == AlignMode::JUSTIFY && !raw.endedByNewline && i + 1 < rawLines.size() && hasSpace;
			if (justify && naturalWidth < (float) width - EPSILON)
			{
				line.justified = true;
				line.batch->set(colored, (float) width, graphics::Font::ALIGN_JUSTIFY);
				line.xOffset = 0.0f;
			}
			else if (alignMode == AlignMode::CENTER)
				line.xOffset = floorf((float) ((width - naturalWidth) / 2.0));
			else if (alignMode == AlignMode::RIGHT)
				line.xOffset = floorf((float) (width - naturalWidth));
			else
				line.xOffset = 0.0f;
		}
		else
		{
			line.width = 0.0f;
			line.xOffset = 0.0f;
		}

		impl->lines.push_back(std::move(line));
	}

	impl->totalHeight = (float) (((double) impl->lines.size() - 1.0) * lineStep + (double) fontHeight);
	return impl;
}

int renderedTextGc(lua_State *L)
{
	RenderedTextUser *user = static_cast<RenderedTextUser *>(luaL_testudata(L, 1, RENDERED_TEXT_MT));
	if (user != nullptr && user->magic == RENDERED_TEXT_MAGIC && user->impl != nullptr)
	{
		delete user->impl;
		user->impl = nullptr;
		user->magic = 0;
	}
	return 0;
}

int animatedTextGc(lua_State *L)
{
	AnimatedTextUser *user = static_cast<AnimatedTextUser *>(luaL_testudata(L, 1, ANIMATED_TEXT_MT));
	if (user != nullptr && user->magic == ANIMATED_TEXT_MAGIC && user->impl != nullptr)
	{
		delete user->impl;
		user->impl = nullptr;
		user->magic = 0;
	}
	return 0;
}

int w_render(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		requireGraphics("love.graphics must be created before calling lovex.text.render");

		if (lua_type(L, 1) != LUA_TTABLE)
			throw love::Exception("lovex.text.render spans must be a table");

		if (lua_type(L, 2) != LUA_TNUMBER)
			throw love::Exception("lovex.text.render width must be a positive finite number");
		double width = lua_tonumber(L, 2);
		if (!std::isfinite(width) || width <= 0.0)
			throw love::Exception("lovex.text.render width must be a positive finite number");

		if (lua_type(L, 3) != LUA_TNUMBER)
			throw love::Exception("lovex.text.render lineGap must be a non-negative finite number");
		double lineGap = lua_tonumber(L, 3);
		if (!std::isfinite(lineGap) || lineGap < 0.0)
			throw love::Exception("lovex.text.render lineGap must be a non-negative finite number");

		graphics::Font *font = luax_totype<graphics::Font>(L, 4);
		if (font == nullptr)
			throw love::Exception("lovex.text.render font must be a love.graphics.Font");

		AlignMode alignMode = AlignMode::LEFT;
		std::string alignName = "left";
		if (!lua_isnoneornil(L, 5))
			parseAlign(L, 5, alignMode, alignName);

		std::shared_ptr<RenderedTextData> data = buildRenderedText(L, 1, width, lineGap, font, alignMode, alignName);
		RenderedTextImpl *view = new RenderedTextImpl();
		view->data = std::move(data);
		pushRenderedText(L, view);
		resultCount = 1;
	});
	return resultCount;
}

void drawLineBatch(graphics::Graphics *gfx, graphics::TextBatch *batch, float x, float y)
{
	if (batch == nullptr)
		return;
	Matrix4 matrix;
	matrix.translate(x, y);
	gfx->draw(batch, matrix);
}

void callStyleFunction(lua_State *L, const StyleEntry &style, const std::string &text, double x, double y)
{
	int base = lua_gettop(L);
	style.drawFn->push(L);
	lua_pushlstring(L, text.data(), text.size());
	lua_pushnumber(L, x);
	lua_pushnumber(L, y);
	if (lua_pcall(L, 3, 0, 0) != LUA_OK)
	{
		std::string message = "failed";
		if (lua_type(L, -1) == LUA_TSTRING)
			message = lua_tostring(L, -1);
		lua_settop(L, base);
		throw love::Exception("lovex.text style function failed: %s", message.c_str());
	}
	lua_settop(L, base);
}

void drawStyledSpan(lua_State *L, graphics::Graphics *gfx, const RenderedTextData &data,
	const LineSpan &span, const std::string &visibleText, float x, float y)
{
	const StyleEntry &style = data.styles[(size_t) span.styleIndex];
	if (style.kind == StyleKind::FUNCTION)
		callStyleFunction(L, style, visibleText, x, y);
	else
	{
		std::vector<love::font::ColoredString> strings;
		love::font::ColoredString entry;
		entry.str = visibleText;
		entry.color = style.color;
		strings.push_back(std::move(entry));
		Matrix4 matrix;
		matrix.translate(x, y);
		gfx->print(strings, matrix);
	}
}

void drawFunctionLine(lua_State *L, graphics::Graphics *gfx, const RenderedTextData &data,
	const LineData &line, float x, float y, size_t limit)
{
	size_t remaining = limit;
	for (const LineSpan &span : line.spans)
	{
		if (remaining == 0)
			break;
		size_t take = remaining == ALL_CHARACTERS ? span.characterCount : std::min(span.characterCount, remaining);
		if (take == 0)
			continue;
		std::string text = take == span.characterCount ? span.text : utf8Prefix(span.text, take);
		drawStyledSpan(L, gfx, data, span, text, x + span.x, y);
		if (remaining != ALL_CHARACTERS)
		{
			remaining -= take;
			if (take < span.characterCount)
				break;
		}
	}
}

int w_RenderedText_draw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		RenderedTextImpl *view = checkRenderedText(L, 1);
		const RenderedTextData &data = *view->data;
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before drawing a lovex.text.RenderedText");

		if (lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TNUMBER)
			throw love::Exception("lovex.text.RenderedText:draw x and y must be finite numbers");
		double x = lua_tonumber(L, 2);
		double y = lua_tonumber(L, 3);
		if (!std::isfinite(x) || !std::isfinite(y))
			throw love::Exception("lovex.text.RenderedText:draw x and y must be finite numbers");

		const char *mode = "topleft";
		if (lua_gettop(L) >= 4 && !lua_isnil(L, 4))
		{
			if (lua_type(L, 4) != LUA_TSTRING)
				throw love::Exception("lovex.text.RenderedText:draw mode must be a string");
			mode = lua_tostring(L, 4);
		}

		if (std::strcmp(mode, "topleft") == 0) {}
		else if (std::strcmp(mode, "top") == 0)
			x -= data.wrapWidth * 0.5;
		else if (std::strcmp(mode, "topright") == 0)
			x -= data.wrapWidth;
		else if (std::strcmp(mode, "left") == 0)
			y -= data.totalHeight * 0.5;
		else if (std::strcmp(mode, "center") == 0)
		{
			x -= data.wrapWidth * 0.5;
			y -= data.totalHeight * 0.5;
		}
		else if (std::strcmp(mode, "right") == 0)
		{
			x -= data.wrapWidth;
			y -= data.totalHeight * 0.5;
		}
		else if (std::strcmp(mode, "botleft") == 0)
			y -= data.totalHeight;
		else if (std::strcmp(mode, "bot") == 0)
		{
			x -= data.wrapWidth * 0.5;
			y -= data.totalHeight;
		}
		else if (std::strcmp(mode, "botright") == 0)
		{
			x -= data.wrapWidth;
			y -= data.totalHeight;
		}
		else
			throw love::Exception("lovex.text.RenderedText:draw mode must be one of topleft, top, topright, left, center, right, botleft, bot, botright");

		graphics::Font *previousFont = nullptr;
		bool changedFont = false;
		if (data.hasStyleFunctions)
		{
			previousFont = gfx->getFont();
			gfx->setFont(data.font.get());
			changedFont = true;
		}

		try
		{
			if (view->visibleCharacters == ALL_CHARACTERS)
			{
				for (const LineData &line : data.lines)
				{
					if (line.batch)
						drawLineBatch(gfx, line.batch.get(), (float) x + line.xOffset, (float) y + line.y);
					else if (line.hasStyleFunctions)
						drawFunctionLine(L, gfx, data, line, (float) x + line.xOffset, (float) y + line.y, ALL_CHARACTERS);
				}
			}
			else
			{
				size_t remaining = view->visibleCharacters;
				for (size_t i = 0; i < data.lines.size() && remaining > 0; i++)
				{
					const LineData &line = data.lines[i];
					size_t lineCharacters = 0;
					for (const LineSpan &span : line.spans)
						lineCharacters += span.characterCount;

					if (remaining >= lineCharacters)
					{
						if (line.batch)
							drawLineBatch(gfx, line.batch.get(), (float) x + line.xOffset, (float) y + line.y);
						else if (line.hasStyleFunctions)
							drawFunctionLine(L, gfx, data, line, (float) x + line.xOffset, (float) y + line.y, ALL_CHARACTERS);
						remaining -= lineCharacters;
						continue;
					}

					if (line.batch)
					{
						// Partially visible native line: cached prefix batch at the full line's offset.
						if (view->partialCacheVisible != view->visibleCharacters || view->partialCacheLine != i || !view->partialBatch)
						{
							std::vector<love::font::ColoredString> colored;
							size_t left = remaining;
							for (const LineSpan &span : line.spans)
							{
								if (left == 0)
									break;
								size_t take = std::min(span.characterCount, left);
								love::font::ColoredString entry;
								entry.str = take == span.characterCount ? span.text : utf8Prefix(span.text, take);
								entry.color = data.styles[(size_t) span.styleIndex].color;
								colored.push_back(std::move(entry));
								left -= take;
							}
							if (!colored.empty())
								view->partialBatch.set(gfx->newTextBatch(data.font.get(), colored), Acquire::NORETAIN);
							else
								view->partialBatch.set(nullptr);
							view->partialCacheVisible = view->visibleCharacters;
							view->partialCacheLine = i;
						}
						drawLineBatch(gfx, view->partialBatch.get(), (float) x + line.xOffset, (float) y + line.y);
					}
					else if (line.hasStyleFunctions)
						drawFunctionLine(L, gfx, data, line, (float) x + line.xOffset, (float) y + line.y, remaining);
					break;
				}
			}
		}
		catch (...)
		{
			if (changedFont)
				gfx->setFont(previousFont);
			throw;
		}

		if (changedFont)
			gfx->setFont(previousFont);
	});
	return 0;
}

int w_RenderedText_height(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		RenderedTextImpl *view = checkRenderedText(L, 1);
		lua_pushnumber(L, view->data->totalHeight);
		resultCount = 1;
	});
	return resultCount;
}

int w_RenderedText_typewriter(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		RenderedTextImpl *view = checkRenderedText(L, 1);
		if (lua_type(L, 2) != LUA_TNUMBER)
			throw love::Exception("lovex.text.RenderedText:typewriter charsPerSec must be a non-negative finite number");
		double charsPerSec = lua_tonumber(L, 2);
		if (!std::isfinite(charsPerSec) || charsPerSec < 0.0)
			throw love::Exception("lovex.text.RenderedText:typewriter charsPerSec must be a non-negative finite number");

		AnimatedTextImpl *anim = new AnimatedTextImpl();
		anim->kind = AnimatedTextImpl::Kind::TYPEWRITER;
		anim->data = view->data;
		anim->charsPerSec = charsPerSec;
		anim->totalCharacters = view->data->totalCharacters;
		pushAnimatedText(L, anim);
		resultCount = 1;
	});
	return resultCount;
}

int w_RenderedText_index(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		RenderedTextImpl *view = checkRenderedText(L, 1);
		const RenderedTextData &data = *view->data;
		if (lua_type(L, 2) != LUA_TSTRING)
		{
			lua_pushnil(L);
			resultCount = 1;
			return;
		}
		const char *key = lua_tostring(L, 2);
		if (std::strcmp(key, "draw") == 0)
		{
			lua_pushcfunction(L, w_RenderedText_draw);
			resultCount = 1;
		}
		else if (std::strcmp(key, "height") == 0)
		{
			lua_pushcfunction(L, w_RenderedText_height);
			resultCount = 1;
		}
		else if (std::strcmp(key, "typewriter") == 0)
		{
			lua_pushcfunction(L, w_RenderedText_typewriter);
			resultCount = 1;
		}
		else if (std::strcmp(key, "lines") == 0)
		{
			pushLinesTable(L, view);
			resultCount = 1;
		}
		else if (std::strcmp(key, "width") == 0)
		{
			lua_pushnumber(L, data.wrapWidth);
			resultCount = 1;
		}
		else if (std::strcmp(key, "lineGap") == 0)
		{
			lua_pushnumber(L, data.lineGap);
			resultCount = 1;
		}
		else if (std::strcmp(key, "align") == 0)
		{
			lua_pushlstring(L, data.alignName.data(), data.alignName.size());
			resultCount = 1;
		}
		else if (std::strcmp(key, "lineHeight") == 0)
		{
			lua_pushnumber(L, data.lineHeight);
			resultCount = 1;
		}
		else if (std::strcmp(key, "font") == 0)
		{
			luax_pushtype(L, data.font.get());
			resultCount = 1;
		}
		else
		{
			lua_pushnil(L);
			resultCount = 1;
		}
	});
	return resultCount;
}

int w_RenderedText_newindex(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		checkRenderedText(L, 1);
		throw love::Exception("lovex.text.RenderedText fields are read-only");
	});
	return 0;
}

int callAnimated(lua_State *L, int selfIdx, int timeIdx)
{
	AnimatedTextImpl *impl = checkAnimatedText(L, selfIdx);
	if (lua_type(L, timeIdx) != LUA_TNUMBER)
		throw love::Exception("lovex.text.AnimatedText time must be a finite number");
	double time = lua_tonumber(L, timeIdx);
	if (!std::isfinite(time))
		throw love::Exception("lovex.text.AnimatedText time must be a finite number");

	if (impl->kind == AnimatedTextImpl::Kind::FUNCTION)
	{
		int base = lua_gettop(L);
		impl->fn->push(L);
		lua_pushnumber(L, time);
		if (lua_pcall(L, 1, 1, 0) != LUA_OK)
		{
			std::string message = "function failed";
			if (lua_type(L, -1) == LUA_TSTRING)
				message = lua_tostring(L, -1);
			lua_settop(L, base);
			throw love::Exception("lovex.text.AnimatedText function failed: %s", message.c_str());
		}
		if (!isRenderedTextUserdata(L, lua_gettop(L)))
		{
			lua_settop(L, base);
			throw love::Exception("lovex.text.AnimatedText function must return a lovex.text.RenderedText");
		}
		return 1;
	}

	size_t total = impl->data->totalCharacters;
	size_t visible = 0;
	if (total > 0 && time >= 0.0)
	{
		if (impl->charsPerSec <= 0.0)
			visible = total;
		else
		{
			double steps = floor(time * impl->charsPerSec);
			if (steps >= (double) total)
				visible = total;
			else
			{
				visible = (size_t) steps + 1;
				if (visible > total)
					visible = total;
			}
		}
	}

	if (impl->hasCachedView && impl->cachedVisible == visible)
	{
		impl->cachedView->push(L);
		return 1;
	}

	RenderedTextImpl *view = new RenderedTextImpl();
	view->data = impl->data;
	view->visibleCharacters = visible;
	pushRenderedText(L, view);
	impl->cachedView = std::make_unique<Reference>(L);
	impl->hasCachedView = true;
	impl->cachedVisible = visible;
	impl->cachedView->push(L);
	return 1;
}

int w_AnimatedText_call(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		resultCount = callAnimated(L, 1, 2);
	});
	return resultCount;
}

int w_AnimatedText_render(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		resultCount = callAnimated(L, 1, 2);
	});
	return resultCount;
}

int w_AnimatedText_index(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		checkAnimatedText(L, 1);
		if (lua_type(L, 2) == LUA_TSTRING && std::strcmp(lua_tostring(L, 2), "render") == 0)
		{
			lua_pushcfunction(L, w_AnimatedText_render);
			resultCount = 1;
		}
		else
		{
			lua_pushnil(L);
			resultCount = 1;
		}
	});
	return resultCount;
}

int w_AnimatedText_newindex(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		checkAnimatedText(L, 1);
		throw love::Exception("lovex.text.AnimatedText fields are read-only");
	});
	return 0;
}

int w_newAnimated(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (!lua_isfunction(L, 1))
			throw love::Exception("lovex.text.newAnimated f must be a function");
		AnimatedTextImpl *anim = new AnimatedTextImpl();
		anim->kind = AnimatedTextImpl::Kind::FUNCTION;
		lua_pushvalue(L, 1);
		anim->fn = std::make_unique<Reference>(L);
		pushAnimatedText(L, anim);
		resultCount = 1;
	});
	return resultCount;
}

void readStyleCallArgs(lua_State *L, std::string &text, double &x, double &y)
{
	if (lua_type(L, 1) != LUA_TSTRING)
		throw love::Exception("lovex.text style function text must be a string");
	size_t length = 0;
	const char *raw = lua_tolstring(L, 1, &length);
	text.assign(raw, length);

	if (lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TNUMBER)
		throw love::Exception("lovex.text style function x and y must be finite numbers");
	x = lua_tonumber(L, 2);
	y = lua_tonumber(L, 3);
	if (!std::isfinite(x) || !std::isfinite(y))
		throw love::Exception("lovex.text style function x and y must be finite numbers");
}

void printStyledString(graphics::Graphics *gfx, const std::string &text, double x, double y, const Colorf &color)
{
	std::vector<love::font::ColoredString> strings;
	love::font::ColoredString entry;
	entry.str = text;
	entry.color = color;
	strings.push_back(std::move(entry));
	Matrix4 matrix;
	matrix.translate((float) x, (float) y);
	gfx->print(strings, matrix);
}

void drawPerGlyphStyle(graphics::Graphics *gfx, const std::string &text, double x, double y,
	const std::function<void(size_t, float, double &, double &)> &offsetFn)
{
	graphics::Font *font = gfx->getFont();
	love::font::ColoredString entry;
	entry.str = text;
	entry.color = Colorf(1.0f, 1.0f, 1.0f, 1.0f);
	std::vector<love::font::ColoredString> strings;
	strings.push_back(std::move(entry));
	love::font::ColoredCodepoints codepoints;
	love::font::getCodepointsFromString(strings, codepoints);

	std::vector<graphics::Font::GlyphVertex> vertices;
	std::vector<graphics::Font::DrawCommand> commands = font->generateVertices(
		codepoints, Range(), gfx->getColor(), vertices);

	size_t glyphIndex = 0;
	for (size_t i = 0; i + 3 < vertices.size(); i += 4, glyphIndex++)
	{
		float centerX = (vertices[i].x + vertices[i + 2].x) * 0.5f;
		double dx = 0.0, dy = 0.0;
		offsetFn(glyphIndex, centerX, dx, dy);
		for (size_t j = 0; j < 4; j++)
		{
			vertices[i + j].x += (float) dx;
			vertices[i + j].y += (float) dy;
		}
	}

	Matrix4 matrix;
	matrix.translate((float) x, (float) y);
	font->printVertices(gfx, matrix, commands, vertices);
}

int styleColorDraw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before drawing a text style");
		std::string text;
		double x = 0.0, y = 0.0;
		readStyleCallArgs(L, text, x, y);
		Colorf color(
			(float) lua_tonumber(L, lua_upvalueindex(1)),
			(float) lua_tonumber(L, lua_upvalueindex(2)),
			(float) lua_tonumber(L, lua_upvalueindex(3)),
			(float) lua_tonumber(L, lua_upvalueindex(4)));
		printStyledString(gfx, text, x, y, color);
	});
	return 0;
}

int styleWaveDraw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before drawing a text style");
		std::string text;
		double x = 0.0, y = 0.0;
		readStyleCallArgs(L, text, x, y);
		double amplitude = lua_tonumber(L, lua_upvalueindex(1));
		double wavelength = lua_tonumber(L, lua_upvalueindex(2));
		double speed = lua_tonumber(L, lua_upvalueindex(3));
		double phaseOffset = lua_tonumber(L, lua_upvalueindex(4));
		double time = love::timer::Timer::getTime();

		drawPerGlyphStyle(gfx, text, x, y, [&](size_t, float centerX, double &dx, double &dy) {
			dx = 0.0;
			dy = amplitude * std::sin(2.0 * PI * ((x + centerX) / wavelength + time * speed) + phaseOffset);
		});
	});
	return 0;
}

int styleShakeDraw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		graphics::Graphics *gfx = requireGraphics("love.graphics must be created before drawing a text style");
		std::string text;
		double x = 0.0, y = 0.0;
		readStyleCallArgs(L, text, x, y);
		double amplitude = lua_tonumber(L, lua_upvalueindex(1));
		double speed = lua_tonumber(L, lua_upvalueindex(2));
		double seed = lua_tonumber(L, lua_upvalueindex(3));
		double time = love::timer::Timer::getTime();
		uint32_t tick = 0;
		if (speed > 0.0)
		{
			double ticks = floor(time * speed);
			ticks = fmod(ticks, 4294967296.0);
			if (ticks < 0.0)
				ticks += 4294967296.0;
			tick = (uint32_t) ticks;
		}
		uint32_t seedBits = (uint32_t) (int64_t) seed;
		auto hash = [](uint32_t value) {
			value ^= value >> 16;
			value *= 0x7feb352du;
			value ^= value >> 15;
			value *= 0x846ca68bu;
			value ^= value >> 16;
			return (double) value / 4294967296.0;
		};

		drawPerGlyphStyle(gfx, text, x, y, [&](size_t index, float, double &dx, double &dy) {
			uint32_t hx = seedBits ^ ((uint32_t) index * 2654435761u) ^ (tick * 2246822519u);
			uint32_t hy = (seedBits + 0x9e3779b9u) ^ ((uint32_t) index * 40503u) ^ (tick * 3266489917u);
			dx = (hash(hx) * 2.0 - 1.0) * amplitude;
			dy = (hash(hy) * 2.0 - 1.0) * amplitude;
		});
	});
	return 0;
}

double readStyleParam(lua_State *L, int table, const char *key, double defaultValue, const char *context)
{
	lua_getfield(L, table, key);
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return defaultValue;
	}
	if (lua_type(L, -1) != LUA_TNUMBER)
	{
		lua_pop(L, 1);
		throw love::Exception("%s %s must be a finite number", context, key);
	}
	double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(value))
		throw love::Exception("%s %s must be a finite number", context, key);
	return value;
}

void validateStyleParams(lua_State *L, int table, const char *const *allowed, size_t count, const char *context)
{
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
		for (size_t i = 0; i < count; i++)
		{
			if (std::strcmp(key, allowed[i]) == 0)
			{
				known = true;
				break;
			}
		}
		if (!known)
		{
			std::string field(key);
			lua_pop(L, 2);
			throw love::Exception("unknown %s field '%s'", context, field.c_str());
		}
		lua_pop(L, 1);
	}
}

int w_style_color(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		if (lua_isnoneornil(L, 1))
			throw love::Exception("lovex.text.style.color color must be a table");
		float color[4] = {1, 1, 1, 1};
		readColorValue(L, 1, "lovex.text.style.color color", color);
		for (int i = 0; i < 4; i++)
			lua_pushnumber(L, color[i]);
		lua_pushcclosure(L, styleColorDraw, 4);
		resultCount = 1;
	});
	return resultCount;
}

int w_style_wave(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		const char *context = "lovex.text.style.wave";
		double amplitude = 2.0, wavelength = 24.0, speed = 1.0, phase = 0.0;
		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_istable(L, 1))
				throw love::Exception("%s params must be a table", context);
			static const char *const allowed[] = {"amplitude", "wavelength", "speed", "phase"};
			validateStyleParams(L, 1, allowed, 4, context);
			amplitude = readStyleParam(L, 1, "amplitude", amplitude, context);
			wavelength = readStyleParam(L, 1, "wavelength", wavelength, context);
			speed = readStyleParam(L, 1, "speed", speed, context);
			phase = readStyleParam(L, 1, "phase", phase, context);
		}
		if (amplitude < 0.0)
			throw love::Exception("%s amplitude must be non-negative", context);
		if (wavelength <= 0.0)
			throw love::Exception("%s wavelength must be positive", context);
		lua_pushnumber(L, amplitude);
		lua_pushnumber(L, wavelength);
		lua_pushnumber(L, speed);
		lua_pushnumber(L, phase);
		lua_pushcclosure(L, styleWaveDraw, 4);
		resultCount = 1;
	});
	return resultCount;
}

int w_style_shake(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		const char *context = "lovex.text.style.shake";
		double amplitude = 2.0, speed = 30.0, seed = 0.0;
		if (!lua_isnoneornil(L, 1))
		{
			if (!lua_istable(L, 1))
				throw love::Exception("%s params must be a table", context);
			static const char *const allowed[] = {"amplitude", "speed", "seed"};
			validateStyleParams(L, 1, allowed, 3, context);
			amplitude = readStyleParam(L, 1, "amplitude", amplitude, context);
			speed = readStyleParam(L, 1, "speed", speed, context);
			seed = readStyleParam(L, 1, "seed", seed, context);
		}
		if (amplitude < 0.0)
			throw love::Exception("%s amplitude must be non-negative", context);
		if (speed < 0.0)
			throw love::Exception("%s speed must be non-negative", context);
		lua_pushnumber(L, amplitude);
		lua_pushnumber(L, speed);
		lua_pushnumber(L, seed);
		lua_pushcclosure(L, styleShakeDraw, 3);
		resultCount = 1;
	});
	return resultCount;
}

const luaL_Reg styleFunctions[] = {
	{"color", w_style_color},
	{"wave", w_style_wave},
	{"shake", w_style_shake},
	{0, 0}
};

void initRenderedTextMethods(lua_State *L)
{
	if (luaL_newmetatable(L, RENDERED_TEXT_MT))
	{
		lua_pushcfunction(L, renderedTextGc);
		lua_setfield(L, -2, "__gc");
		lua_pushcfunction(L, w_RenderedText_index);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, w_RenderedText_newindex);
		lua_setfield(L, -2, "__newindex");
	}
	lua_pop(L, 1);
}

void initAnimatedTextMethods(lua_State *L)
{
	if (luaL_newmetatable(L, ANIMATED_TEXT_MT))
	{
		lua_pushcfunction(L, animatedTextGc);
		lua_setfield(L, -2, "__gc");
		lua_pushcfunction(L, w_AnimatedText_index);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, w_AnimatedText_newindex);
		lua_setfield(L, -2, "__newindex");
		lua_pushcfunction(L, w_AnimatedText_call);
		lua_setfield(L, -2, "__call");
	}
	lua_pop(L, 1);
}

const luaL_Reg textFunctions[] = {
	{"render", w_render},
	{"newAnimated", w_newAnimated},
	{0, 0}
};

} // namespace

} // lovex
} // love

extern "C" int luaopen_lovex_text(lua_State *L)
{
	love::lovex::initRenderedTextMethods(L);
	love::lovex::initAnimatedTextMethods(L);

	love::luax_insistglobal(L, "lovex");
	int lovexIndex = lua_gettop(L);

	lua_newtable(L);
	int moduleIndex = lua_gettop(L);
	luaL_setfuncs(L, love::lovex::textFunctions, 0);

	lua_newtable(L);
	luaL_setfuncs(L, love::lovex::styleFunctions, 0);
	lua_setfield(L, moduleIndex, "style");

	lua_pushvalue(L, moduleIndex);
	lua_setfield(L, lovexIndex, "text");
	lua_remove(L, lovexIndex);
	return 1;
}
