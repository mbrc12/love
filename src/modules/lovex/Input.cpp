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

#include "Input.h"
#include "InputArbiter.h"

// LOVE
#include "common/Module.h"
#include "common/config.h"
#include "common/Vector.h"
#if defined(LOVE_ENABLE_WINDOW)
#include "window/Window.h"
#endif

// SDL
#include <SDL3/SDL.h>

// STD
#include <algorithm>
#include <cmath>
#include <cstring>

namespace love
{
namespace lovex
{

namespace
{

const double EPSILON = 1e-6;

enum ControlClass : uint32_t
{
	CONTROL_SCAN = 1,
	CONTROL_KEY = 2,
	CONTROL_MOUSE = 3,
	CONTROL_PAD_BUTTON = 4,
	CONTROL_PAD_AXIS = 5,
	CONTROL_TOUCH = 6
};

uint64_t controlKey(ControlClass cls, int code)
{
	return (uint64_t(cls) << 32) | uint32_t(code);
}

bool isClaimed(const std::unordered_set<uint64_t> &claimed, uint64_t key)
{
	return claimed.find(key) != claimed.end();
}

bool anyPadButton(const RawState &state, int button)
{
	for (const auto &entry : state.pads)
	{
		if (entry.second.connected && entry.second.buttons.find(button) != entry.second.buttons.end())
			return true;
	}
	return false;
}

double padAxisValue(const RawState &state, int axis)
{
	double best = 0.0;
	for (const auto &entry : state.pads)
	{
		if (!entry.second.connected || axis < 0 || axis >= 6)
			continue;
		double value = entry.second.axes[axis];
		if (std::fabs(value) > std::fabs(best))
			best = value;
	}
	return best;
}

Vec2 stickValue(const RawState &state, int side)
{
	Vec2 best;
	double bestLen = 0.0;
	int xaxis = side == 0 ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX;
	int yaxis = side == 0 ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY;
	for (const auto &entry : state.pads)
	{
		if (!entry.second.connected)
			continue;
		Vec2 v(entry.second.axes[xaxis], entry.second.axes[yaxis]);
		double len = v.length();
		if (len > bestLen)
		{
			best = v;
			bestLen = len;
		}
	}
	return best;
}

Vec2 dpadValue(const RawState &state)
{
	Vec2 best;
	double bestLen = 0.0;
	for (const auto &entry : state.pads)
	{
		if (!entry.second.connected)
			continue;
		double x = 0.0;
		double y = 0.0;
		if (entry.second.buttons.find(SDL_GAMEPAD_BUTTON_DPAD_LEFT) != entry.second.buttons.end())
			x -= 1.0;
		if (entry.second.buttons.find(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) != entry.second.buttons.end())
			x += 1.0;
		if (entry.second.buttons.find(SDL_GAMEPAD_BUTTON_DPAD_UP) != entry.second.buttons.end())
			y -= 1.0;
		if (entry.second.buttons.find(SDL_GAMEPAD_BUTTON_DPAD_DOWN) != entry.second.buttons.end())
			y += 1.0;
		Vec2 v(x, y);
		double len = v.length();
		if (len > bestLen)
		{
			best = v;
			bestLen = len;
		}
	}
	return best;
}

bool modifierDown(const RawState &state, const std::string &mod)
{
	auto down = [&](SDL_Scancode a, SDL_Scancode b) {
		return state.keysDown.find(a) != state.keysDown.end() || state.keysDown.find(b) != state.keysDown.end();
	};
	if (mod == "shift")
		return down(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT);
	if (mod == "ctrl" || mod == "control")
		return down(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL);
	if (mod == "alt")
		return down(SDL_SCANCODE_LALT, SDL_SCANCODE_RALT);
	if (mod == "gui" || mod == "super" || mod == "meta")
		return down(SDL_SCANCODE_LGUI, SDL_SCANCODE_RGUI);
	if (mod == "lshift")
		return state.keysDown.find(SDL_SCANCODE_LSHIFT) != state.keysDown.end();
	if (mod == "rshift")
		return state.keysDown.find(SDL_SCANCODE_RSHIFT) != state.keysDown.end();
	if (mod == "lctrl")
		return state.keysDown.find(SDL_SCANCODE_LCTRL) != state.keysDown.end();
	if (mod == "rctrl")
		return state.keysDown.find(SDL_SCANCODE_RCTRL) != state.keysDown.end();
	if (mod == "lalt")
		return state.keysDown.find(SDL_SCANCODE_LALT) != state.keysDown.end();
	if (mod == "ralt")
		return state.keysDown.find(SDL_SCANCODE_RALT) != state.keysDown.end();
	if (mod == "lgui")
		return state.keysDown.find(SDL_SCANCODE_LGUI) != state.keysDown.end();
	if (mod == "rgui")
		return state.keysDown.find(SDL_SCANCODE_RGUI) != state.keysDown.end();
	return false;
}

void addModifierControls(const RawState &state, const ActionOptions &options, std::vector<uint64_t> &claims)
{
	// Modifier controls are claimed while the action is active, so a lower
	// context cannot fire a plain binding for the same chord.
	(void) state;
	for (const std::string &mod : options.modifiers)
	{
		if (mod == "shift")
		{
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LSHIFT));
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RSHIFT));
		}
		else if (mod == "ctrl" || mod == "control")
		{
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LCTRL));
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RCTRL));
		}
		else if (mod == "alt")
		{
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LALT));
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RALT));
		}
		else if (mod == "gui" || mod == "super" || mod == "meta")
		{
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LGUI));
			claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RGUI));
		}
		else if (mod == "lshift") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LSHIFT));
		else if (mod == "rshift") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RSHIFT));
		else if (mod == "lctrl") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LCTRL));
		else if (mod == "rctrl") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RCTRL));
		else if (mod == "lalt") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LALT));
		else if (mod == "ralt") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RALT));
		else if (mod == "lgui") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_LGUI));
		else if (mod == "rgui") claims.push_back(controlKey(CONTROL_SCAN, SDL_SCANCODE_RGUI));
	}
}

bool allModifiersDown(const RawState &state, const std::vector<std::string> &mods)
{
	for (const std::string &mod : mods)
	{
		if (!modifierDown(state, mod))
			return false;
	}
	return true;
}

void windowToDPICoords(double &x, double &y)
{
#if defined(LOVE_ENABLE_WINDOW)
	auto window = Module::getInstance<window::Window>(Module::M_WINDOW);
	if (window)
		window->windowToDPICoords(&x, &y);
#else
	(void) x;
	(void) y;
#endif
}

void clampToWindow(double &x, double &y)
{
#if defined(LOVE_ENABLE_WINDOW)
	auto window = Module::getInstance<window::Window>(Module::M_WINDOW);
	if (window)
		window->clampPositionInWindow(&x, &y);
#else
	(void) x;
	(void) y;
#endif
}

void normalizedToDPICoords(double &x, double &y)
{
#if defined(LOVE_ENABLE_WINDOW)
	auto window = Module::getInstance<window::Window>(Module::M_WINDOW);
	if (!window)
	{
		x = 0.0;
		y = 0.0;
		return;
	}
	double w = window->getWidth();
	double h = window->getHeight();
	window->windowToDPICoords(&w, &h);
	x *= w;
	y *= h;
#else
	(void) x;
	(void) y;
#endif
}

int normalizeMouseButton(int button)
{
	switch (button)
	{
		case SDL_BUTTON_LEFT: return 1;
		case SDL_BUTTON_RIGHT: return 2;
		case SDL_BUTTON_MIDDLE: return 3;
		default: return button;
	}
}

double gamepadAxisValue(SDL_GamepadAxis axis, Sint16 raw)
{
	if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
		return std::max(0.0, std::min(1.0, (double) raw / 32767.0));
	return std::max(-1.0, std::min(1.0, (double) raw / 32768.0));
}

bool isPointActive(const RawState &state, const Binding &binding)
{
	switch (binding.kind)
	{
		case Binding::SCANCODE: return state.keysDown.find(binding.code) != state.keysDown.end();
		case Binding::KEYCODE: return state.keycodesDown.find(binding.code) != state.keycodesDown.end();
		case Binding::MOUSE_BUTTON: return state.mouseButtons.find(binding.code) != state.mouseButtons.end();
		case Binding::PAD_BUTTON: return anyPadButton(state, binding.code);
		default: return false;
	}
}

uint64_t pointControl(const Binding &binding)
{
	switch (binding.kind)
	{
		case Binding::SCANCODE: return controlKey(CONTROL_SCAN, binding.code);
		case Binding::KEYCODE: return controlKey(CONTROL_KEY, binding.code);
		case Binding::MOUSE_BUTTON: return controlKey(CONTROL_MOUSE, binding.code);
		case Binding::PAD_BUTTON: return controlKey(CONTROL_PAD_BUTTON, binding.code);
		default: return 0;
	}
}

struct BindingResult
{
	bool active = false;
	double scalar = 0.0;
	double strength = 0.0;
	Vec2 vector;
	const std::string *source = nullptr;
	std::array<uint64_t, 16> claims{};
	int claimCount = 0;

	void claim(uint64_t key)
	{
		if (claimCount < (int) claims.size())
			claims[claimCount++] = key;
	}
};

BindingResult evaluateBinding(const RawState &state, const Binding &binding, const std::unordered_set<uint64_t> &claimed)
{
	BindingResult result;
	result.source = &binding.label;

	switch (binding.kind)
	{
		case Binding::SCANCODE:
		case Binding::KEYCODE:
		case Binding::MOUSE_BUTTON:
		case Binding::PAD_BUTTON:
			{
				uint64_t key = pointControl(binding);
				if (isClaimed(claimed, key) || !isPointActive(state, binding))
					return result;
				result.active = true;
				result.scalar = 1.0;
				result.strength = 1.0;
				result.claim(key);
				return result;
			}
		case Binding::PAD_AXIS:
			{
				uint64_t key = controlKey(CONTROL_PAD_AXIS, binding.code);
				if (isClaimed(claimed, key))
					return result;
				double value = padAxisValue(state, binding.code);
				if (std::fabs(value) <= EPSILON)
					return result;
				result.active = true;
				result.scalar = value;
				result.strength = std::min(1.0, std::fabs(value));
				result.claim(key);
				return result;
			}
		case Binding::STICK:
			{
				uint64_t xkey = controlKey(CONTROL_PAD_AXIS, binding.side == 0 ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX);
				uint64_t ykey = controlKey(CONTROL_PAD_AXIS, binding.side == 0 ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY);
				if (isClaimed(claimed, xkey) || isClaimed(claimed, ykey))
					return result;
				Vec2 value = stickValue(state, binding.side);
				if (value.length() <= EPSILON)
					return result;
				result.active = true;
				result.vector = value;
				result.strength = std::min(1.0, value.length());
				result.claim(xkey);
				result.claim(ykey);
				return result;
			}
		case Binding::STICK_DIRECTION:
			{
				int xaxis = binding.side == 0 ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX;
				int yaxis = binding.side == 0 ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY;
				int axis = binding.code == 0 || binding.code == 1 ? yaxis : xaxis;
				double sign = (binding.code == 0 || binding.code == 2) ? -1.0 : 1.0;
				uint64_t key = controlKey(CONTROL_PAD_AXIS, axis);
				if (isClaimed(claimed, key))
					return result;

				double magnitude = 0.0;
				for (const auto &entry : state.pads)
				{
					if (!entry.second.connected)
						continue;
					double directional = sign * entry.second.axes[axis];
					if (directional > magnitude)
						magnitude = directional;
				}
				if (magnitude <= EPSILON)
					return result;
				result.active = true;
				result.scalar = magnitude;
				result.strength = std::min(1.0, magnitude);
				result.claim(key);
				return result;
			}
		case Binding::DPAD:
			{
				uint64_t up = controlKey(CONTROL_PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_UP);
				uint64_t down = controlKey(CONTROL_PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
				uint64_t left = controlKey(CONTROL_PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
				uint64_t right = controlKey(CONTROL_PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
				if (isClaimed(claimed, up) || isClaimed(claimed, down) || isClaimed(claimed, left) || isClaimed(claimed, right))
					return result;
				Vec2 value = dpadValue(state);
				if (value.length() <= EPSILON)
					return result;
				result.active = true;
				result.vector = value;
				result.strength = std::min(1.0, value.length());
				if (anyPadButton(state, SDL_GAMEPAD_BUTTON_DPAD_UP)) result.claim(up);
				if (anyPadButton(state, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) result.claim(down);
				if (anyPadButton(state, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) result.claim(left);
				if (anyPadButton(state, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) result.claim(right);
				return result;
			}
		case Binding::KEY_VECTOR:
			{
				double x = 0.0;
				double y = 0.0;
				for (int i = 0; i < 4; i++)
				{
					const Binding::Direction &dir = binding.directions[i];
					if (dir.kind == Binding::SCANCODE && dir.code == 0 && dir.label.empty())
						continue;
					uint64_t key = controlKey(dir.kind == Binding::SCANCODE ? CONTROL_SCAN
						: dir.kind == Binding::KEYCODE ? CONTROL_KEY
						: dir.kind == Binding::MOUSE_BUTTON ? CONTROL_MOUSE
						: CONTROL_PAD_BUTTON, dir.code);
					bool down = dir.kind == Binding::SCANCODE ? state.keysDown.find(dir.code) != state.keysDown.end()
						: dir.kind == Binding::KEYCODE ? state.keycodesDown.find(dir.code) != state.keycodesDown.end()
						: dir.kind == Binding::MOUSE_BUTTON ? state.mouseButtons.find(dir.code) != state.mouseButtons.end()
						: anyPadButton(state, dir.code);
					if (key == 0 || isClaimed(claimed, key) || !down)
						continue;
					if (i == 0) y -= 1.0;
					else if (i == 1) y += 1.0;
					else if (i == 2) x -= 1.0;
					else x += 1.0;
					result.claim(key);
				}
				Vec2 value(x, y);
				if (value.lengthSquared() <= EPSILON)
					return result;
				if (value.length() > 1.0)
					value = value.normalized();
				result.active = true;
				result.vector = value;
				result.strength = value.length();
				return result;
			}
		default:
			break;
	}

	return result;
}

Vec2 transformedPoint(const Matrix4 &matrix, double x, double y)
{
	love::Vector2 in((float) x, (float) y);
	love::Vector2 out;
	matrix.transformXY(&out, &in, 1);
	return Vec2(out.x, out.y);
}

bool pointerDown(const RawState &state)
{
	if (!state.touches.empty())
		return true;
	return state.mouseButtons.find(1) != state.mouseButtons.end();
}

} // namespace

namespace
{

bool SDLCALL inputEventWatch(void *userdata, SDL_Event *event)
{
	static_cast<InputState *>(userdata)->captureSDL(*event);
	return true;
}

} // namespace

const char *getInteractionPhaseName(InteractionPhase phase)
{
	switch (phase)
	{
		case InteractionPhase::STARTED: return "started";
		case InteractionPhase::ONGOING: return "ongoing";
		case InteractionPhase::PERFORMED: return "performed";
		case InteractionPhase::CANCELED: return "canceled";
		default: return nullptr;
	}
}

void ActionDef::resetRuntime()
{
	down = false;
	pressed = false;
	released = false;
	pressCount = 0;
	releaseCount = 0;
	scalar = 0.0;
	vector = Vec2();
	source.clear();
	pressTime = 0.0;
	releaseTime = 0.0;
	bufferedPresses.clear();
	phase = InteractionPhase::NONE;
	progress = 0.0;
	repeatCount = 0;
	nextRepeatTime = 0.0;
	holdFired = false;
	suppressEdgesOnce = false;
	multiTapCount = 0;
	lastTapTime = 0.0;
}

void RawState::clearKeyboard()
{
	keysDown.clear();
	keycodesDown.clear();
}

void RawState::clearPointer()
{
	mouseButtons.clear();
	touches.clear();
}

Context::Context(const std::string &name_)
	: name(name_)
{
}

ActionDef *Context::findAction(std::string_view actionName)
{
	auto it = actionIndex.find(actionName);
	return it == actionIndex.end() ? nullptr : &actions[it->second];
}

const ActionDef *Context::findAction(std::string_view actionName) const
{
	auto it = actionIndex.find(actionName);
	return it == actionIndex.end() ? nullptr : &actions[it->second];
}

void Context::rebuildIndex()
{
	actionIndex.clear();
	actionIndex.reserve(actions.size());
	for (size_t i = 0; i < actions.size(); i++)
		actionIndex.emplace(std::string_view(actions[i].name), i);
}

void Context::resetRuntime()
{
	for (ActionDef &action : actions)
	{
		action.resetRuntime();
		action.activationSeq = activationSeq;
		action.seeded = false;
	}
}

void Context::clear()
{
	actions.clear();
	actionIndex.clear();
}

struct InputState::Candidate
{
	bool down = false;
	double scalar = 0.0;
	double strength = 0.0;
	Vec2 vector;
	std::string source;

	void reset()
	{
		down = false;
		scalar = 0.0;
		strength = 0.0;
		vector = Vec2();
		source.clear();
	}
};

InputState::InputState()
{
	defaultContext = getOrCreateContext("default");
	defaultContext->activeLastTick = true;
	defaultContext->activationSeq = 0;

	SDL_InitSubSystem(SDL_INIT_EVENTS);
	SDL_InitSubSystem(SDL_INIT_GAMEPAD);
	SDL_SetGamepadEventsEnabled(true);
	SDL_AddEventWatch(inputEventWatch, this);

	openInitialGamepads();

	float mx = 0.0f;
	float my = 0.0f;
	SDL_GetMouseState(&mx, &my);
	raw.mouseX = (double) mx;
	raw.mouseY = (double) my;
	windowToDPICoords(raw.mouseX, raw.mouseY);
}

InputState::~InputState()
{
	SDL_RemoveEventWatch(inputEventWatch, this);

	closeAllGamepads();

	SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
	SDL_QuitSubSystem(SDL_INIT_EVENTS);
}

Context *InputState::getOrCreateContext(const std::string &name)
{
	auto it = contexts.find(name);
	if (it != contexts.end())
		return it->second.get();
	auto context = std::make_unique<Context>(name);
	Context *result = context.get();
	contexts.emplace(name, std::move(context));
	return result;
}

Context *InputState::getContext(const std::string &name)
{
	auto it = contexts.find(name);
	return it == contexts.end() ? nullptr : it->second.get();
}

uint64_t InputState::sequence()
{
	std::lock_guard<std::mutex> lock(queueMutex);
	return nextEventSeq;
}

void InputState::addAction(Context *context, ActionDef action)
{
	if (context == nullptr)
		return;
	if (context->findAction(action.name) != nullptr)
		throw Exception("input action '%s' is already bound in context '%s'", action.name.c_str(), context->name.c_str());

	action.activationSeq = sequence();
	action.seeded = false;
	action.resetRuntime();
	context->actions.push_back(std::move(action));
	context->rebuildIndex();
}

ActionDef *InputState::findAction(std::string_view name)
{
	for (Context *context : active)
	{
		if (ActionDef *action = context->findAction(name))
			return action;
	}
	return nullptr;
}

const ActionDef *InputState::findAction(std::string_view name) const
{
	for (const Context *context : active)
	{
		if (const ActionDef *action = context->findAction(name))
			return action;
	}
	return nullptr;
}

void InputState::pushContext(Context *context)
{
	if (context == nullptr)
		return;

	auto it = std::find(stack.begin(), stack.end(), context);
	if (it != stack.end())
		stack.erase(it);

	context->pendingPush = true;
	context->activationSeq = sequence();
	stack.push_back(context);
}

Context *InputState::popContext(Context *context)
{
	if (stack.empty())
		return nullptr;
	if (context == nullptr)
	{
		Context *top = stack.back();
		stack.pop_back();
		top->pendingPush = false;
		return top;
	}
	auto it = std::find(stack.rbegin(), stack.rend(), context);
	if (it == stack.rend())
		return nullptr;
	Context *result = *it;
	stack.erase(std::next(it).base());
	result->pendingPush = false;
	return result;
}

void InputState::removeContext(Context *context)
{
	if (context == nullptr)
		return;
	stack.erase(std::remove(stack.begin(), stack.end(), context), stack.end());
}

void InputState::enqueue(const RawEvent &event)
{
	RawEvent copy = event;
	{
		std::lock_guard<std::mutex> lock(queueMutex);
		copy.seq = ++nextEventSeq;
		queue.push_back(copy);
	}
}

void InputState::openInitialGamepads()
{
	int count = 0;
	SDL_JoystickID *ids = SDL_GetGamepads(&count);
	if (ids == nullptr)
		return;
	for (int i = 0; i < count; i++)
		openGamepad((int) ids[i]);
	SDL_free(ids);
}

void InputState::openGamepad(int id)
{
	if (gamepadHandles.find(id) != gamepadHandles.end())
		return;
	SDL_Gamepad *handle = SDL_OpenGamepad((SDL_JoystickID) id);
	if (handle == nullptr)
		return;
	gamepadHandles[id] = handle;
	closedGamepads.erase(id);

	PadState &pad = raw.pads[id];
	pad.connected = true;
	for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
	{
		if (SDL_GetGamepadButton(handle, (SDL_GamepadButton) b))
			pad.buttons.insert(b);
	}
	for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; a++)
		pad.axes[a] = gamepadAxisValue((SDL_GamepadAxis) a, SDL_GetGamepadAxis(handle, (SDL_GamepadAxis) a));
}

void InputState::closeGamepad(int id)
{
	auto it = gamepadHandles.find(id);
	if (it != gamepadHandles.end())
	{
		SDL_CloseGamepad(it->second);
		gamepadHandles.erase(it);
	}
	raw.pads.erase(id);
	closedGamepads.insert(id);
}

void InputState::closeAllGamepads()
{
	for (auto &entry : gamepadHandles)
		SDL_CloseGamepad(entry.second);
	gamepadHandles.clear();
}

void InputState::captureSDL(const SDL_Event &event)
{
	RawEvent queued;
	switch (event.type)
	{
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
			queued.kind = event.type == SDL_EVENT_KEY_DOWN ? RawEvent::KEY_DOWN : RawEvent::KEY_UP;
			queued.scan = (int) event.key.scancode;
			queued.key = (int) event.key.key;
			queued.repeat = event.key.repeat != 0;
			enqueue(queued);
			break;
		case SDL_EVENT_MOUSE_MOTION:
			if (event.motion.which == SDL_TOUCH_MOUSEID)
				return;
			queued.kind = RawEvent::MOUSE_MOVE;
			queued.x = event.motion.x;
			queued.y = event.motion.y;
			queued.dx = event.motion.xrel;
			queued.dy = event.motion.yrel;
			clampToWindow(queued.x, queued.y);
			windowToDPICoords(queued.x, queued.y);
			windowToDPICoords(queued.dx, queued.dy);
			enqueue(queued);
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
			if (event.button.which == SDL_TOUCH_MOUSEID)
				return;
			queued.kind = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? RawEvent::MOUSE_DOWN : RawEvent::MOUSE_UP;
			queued.button = normalizeMouseButton(event.button.button);
			queued.x = event.button.x;
			queued.y = event.button.y;
			clampToWindow(queued.x, queued.y);
			windowToDPICoords(queued.x, queued.y);
			enqueue(queued);
			break;
		case SDL_EVENT_FINGER_DOWN:
		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED:
		case SDL_EVENT_FINGER_MOTION:
			queued.kind = event.type == SDL_EVENT_FINGER_DOWN ? RawEvent::FINGER_DOWN
				: (event.type == SDL_EVENT_FINGER_MOTION ? RawEvent::FINGER_MOVE : RawEvent::FINGER_UP);
			queued.finger = (int64_t) event.tfinger.fingerID;
			queued.x = event.tfinger.x;
			queued.y = event.tfinger.y;
			queued.dx = event.tfinger.dx;
			queued.dy = event.tfinger.dy;
			normalizedToDPICoords(queued.x, queued.y);
			normalizedToDPICoords(queued.dx, queued.dy);
			enqueue(queued);
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			queued.kind = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? RawEvent::PAD_DOWN : RawEvent::PAD_UP;
			queued.device = (int) event.gbutton.which;
			queued.button = event.gbutton.button;
			enqueue(queued);
			break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			queued.kind = RawEvent::PAD_AXIS;
			queued.device = (int) event.gaxis.which;
			queued.axis = event.gaxis.axis;
			queued.value = gamepadAxisValue((SDL_GamepadAxis) event.gaxis.axis, event.gaxis.value);
			enqueue(queued);
			break;
		case SDL_EVENT_GAMEPAD_ADDED:
			queued.kind = RawEvent::PAD_ADDED;
			queued.device = (int) event.gdevice.which;
			enqueue(queued);
			break;
		case SDL_EVENT_GAMEPAD_REMOVED:
			queued.kind = RawEvent::PAD_REMOVED;
			queued.device = (int) event.gdevice.which;
			enqueue(queued);
			break;
		case SDL_EVENT_WINDOW_FOCUS_LOST:
		case SDL_EVENT_DID_ENTER_BACKGROUND:
			queued.kind = RawEvent::FOCUS_LOST;
			enqueue(queued);
			break;
		default:
			break;
	}
}

void InputState::refreshActiveContexts()
{
	struct Entry
	{
		Context *context;
		size_t index;
	};

	std::vector<Entry> entries;
	for (size_t i = 0; i < stack.size(); i++)
	{
		if (stack[i]->enabled)
			entries.push_back({stack[i], i});
	}

	std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
		if (a.context->priority != b.context->priority)
			return a.context->priority > b.context->priority;
		return a.index > b.index;
	});

	std::vector<Context *> nextActive;
	for (const Entry &entry : entries)
	{
		nextActive.push_back(entry.context);
		if (entry.context->exclusive)
			break;
	}

	// The implicit default context is always the lowest-priority context, unless
	// an exclusive context above it blocks everything below.
	bool blocked = !nextActive.empty() && nextActive.back()->exclusive;
	if (!blocked)
		nextActive.push_back(defaultContext);

	std::unordered_set<Context *> nextSet(nextActive.begin(), nextActive.end());
	for (auto &entry : contexts)
	{
		if (nextSet.find(entry.second.get()) == nextSet.end())
			entry.second->activeLastTick = false;
	}

	for (Context *context : nextActive)
	{
		if (!context->activeLastTick)
		{
			if (!context->pendingPush)
			{
				std::lock_guard<std::mutex> lock(queueMutex);
				context->activationSeq = nextEventSeq;
			}
			context->resetRuntime();
		}
		context->pendingPush = false;
		context->activeLastTick = true;
	}

	active = std::move(nextActive);
}

bool InputState::eventAffectsActions(const RawEvent &event)
{
	switch (event.kind)
	{
		case RawEvent::KEY_DOWN:
		case RawEvent::KEY_UP:
		case RawEvent::MOUSE_DOWN:
		case RawEvent::MOUSE_UP:
		case RawEvent::PAD_DOWN:
		case RawEvent::PAD_UP:
		case RawEvent::PAD_AXIS:
		case RawEvent::PAD_REMOVED:
		case RawEvent::PAD_ADDED:
		case RawEvent::FOCUS_LOST:
			return true;
		default:
			return false;
	}
}

void InputState::applyEvent(const RawEvent &event)
{
	switch (event.kind)
	{
		case RawEvent::KEY_DOWN:
			raw.keysDown.insert(event.scan);
			raw.keycodesDown.insert(event.key);
			break;
		case RawEvent::KEY_UP:
			raw.keysDown.erase(event.scan);
			raw.keycodesDown.erase(event.key);
			break;
		case RawEvent::MOUSE_DOWN:
			raw.mouseButtons.insert(event.button);
			raw.mouseX = event.x;
			raw.mouseY = event.y;
			break;
		case RawEvent::MOUSE_UP:
			raw.mouseButtons.erase(event.button);
			raw.mouseX = event.x;
			raw.mouseY = event.y;
			break;
		case RawEvent::MOUSE_MOVE:
			raw.mouseX = event.x;
			raw.mouseY = event.y;
			break;
		case RawEvent::FINGER_DOWN:
		case RawEvent::FINGER_MOVE:
			raw.touches[event.finger] = TouchPoint{event.x, event.y};
			break;
		case RawEvent::FINGER_UP:
			raw.touches.erase(event.finger);
			break;
		case RawEvent::PAD_ADDED:
			openGamepad(event.device);
			break;
		case RawEvent::PAD_REMOVED:
			closeGamepad(event.device);
			break;
		case RawEvent::PAD_DOWN:
		case RawEvent::PAD_UP:
		case RawEvent::PAD_AXIS:
		{
			if (closedGamepads.count(event.device) != 0)
				break;
			auto padIt = raw.pads.find(event.device);
			if (padIt == raw.pads.end())
				padIt = raw.pads.emplace(event.device, PadState{}).first;
			padIt->second.connected = true;
			PadState &pad = padIt->second;
			if (event.kind == RawEvent::PAD_DOWN)
				pad.buttons.insert(event.button);
			else if (event.kind == RawEvent::PAD_UP)
				pad.buttons.erase(event.button);
			else if (event.axis >= 0 && event.axis < SDL_GAMEPAD_AXIS_COUNT)
				pad.axes[event.axis] = event.value;
			break;
		}
		case RawEvent::FOCUS_LOST:
			raw.clearKeyboard();
			raw.clearPointer();
			break;
		default:
			break;
	}
}

void InputState::updatePointerEdges()
{
	bool down = pointerDown(raw);
	if (down != previousPointerDown)
	{
		if (down)
			pointer.pressed = true;
		else
			pointer.released = true;
		previousPointerDown = down;
	}
}

void InputState::updatePointerSnapshot()
{
	if (suppressedMouse)
	{
		double sx = raw.mouseX;
		double sy = raw.mouseY;
		std::string source = "mouse";
		if (!raw.touches.empty())
		{
			const TouchPoint &touch = raw.touches.begin()->second;
			sx = touch.x;
			sy = touch.y;
			source = "touch";
		}
		if (!pointerKnown)
		{
			previousPointerScreenX = sx;
			previousPointerScreenY = sy;
			pointerKnown = true;
		}
		Vec2 current = hasPointerTransform ? transformedPoint(pointerMatrix, sx, sy) : Vec2(sx, sy);
		pointer.x = current.x;
		pointer.y = current.y;
		pointer.source = source;
		pointer.dx = 0.0;
		pointer.dy = 0.0;
		pointer.down = false;
		pointer.pressed = false;
		pointer.released = false;
		pointerScreenX = sx;
		pointerScreenY = sy;
		previousPointerScreenX = sx;
		previousPointerScreenY = sy;
		return;
	}

	double sx = raw.mouseX;
	double sy = raw.mouseY;
	std::string source = "mouse";

	if (!raw.touches.empty())
	{
		const TouchPoint &touch = raw.touches.begin()->second;
		sx = touch.x;
		sy = touch.y;
		source = "touch";
	}

	if (!pointerKnown)
	{
		previousPointerScreenX = sx;
		previousPointerScreenY = sy;
		pointerKnown = true;
	}

	Vec2 current = hasPointerTransform ? transformedPoint(pointerMatrix, sx, sy) : Vec2(sx, sy);
	Vec2 previous = hasPointerTransform ? transformedPoint(pointerMatrix, previousPointerScreenX, previousPointerScreenY)
		: Vec2(previousPointerScreenX, previousPointerScreenY);

	if (pointer.source != source)
	{
		pointer.dx = 0.0;
		pointer.dy = 0.0;
	}
	else
	{
		pointer.dx = current.x - previous.x;
		pointer.dy = current.y - previous.y;
	}

	pointer.x = current.x;
	pointer.y = current.y;
	pointer.down = pointerDown(raw);
	pointer.source = source;

	pointerScreenX = sx;
	pointerScreenY = sy;
	previousPointerScreenX = sx;
	previousPointerScreenY = sy;
}

InputState::Candidate InputState::evaluateAction(const ActionDef &action, const std::unordered_set<uint64_t> &claimed, std::vector<uint64_t> &claims) const
{
	Candidate candidate;

	if (!allModifiersDown(raw, action.options.modifiers))
		return candidate;

	for (const Binding &binding : action.bindings)
	{
		BindingResult result = evaluateBinding(raw, binding, claimed);
		if (!result.active)
			continue;

		switch (action.type)
		{
			case ActionType::BUTTON:
				if (result.strength > candidate.strength)
				{
					candidate.strength = result.strength;
					candidate.source = *result.source;
				}
				claims.insert(claims.end(), result.claims.begin(), result.claims.begin() + result.claimCount);
				break;
			case ActionType::AXIS:
				if (std::fabs(result.scalar) > std::fabs(candidate.scalar))
				{
					candidate.scalar = result.scalar;
					candidate.source = *result.source;
				}
				claims.insert(claims.end(), result.claims.begin(), result.claims.begin() + result.claimCount);
				break;
			case ActionType::VECTOR2:
				if (result.vector.lengthSquared() > candidate.vector.lengthSquared())
				{
					candidate.vector = result.vector;
					candidate.source = *result.source;
				}
				claims.insert(claims.end(), result.claims.begin(), result.claims.begin() + result.claimCount);
				break;
		}
	}

	if (action.type == ActionType::BUTTON)
	{
		double threshold = action.down ? action.options.releaseThreshold : action.options.threshold;
		candidate.down = candidate.strength > 0.0 && candidate.strength >= threshold;
		candidate.scalar = candidate.strength;
	}
	else if (action.type == ActionType::AXIS)
	{
		double dz = std::max(0.0, std::min(0.999, action.options.deadzone));
		double magnitude = std::fabs(candidate.scalar);
		if (magnitude <= dz)
			candidate.scalar = 0.0;
		else if (dz > 0.0)
		{
			double sign = candidate.scalar < 0.0 ? -1.0 : 1.0;
			candidate.scalar = sign * std::min(1.0, (magnitude - dz) / (1.0 - dz));
		}
		double threshold = action.down ? action.options.releaseThreshold : action.options.threshold;
		candidate.down = std::fabs(candidate.scalar) > 0.0 && std::fabs(candidate.scalar) >= threshold;
	}
	else
	{
		double magnitude = candidate.vector.length();
		double dz = std::max(0.0, std::min(1.0, action.options.deadzone));
		if (magnitude > dz)
		{
			double scale = std::min(1.0, (magnitude - dz) / std::max(EPSILON, 1.0 - dz));
			candidate.vector = candidate.vector * (scale / magnitude);
			candidate.down = scale > 0.0;
		}
		else
		{
			candidate.vector = Vec2();
			candidate.down = false;
		}
	}

	if (!candidate.down)
	{
		// The input exists but is below the action's activation point. It must
		// not block a lower-priority context until the action is actually down.
		claims.clear();
	}
	else
	{
		addModifierControls(raw, action.options, claims);
	}

	return candidate;
}

void InputState::seedAction(ActionDef &action)
{
	std::unordered_set<uint64_t> claimed;
	std::vector<uint64_t> claims;
	Candidate candidate = evaluateAction(action, claimed, claims);

	action.resetRuntime();
	action.down = candidate.down;
	action.scalar = candidate.scalar;
	action.vector = candidate.vector;
	action.source = candidate.source;
	action.pressTime = candidate.down ? clock : 0.0;
	// A key already held when an action is seeded must not emit an edge. A
	// fresh press after the seeding point is a real event and must emit one.
	action.suppressEdgesOnce = candidate.down;
	action.seeded = true;
	if (action.down && action.options.repeatRate > 0.0)
		action.nextRepeatTime = clock + action.options.repeatDelay;
}

void InputState::applyCandidate(ActionDef &action, const Candidate &candidate)
{
	if (candidate.down && !action.down)
	{
		action.down = true;
		action.pressTime = clock;
		if (!action.suppressEdgesOnce)
		{
			action.pressed = true;
			action.pressCount++;
			if (action.options.buffer > 0.0)
				action.bufferedPresses.push_back(clock);
		}
		action.holdFired = false;
		action.nextRepeatTime = 0.0;
	}
	else if (!candidate.down && action.down)
	{
		action.down = false;
		action.releaseTime = clock;
		if (!action.suppressEdgesOnce)
		{
			action.released = true;
			action.releaseCount++;
		}
	}
	else if (candidate.down && action.down && action.releaseTime > 0.0)
	{
		action.releaseTime = 0.0;
	}

	action.suppressEdgesOnce = false;
	action.down = candidate.down;
	action.scalar = candidate.scalar;
	action.vector = candidate.vector;
	action.source = candidate.source;
}

void InputState::evaluateActions()
{
	std::unordered_set<uint64_t> claimed;
	std::vector<Candidate> candidates;
	std::vector<std::vector<uint64_t>> claims;

	for (Context *context : active)
	{
		candidates.resize(context->actions.size());
		claims.resize(context->actions.size());

		for (size_t i = 0; i < context->actions.size(); i++)
		{
			candidates[i].reset();
			claims[i].clear();
			if (context->actions[i].seeded)
				candidates[i] = evaluateAction(context->actions[i], claimed, claims[i]);
		}

		// Chords are resolved after all base candidates exist, so two actions
		// pressed on the same tick can form a chord.
		for (size_t i = 0; i < context->actions.size(); i++)
		{
			ActionDef &action = context->actions[i];
			if (action.options.chord.empty())
				continue;
			bool chordDown = false;
			for (size_t j = 0; j < context->actions.size(); j++)
			{
				if (context->actions[j].name == action.options.chord)
				{
					chordDown = candidates[j].down;
					break;
				}
			}
			if (!chordDown)
			{
				candidates[i].down = false;
				candidates[i].scalar = 0.0;
				candidates[i].strength = 0.0;
				candidates[i].vector = Vec2();
				candidates[i].source.clear();
				claims[i].clear();
			}
		}

		// A binding with an explicit modifier or chord is more specific than a
		// plain binding for the same control. Let those specific actions claim
		// their controls before plain siblings are evaluated.
		std::unordered_set<uint64_t> specificClaims;
		for (size_t i = 0; i < context->actions.size(); i++)
		{
			const ActionDef &action = context->actions[i];
			if (action.seeded && candidates[i].down
				&& (!action.options.modifiers.empty() || !action.options.chord.empty()))
			{
				specificClaims.insert(claims[i].begin(), claims[i].end());
			}
		}
		if (!specificClaims.empty())
		{
			for (size_t i = 0; i < context->actions.size(); i++)
			{
				const ActionDef &action = context->actions[i];
				if (!action.seeded || !action.options.modifiers.empty() || !action.options.chord.empty())
					continue;
				std::unordered_set<uint64_t> siblingClaimed = claimed;
				siblingClaimed.insert(specificClaims.begin(), specificClaims.end());
				claims[i].clear();
				candidates[i] = evaluateAction(action, siblingClaimed, claims[i]);
			}
		}

		for (size_t i = 0; i < context->actions.size(); i++)
		{
			ActionDef &action = context->actions[i];
			if (!action.seeded)
				continue;
			applyCandidate(action, candidates[i]);
			for (uint64_t key : claims[i])
				claimed.insert(key);
		}
	}
}

void InputState::finalizeAction(ActionDef &action, double dt)
{
	(void) dt;
	double now = clock;

	if (action.options.hold > 0.0)
	{
		double elapsed = action.down ? now - action.pressTime
			: (action.releaseTime > action.pressTime ? action.releaseTime - action.pressTime : 0.0);
		if (action.down)
		{
			action.progress = std::max(0.0, std::min(1.0, elapsed / action.options.hold));
			if (elapsed >= action.options.hold)
			{
				action.holdFired = true;
				action.phase = InteractionPhase::PERFORMED;
				action.progress = 1.0;
			}
			else if (action.pressed)
				action.phase = InteractionPhase::STARTED;
			else
				action.phase = InteractionPhase::ONGOING;
		}
		else if (action.released)
		{
			action.phase = action.holdFired ? InteractionPhase::PERFORMED : InteractionPhase::CANCELED;
			action.progress = action.holdFired ? 1.0 : 0.0;
			action.holdFired = false;
		}
		else
		{
			action.phase = InteractionPhase::NONE;
			action.progress = 0.0;
		}
	}
	else if (action.options.tap > 0.0)
	{
		if (action.down)
		{
			double elapsed = now - action.pressTime;
			if (elapsed > action.options.tap)
			{
				action.phase = InteractionPhase::CANCELED;
				action.progress = 0.0;
			}
			else
			{
				action.phase = action.pressed ? InteractionPhase::STARTED : InteractionPhase::ONGOING;
				action.progress = std::max(0.0, std::min(1.0, elapsed / action.options.tap));
			}
		}
		else if (action.released)
		{
			double duration = action.releaseTime - action.pressTime;
			if (duration <= action.options.tap)
			{
				action.phase = InteractionPhase::PERFORMED;
				action.progress = 1.0;
			}
			else
			{
				action.phase = InteractionPhase::CANCELED;
				action.progress = 0.0;
			}
		}
		else
		{
			action.phase = InteractionPhase::NONE;
			action.progress = 0.0;
		}
	}
	else if (action.options.multiTapCount > 0)
	{
		if (action.releaseCount > 0)
		{
			action.multiTapCount += (int) action.releaseCount;
			action.lastTapTime = now;
		}
		if (action.multiTapCount > 0 && now - action.lastTapTime > action.options.multiTapWindow)
		{
			action.multiTapCount = 0;
			action.phase = InteractionPhase::CANCELED;
			action.progress = 0.0;
		}
		else if (action.multiTapCount >= action.options.multiTapCount)
		{
			action.phase = InteractionPhase::PERFORMED;
			action.progress = 1.0;
			action.multiTapCount = 0;
		}
		else if (action.multiTapCount > 0)
		{
			action.phase = InteractionPhase::ONGOING;
			action.progress = (double) action.multiTapCount / (double) action.options.multiTapCount;
		}
		else
		{
			action.phase = InteractionPhase::NONE;
			action.progress = 0.0;
		}
	}
	else
	{
		action.phase = InteractionPhase::NONE;
		action.progress = 0.0;
	}

	if (action.options.repeatRate > 0.0)
	{
		if (action.down)
		{
			if (action.pressed || action.nextRepeatTime <= 0.0)
				action.nextRepeatTime = action.pressTime + action.options.repeatDelay;
			action.repeatCount = 0;
			if (action.nextRepeatTime > 0.0 && now >= action.nextRepeatTime)
			{
				double missed = std::floor((now - action.nextRepeatTime) / action.options.repeatRate) + 1.0;
				missed = std::max(1.0, std::min(missed, 4294967295.0));
				action.repeatCount = (uint32_t) missed;
				action.nextRepeatTime += missed * action.options.repeatRate;
			}
		}
		else
		{
			action.repeatCount = 0;
			action.nextRepeatTime = 0.0;
		}
	}
	else
	{
		action.repeatCount = 0;
	}

	if (action.options.buffer > 0.0)
	{
		double cutoff = now - action.options.buffer;
		action.bufferedPresses.erase(
			std::remove_if(action.bufferedPresses.begin(), action.bufferedPresses.end(),
				[cutoff](double t) { return t < cutoff; }),
			action.bufferedPresses.end());
	}
	else
	{
		action.bufferedPresses.clear();
	}
}

void InputState::update(double dt)
{
	if (!(dt >= 0.0) || !std::isfinite(dt))
		dt = 0.0;

	// On web and some backends gamepad state is polled, not event-driven.
	SDL_UpdateGamepads();

	drainedEvents.clear();
	{
		std::lock_guard<std::mutex> lock(queueMutex);
		drainedEvents.swap(queue);
	}

	double now = clock + dt;
	clock = now;

	refreshActiveContexts();

	input_arbiter::Claims claims = input_arbiter::getClaims();
	bool suppressMouse = claims.mouse;
	bool suppressKeyboard = claims.keyboard;
	bool mouseEntered = suppressMouse && !suppressedMouse;
	bool keyboardEntered = suppressKeyboard && !suppressedKeyboard;
	suppressedMouse = suppressMouse;
	suppressedKeyboard = suppressKeyboard;

	pointer.pressed = false;
	pointer.released = false;

	for (Context *context : active)
	{
		for (ActionDef &action : context->actions)
		{
			action.pressed = false;
			action.released = false;
			action.pressCount = 0;
			action.releaseCount = 0;
			action.repeatCount = 0;
		}
	}

	if (mouseEntered || keyboardEntered)
	{
		for (Context *context : active)
		{
			for (ActionDef &action : context->actions)
			{
				if (!action.seeded)
					continue;
				action.bufferedPresses.clear();
				action.phase = InteractionPhase::NONE;
				action.progress = 0.0;
				action.holdFired = false;
				action.multiTapCount = 0;
				action.nextRepeatTime = 0.0;
				action.suppressEdgesOnce = true;
			}
		}
	}

	previousPointerDown = pointerDown(raw);

	std::vector<ActionDef *> unseeded;
	for (Context *context : active)
	{
		for (ActionDef &action : context->actions)
		{
			if (!action.seeded)
				unseeded.push_back(&action);
		}
	}

	for (const RawEvent &event : drainedEvents)
	{
		bool isKeyboardEvent = event.kind == RawEvent::KEY_DOWN || event.kind == RawEvent::KEY_UP;
		bool isMouseEvent = event.kind == RawEvent::MOUSE_MOVE || event.kind == RawEvent::MOUSE_DOWN
			|| event.kind == RawEvent::MOUSE_UP || event.kind == RawEvent::FINGER_DOWN
			|| event.kind == RawEvent::FINGER_UP || event.kind == RawEvent::FINGER_MOVE;
		if ((isKeyboardEvent && suppressKeyboard) || (isMouseEvent && suppressMouse))
		{
			applyEvent(event);
			continue;
		}

		for (size_t i = 0; i < unseeded.size();)
		{
			ActionDef &action = *unseeded[i];
			if (event.seq > action.activationSeq)
			{
				seedAction(action);
				unseeded[i] = unseeded.back();
				unseeded.pop_back();
			}
			else
			{
				i++;
			}
		}

		applyEvent(event);
		updatePointerEdges();

		if (eventAffectsActions(event))
			evaluateActions();
	}

	for (ActionDef *action : unseeded)
		seedAction(*action);

	evaluateActions();

	for (Context *context : active)
	{
		for (ActionDef &action : context->actions)
			finalizeAction(action, dt);
	}

	updatePointerSnapshot();
	pointer.down = pointerDown(raw);
}

void InputState::clear()
{
	raw = RawState();
	pointer = PointerState();
	pointerKnown = false;
	previousPointerDown = false;
	suppressedMouse = false;
	suppressedKeyboard = false;

	uint64_t seq = sequence();
	for (auto &entry : contexts)
	{
		for (ActionDef &action : entry.second->actions)
		{
			action.resetRuntime();
			action.seeded = false;
			action.activationSeq = seq;
		}
	}
}

void InputState::setPointerTransform(const Matrix4 &matrix)
{
	pointerMatrix = matrix;
	hasPointerTransform = true;
}

} // lovex
} // love
