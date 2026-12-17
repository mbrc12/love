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
#include "ImGui.h"
#include "DebugServer.h"

#include "common/Exception.h"
#include "common/Object.h"

// Dear ImGui
#include "libraries/imgui/imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace love
{
namespace lovex
{

struct DebugUIState
{
	bool enabled = false;
	bool visible = true;
	bool ownsContext = false;
	int attachedRef = LUA_NOREF;
	ImGuiContext *attached = nullptr;
	StrongRef<ImGuiContext> owned;
	bool ownedFrameActive = false;

	std::string windowTitle = "Debug";
	bool hasPos = false;
	float posX = 0.0f;
	float posY = 0.0f;
	bool hasSize = false;
	float width = 520.0f;
	float height = 420.0f;
	bool hasCollapsed = false;
	bool collapsed = false;
	bool windowOpen = true;

	std::string logFilter;
	std::string traceFilter;
	std::string captureStatus;
	std::string stateText;
	std::string questionResult;
	std::string questionArgs = "{}";
	int selectedCaptureId = 0;
	int selectedSample = 1;
	int selectedQuestion = -1;
};

namespace
{

DebugUIState *getUiState(lua_State *L)
{
	return getDebugState(L).ui;
}

int inputTextResizeCallback(ImGuiInputTextCallbackData *data)
{
	if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
	{
		std::string *str = static_cast<std::string *>(data->UserData);
		str->resize((size_t) data->BufTextLen);
		data->Buf = (char *) str->c_str();
		data->BufSize = (int) str->capacity() + 1;
	}
	return 0;
}

bool inputTextString(const char *label, std::string *value)
{
	return ImGui::InputText(label, (char *) value->c_str(), value->capacity() + 1, ImGuiInputTextFlags_CallbackResize, inputTextResizeCallback, value);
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
			throw love::Exception("UI.enable %s must be a boolean", name);
		}
		result = lua_toboolean(L, -1) != 0;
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

void refreshState(lua_State *L, DebugUIState *ui)
{
	DebugState &state = getDebugState(L);
	std::vector<std::string> names;
	for (const auto &provider : state.providers)
		names.push_back(provider.name);
	DebugValue errors = DebugValue::makeObject();
	bool hasErrors = false;
	DebugValue values = sampleDebugProviders(L, names, DebugSerializeOptions(), &errors, hasErrors);
	ui->stateText = prettyDebugValue(values, 6, 200, 256, true, false);
	if (hasErrors)
		ui->stateText += "\nerrors: " + prettyDebugValue(errors, 4, 100, 256, true, false);
}

void drawDebugWindow(lua_State *L, DebugUIState *ui)
{
	DebugState &state = getDebugState(L);
	ImGuiWindowFlags flags = ImGuiWindowFlags_None;
	if (ui->hasPos)
		ImGui::SetNextWindowPos(ImVec2(ui->posX, ui->posY), ImGuiCond_FirstUseEver);
	if (ui->hasSize)
		ImGui::SetNextWindowSize(ImVec2(ui->width, ui->height), ImGuiCond_FirstUseEver);
	if (ui->hasCollapsed)
		ImGui::SetNextWindowCollapsed(ui->collapsed, ImGuiCond_FirstUseEver);
	bool open = ui->windowOpen;
	bool visible = ImGui::Begin(ui->windowTitle.c_str(), &open, flags);
	ui->windowOpen = open;
	if (!open)
		ui->visible = false;
	if (!visible)
	{
		ImGui::End();
		return;
	}

	ImGui::Text("Frame: %llu  Time: %.3f s  FPS: %.0f", (unsigned long long) state.frame, state.time,
		state.lastDt > 0.0 ? 1.0 / state.lastDt : 0.0);
	ImGui::Text("Log level: %s", debugLogLevelName(state.level));
	if (state.activeCapture && state.activeCapture->active)
		ImGui::Text("Capture #%llu '%s' (%zu samples)", (unsigned long long) state.activeCapture->id,
			state.activeCapture->name.c_str(), state.activeCapture->samples.size());
	else
		ImGui::TextUnformatted("No active capture");
	if (!state.servers.empty())
		ImGui::Text("Server: %s", state.servers.front()->getURL().c_str());
	ImGui::Separator();

	if (ImGui::CollapsingHeader("Logs", ImGuiTreeNodeFlags_DefaultOpen))
	{
		inputTextString("Filter", &ui->logFilter);
		ImGui::BeginChild("logs_panel", ImVec2(0, 120), ImGuiChildFlags_Borders);
		int shown = 0;
		for (auto it = state.logs.rbegin(); it != state.logs.rend() && shown < 200; ++it)
		{
			if (!ui->logFilter.empty() && it->message.find(ui->logFilter) == std::string::npos)
				continue;
			std::string line = std::string("[") + debugLogLevelName(it->level) + "] " + it->message;
			ImGui::TextUnformatted(line.c_str());
			shown++;
		}
		ImGui::EndChild();
	}

	if (ImGui::CollapsingHeader("Traces"))
	{
		inputTextString("Category", &ui->traceFilter);
		ImGui::BeginChild("traces_panel", ImVec2(0, 100), ImGuiChildFlags_Borders);
		int shown = 0;
		for (auto it = state.traces.rbegin(); it != state.traces.rend() && shown < 200; ++it)
		{
			if (!ui->traceFilter.empty() && it->category != ui->traceFilter)
				continue;
			char line[512];
			if (it->hasDuration)
				snprintf(line, sizeof(line), "%s%s  %.3f ms", it->isSpan ? "span " : "event ", it->name.c_str(), it->duration * 1000.0);
			else
				snprintf(line, sizeof(line), "%s%s", it->isSpan ? "span " : "event ", it->name.c_str());
			ImGui::TextUnformatted(line);
			shown++;
		}
		ImGui::EndChild();
	}

	if (ImGui::CollapsingHeader("State", ImGuiTreeNodeFlags_DefaultOpen))
	{
		if (ImGui::Button("Refresh"))
			refreshState(L, ui);
		if (!ui->stateText.empty())
		{
			ImGui::BeginChild("state_panel", ImVec2(0, 110), ImGuiChildFlags_Borders);
			ImGui::TextUnformatted(ui->stateText.c_str());
			ImGui::EndChild();
		}
	}

	if (ImGui::CollapsingHeader("Captures"))
	{
		if (state.activeCapture && state.activeCapture->active)
		{
			if (ImGui::Button("Snapshot"))
			{
				try
				{
					int index = 0;
					addDebugCaptureSample(L, *state.activeCapture, nullptr, &index);
					ui->captureStatus = "snapshot " + std::to_string(index);
				}
				catch (const std::exception &e)
				{
					ui->captureStatus = e.what();
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("Stop"))
			{
				try
				{
					finishDebugCapture(state, *state.activeCapture, nullptr);
					ui->captureStatus = "capture stopped";
				}
				catch (const std::exception &e)
				{
					ui->captureStatus = e.what();
				}
			}
		}
		else
		{
			if (ImGui::Button("Start capture"))
			{
				try
				{
					DebugCaptureOptions options;
					for (const auto &provider : state.providers)
						options.providers.push_back(provider.name);
					auto capture = startDebugCapture(L, options);
					ui->selectedCaptureId = (int) capture->id;
					ui->selectedSample = 1;
					ui->captureStatus = "capture started";
				}
				catch (const std::exception &e)
				{
					ui->captureStatus = e.what();
				}
			}
		}
		if (!ui->captureStatus.empty())
			ImGui::TextUnformatted(ui->captureStatus.c_str());

		ImGui::BeginChild("capture_list", ImVec2(0, 70), ImGuiChildFlags_Borders);
		for (const auto &capture : state.captures)
		{
			char label[256];
			snprintf(label, sizeof(label), "#%llu %s", (unsigned long long) capture->id, capture->name.c_str());
			bool selected = ui->selectedCaptureId == (int) capture->id;
			if (ImGui::Selectable(label, selected))
			{
				ui->selectedCaptureId = (int) capture->id;
				ui->selectedSample = 1;
			}
		}
		if (state.activeCapture && state.activeCapture->active)
		{
			auto &capture = state.activeCapture;
			char label[256];
			snprintf(label, sizeof(label), "#%llu %s (active)", (unsigned long long) capture->id, capture->name.c_str());
			ImGui::Selectable(label, ui->selectedCaptureId == (int) capture->id);
		}
		ImGui::EndChild();

		auto capture = findDebugCapture(state, (uint64_t) std::max(0, ui->selectedCaptureId));
		if (capture && !capture->samples.empty())
		{
			if (ui->selectedSample < 1) ui->selectedSample = 1;
			if (ui->selectedSample > (int) capture->samples.size()) ui->selectedSample = (int) capture->samples.size();
			if (ImGui::Button("Prev sample"))
				ui->selectedSample = std::max(1, ui->selectedSample - 1);
			ImGui::SameLine();
			if (ImGui::Button("Next sample"))
				ui->selectedSample = std::min((int) capture->samples.size(), ui->selectedSample + 1);
			ImGui::SameLine();
			ImGui::Text("Sample %d / %zu", ui->selectedSample, capture->samples.size());
			const DebugSample &sample = capture->samples[(size_t) ui->selectedSample - 1];
			std::string text = prettyDebugValue(sample.values, 6, 200, 256, true, false);
			if (ui->selectedSample > 1)
			{
				auto diff = diffDebugValues(capture->samples[(size_t) ui->selectedSample - 2].values, sample.values);
				DebugValue diffArray = DebugValue::makeArray();
				for (const auto &entry : diff)
				{
					DebugValue item = DebugValue::makeObject();
					item.setField("path", DebugValue::makeString(entry.path));
					item.setField("kind", DebugValue::makeString(entry.kind));
					if (entry.hasBefore) item.setField("before", entry.before);
					if (entry.hasAfter) item.setField("after", entry.after);
					diffArray.array.push_back(std::move(item));
				}
				text += "\ndiff previous: " + prettyDebugValue(diffArray, 5, 100, 256, true, true);
			}
			ImGui::BeginChild("sample_panel", ImVec2(0, 120), ImGuiChildFlags_Borders);
			ImGui::TextUnformatted(text.c_str());
			ImGui::EndChild();
		}
	}

	if (ImGui::CollapsingHeader("Questions"))
	{
		for (int i = 0; i < (int) state.questions.size(); i++)
		{
			const auto &question = state.questions[(size_t) i];
			if (ImGui::Selectable(question.name.c_str(), ui->selectedQuestion == i))
				ui->selectedQuestion = i;
		}
		if (ui->selectedQuestion >= (int) state.questions.size())
			ui->selectedQuestion = (int) state.questions.size() - 1;
		inputTextString("Args JSON", &ui->questionArgs);
		if (ImGui::Button("Run question") && ui->selectedQuestion >= 0 && ui->selectedQuestion < (int) state.questions.size())
		{
			const std::string &name = state.questions[(size_t) ui->selectedQuestion].name;
			DebugValue args;
			bool hasArgs = false;
			bool argsReady = true;
			std::string error;
			std::string text = ui->questionArgs;
			if (text.find_first_not_of(" \t\r\n") != std::string::npos)
			{
				if (!parseJsonDebugValue(text, args, error))
				{
					ui->questionResult = "Error: " + error;
					argsReady = false;
				}
				else
					hasArgs = true;
			}
			if (argsReady)
			{
				try
				{
					DebugValue answer = askDebugQuestionValue(L, name, hasArgs ? &args : nullptr, hasArgs);
					ui->questionResult = jsonDebugValue(answer);
				}
				catch (const std::exception &e)
				{
					ui->questionResult = std::string("Error: ") + e.what();
				}
			}
		}
		if (!ui->questionResult.empty())
		{
			ImGui::BeginChild("question_panel", ImVec2(0, 70), ImGuiChildFlags_Borders);
			ImGui::TextUnformatted(ui->questionResult.c_str());
			ImGui::EndChild();
		}
	}

	if (ImGui::CollapsingHeader("Server"))
	{
		std::vector<std::shared_ptr<DebugServer>> servers = state.servers;
		if (servers.empty())
			ImGui::TextUnformatted("No server running. Call lovex.debug.startServer() from Lua.");
		for (const auto &serverRef : servers)
		{
			DebugServer *server = serverRef.get();
			if (server == nullptr)
				continue;
			ImGui::Text("%s %s", server->isRunning() ? "running" : "stopped", server->getURL().c_str());
			ImGui::SameLine();
			if (ImGui::Button("Stop") && server->isRunning())
				server->stop();
		}
	}

	ImGui::End();
}

void drawPanel(lua_State *L, DebugUIState *ui)
{
	if (ui == nullptr || !ui->enabled || !ui->visible)
		return;
	ImGuiContext *ctx = ui->ownsContext ? ui->owned.get() : ui->attached;
	if (ctx == nullptr)
		return;
	ctx->setCurrentContext();
	drawDebugWindow(L, ui);
}

int w_enable(lua_State *L)
{
	int resultCount = 0;
	luax_catchexcept(L, [&]() {
		DebugState &state = getDebugState(L);
		if (!lua_isnoneornil(L, 1) && !lua_istable(L, 1))
			throw love::Exception("UI.enable settings must be a table");

		bool appOwned = true;
		ImGuiContext *attached = nullptr;
		int attachedRef = LUA_NOREF;
		ImGuiContext::Settings imguiSettings;
		std::string title = "Debug";
		bool hasPos = false, hasSize = false, hasCollapsed = false;
		float posX = 0.0f, posY = 0.0f, width = 520.0f, height = 420.0f;
		bool collapsed = false;
		bool windowOpen = true;
		bool visible = true;

		if (!lua_isnoneornil(L, 1))
		{
			static const char *allowed[] = {"imgui", "font", "fontSize", "theme", "input", "window"};
			int table = 1;
			lua_pushnil(L);
			while (lua_next(L, table) != 0)
			{
				if (lua_type(L, -2) != LUA_TSTRING)
				{
					lua_pop(L, 2);
					throw love::Exception("UI.enable settings keys must be strings");
				}
				std::string key = lua_tostring(L, -2);
				bool known = false;
				for (const char *name : allowed)
					if (key == name) known = true;
				if (!known)
				{
					lua_pop(L, 2);
					throw love::Exception("unknown UI.enable field '%s'", key.c_str());
				}
				lua_pop(L, 1);
			}

			lua_getfield(L, 1, "imgui");
			if (!lua_isnil(L, -1))
			{
				attached = luax_totype<ImGuiContext>(L, lua_gettop(L));
				if (attached == nullptr)
				{
					lua_pop(L, 1);
					throw love::Exception("UI.enable imgui must be a lovex.gui.imgui.Context");
				}
				lua_pushvalue(L, -1);
				attachedRef = luaL_ref(L, LUA_REGISTRYINDEX);
				appOwned = false;
			}
			lua_pop(L, 1);

			lua_getfield(L, 1, "font");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
					throw love::Exception("UI.enable font must be a string");
				}
				imguiSettings.font = lua_tostring(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "fontSize");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)) || lua_tonumber(L, -1) <= 0.0)
				{
					lua_pop(L, 1);
					if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
					throw love::Exception("UI.enable fontSize must be a positive finite number");
				}
				imguiSettings.fontSize = lua_tonumber(L, -1);
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "theme");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TSTRING)
				{
					lua_pop(L, 1);
					if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
					throw love::Exception("UI.enable theme must be a string");
				}
				imguiSettings.theme = lua_tostring(L, -1);
				if (imguiSettings.theme != "dark" && imguiSettings.theme != "light")
				{
					lua_pop(L, 2);
					if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
					throw love::Exception("UI.enable theme must be 'dark' or 'light'");
				}
			}
			lua_pop(L, 1);
			lua_getfield(L, 1, "input");
			if (!lua_isnil(L, -1))
			{
				if (lua_type(L, -1) != LUA_TBOOLEAN)
				{
					lua_pop(L, 1);
					if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
					throw love::Exception("UI.enable input must be a boolean");
				}
				imguiSettings.input = lua_toboolean(L, -1) != 0;
			}
			lua_pop(L, 1);

			lua_getfield(L, 1, "window");
			if (!lua_isnil(L, -1))
			{
				if (!lua_istable(L, -1))
				{
					lua_pop(L, 2);
					if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
					throw love::Exception("UI.enable window must be a table");
				}
				int windowIdx = lua_gettop(L);
				static const char *windowAllowed[] = {"title", "x", "y", "width", "height", "open", "collapsed"};
				lua_pushnil(L);
				while (lua_next(L, windowIdx) != 0)
				{
					if (lua_type(L, -2) != LUA_TSTRING)
					{
						lua_pop(L, 4);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window keys must be strings");
					}
					std::string key = lua_tostring(L, -2);
					bool known = false;
					for (const char *name : windowAllowed)
						if (key == name) known = true;
					if (!known)
					{
						lua_pop(L, 4);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("unknown UI.enable window field '%s'", key.c_str());
					}
					lua_pop(L, 1);
				}
				lua_getfield(L, windowIdx, "title");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TSTRING)
					{
						lua_pop(L, 3);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.title must be a string");
					}
					title = lua_tostring(L, -1);
				}
				lua_pop(L, 1);
				lua_getfield(L, windowIdx, "x");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
					{
						lua_pop(L, 2);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.x must be a finite number");
					}
					posX = (float) lua_tonumber(L, -1);
					hasPos = true;
				}
				lua_pop(L, 1);
				lua_getfield(L, windowIdx, "y");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
					{
						lua_pop(L, 2);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.y must be a finite number");
					}
					posY = (float) lua_tonumber(L, -1);
					hasPos = true;
				}
				lua_pop(L, 1);
				lua_getfield(L, windowIdx, "width");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)) || lua_tonumber(L, -1) <= 0.0)
					{
						lua_pop(L, 2);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.width must be a positive finite number");
					}
					width = (float) lua_tonumber(L, -1);
					hasSize = true;
				}
				lua_pop(L, 1);
				lua_getfield(L, windowIdx, "height");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)) || lua_tonumber(L, -1) <= 0.0)
					{
						lua_pop(L, 2);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.height must be a positive finite number");
					}
					height = (float) lua_tonumber(L, -1);
					hasSize = true;
				}
				lua_pop(L, 1);
				lua_getfield(L, windowIdx, "open");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TBOOLEAN)
					{
						lua_pop(L, 2);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.open must be a boolean");
					}
					windowOpen = lua_toboolean(L, -1) != 0;
					visible = windowOpen;
				}
				lua_pop(L, 1);
				lua_getfield(L, windowIdx, "collapsed");
				if (!lua_isnil(L, -1))
				{
					if (lua_type(L, -1) != LUA_TBOOLEAN)
					{
						lua_pop(L, 2);
						if (attachedRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, attachedRef);
						throw love::Exception("UI.enable window.collapsed must be a boolean");
					}
					collapsed = lua_toboolean(L, -1) != 0;
					hasCollapsed = true;
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}

		DebugUIState *ui = state.ui;
		StrongRef<ImGuiContext> newOwned;
		if (appOwned)
		{
			ImGuiContext *ctx = new ImGuiContext(imguiSettings);
			newOwned.set(ctx, Acquire::NORETAIN);
		}
		if (ui == nullptr)
		{
			ui = new DebugUIState();
			state.ui = ui;
		}
		else
		{
			if (ui->attachedRef != LUA_NOREF)
				luaL_unref(L, LUA_REGISTRYINDEX, ui->attachedRef);
			ui->attachedRef = LUA_NOREF;
		}
		ui->enabled = true;
		ui->visible = visible;
		ui->windowOpen = windowOpen;
		ui->ownsContext = appOwned;
		ui->attached = attached;
		ui->attachedRef = attachedRef;
		ui->owned = newOwned;
		ui->ownedFrameActive = false;
		ui->windowTitle = title;
		ui->hasPos = hasPos;
		ui->posX = posX;
		ui->posY = posY;
		ui->hasSize = hasSize;
		ui->width = width;
		ui->height = height;
		ui->hasCollapsed = hasCollapsed;
		ui->collapsed = collapsed;
		resultCount = 0;
	});
	return resultCount;
}

int w_disable(lua_State *L)
{
	DebugState &state = getDebugState(L);
	if (state.ui != nullptr)
	{
		if (state.ui->attachedRef != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, state.ui->attachedRef);
		delete state.ui;
		state.ui = nullptr;
	}
	return 0;
}

int w_isEnabled(lua_State *L)
{
	DebugUIState *ui = getUiState(L);
	lua_pushboolean(L, ui && ui->enabled ? 1 : 0);
	return 1;
}

int w_setVisible(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		DebugUIState *ui = getUiState(L);
		if (ui == nullptr)
			throw love::Exception("lovex.debug.UI is not enabled");
		if (lua_type(L, 1) != LUA_TBOOLEAN)
			throw love::Exception("UI.setVisible expects a boolean");
		ui->visible = lua_toboolean(L, 1) != 0;
		if (ui->visible)
			ui->windowOpen = true;
	});
	return 0;
}

int w_isVisible(lua_State *L)
{
	DebugUIState *ui = getUiState(L);
	lua_pushboolean(L, ui && ui->enabled && ui->visible ? 1 : 0);
	return 1;
}

int w_toggle(lua_State *L)
{
	DebugUIState *ui = getUiState(L);
	if (ui != nullptr)
	{
		ui->visible = !ui->visible;
		if (ui->visible)
			ui->windowOpen = true;
	}
	return 0;
}

int w_draw(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		DebugUIState *ui = getUiState(L);
		if (ui == nullptr || !ui->enabled)
			throw love::Exception("lovex.debug.UI is not enabled");
		if (ui->ownsContext)
			throw love::Exception("UI.draw requires an attached imgui context; use UI.beginFrame and UI.render");
		if (!ui->attached->isFrameActive())
			throw love::Exception("UI.draw requires an active lovex.gui.imgui frame");
		drawPanel(L, ui);
	});
	return 0;
}

int w_beginFrame(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		DebugUIState *ui = getUiState(L);
		if (ui == nullptr || !ui->enabled)
			throw love::Exception("lovex.debug.UI is not enabled");
		if (!ui->ownsContext)
			throw love::Exception("UI.beginFrame requires an owned imgui context; use UI.draw inside the attached context frame");
		double dt = 1.0 / 60.0;
		if (!lua_isnoneornil(L, 1))
		{
			if (lua_type(L, 1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 1)) || lua_tonumber(L, 1) <= 0.0)
				throw love::Exception("UI.beginFrame dt must be a positive finite number");
			dt = lua_tonumber(L, 1);
		}
		if (ui->ownedFrameActive)
			throw love::Exception("UI.beginFrame called while a frame is already active");
		ui->owned->beginFrame(dt);
		ui->ownedFrameActive = true;
		drawPanel(L, ui);
	});
	return 0;
}

int w_render(lua_State *L)
{
	luax_catchexcept(L, [&]() {
		DebugUIState *ui = getUiState(L);
		if (ui == nullptr || !ui->enabled)
			throw love::Exception("lovex.debug.UI is not enabled");
		if (!ui->ownsContext)
			throw love::Exception("UI.render requires an owned imgui context; use UI.draw inside the attached context frame");
		if (!ui->ownedFrameActive)
			throw love::Exception("UI.render called before UI.beginFrame");
		ui->ownedFrameActive = false;
		ui->owned->render();
	});
	return 0;
}

} // namespace

void registerDebugUILua(lua_State *L, int moduleIndex)
{
	moduleIndex = lua_absindex(L, moduleIndex);
	lua_newtable(L);
	int uiIdx = lua_gettop(L);
	lua_pushcfunction(L, w_enable);
	lua_setfield(L, uiIdx, "enable");
	lua_pushcfunction(L, w_disable);
	lua_setfield(L, uiIdx, "disable");
	lua_pushcfunction(L, w_isEnabled);
	lua_setfield(L, uiIdx, "isEnabled");
	lua_pushcfunction(L, w_setVisible);
	lua_setfield(L, uiIdx, "setVisible");
	lua_pushcfunction(L, w_isVisible);
	lua_setfield(L, uiIdx, "isVisible");
	lua_pushcfunction(L, w_toggle);
	lua_setfield(L, uiIdx, "toggle");
	lua_pushcfunction(L, w_draw);
	lua_setfield(L, uiIdx, "draw");
	lua_pushcfunction(L, w_beginFrame);
	lua_setfield(L, uiIdx, "beginFrame");
	lua_pushcfunction(L, w_render);
	lua_setfield(L, uiIdx, "render");
	lua_setfield(L, moduleIndex, "UI");
}

} // lovex
} // love
