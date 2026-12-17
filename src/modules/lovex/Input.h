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

#include "Vec.h"
#include "common/Matrix.h"

struct lua_State;

// SDL
#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace love
{
namespace lovex
{

enum class ActionType
{
	BUTTON,
	AXIS,
	VECTOR2
};

enum class InteractionPhase
{
	NONE,
	STARTED,
	ONGOING,
	PERFORMED,
	CANCELED
};

const char *getInteractionPhaseName(InteractionPhase phase);

// Native hook used by lovex.screen.Manager to keep lovex.input's pointer transform in sync.
void setPointerTransformFromManager(lua_State *L, const Matrix4 &matrix);
void clearPointerTransformFromManager(lua_State *L);

struct ActionOptions
{
	double buffer = 0.0;

	double threshold = 0.5;
	double releaseThreshold = 0.4;

	double deadzone = 0.0;

	double hold = 0.0;
	double tap = 0.0;

	int multiTapCount = 0;
	double multiTapWindow = 0.0;

	double repeatDelay = 0.0;
	double repeatRate = 0.0;

	std::vector<std::string> modifiers;
	std::string chord;
};

struct Binding
{
	enum Kind
	{
		SCANCODE,
		KEYCODE,
		MOUSE_BUTTON,
		PAD_BUTTON,
		PAD_AXIS,
		STICK,
		STICK_DIRECTION,
		DPAD,
		KEY_VECTOR
	};

	Kind kind = SCANCODE;
	int code = 0;
	int side = 0; // 0 = left, 1 = right for STICK
	std::string label;

	struct Direction
	{
		Kind kind = SCANCODE;
		int code = 0;
		std::string label;
	};

	// Up, down, left, right for KEY_VECTOR.
	Direction directions[4];
};

struct ActionDef
{
	std::string name;
	ActionType type = ActionType::BUTTON;
	ActionOptions options;
	std::vector<Binding> bindings;

	uint64_t activationSeq = 0;
	bool seeded = false;

	bool down = false;
	bool pressed = false;
	bool released = false;
	uint32_t pressCount = 0;
	uint32_t releaseCount = 0;

	double scalar = 0.0;
	Vec2 vector;
	std::string source;

	double pressTime = 0.0;
	double releaseTime = 0.0;

	std::vector<double> bufferedPresses;

	InteractionPhase phase = InteractionPhase::NONE;
	double progress = 0.0;
	uint32_t repeatCount = 0;
	double nextRepeatTime = 0.0;
	bool holdFired = false;
	bool suppressEdgesOnce = false;

	int multiTapCount = 0;
	double lastTapTime = 0.0;

	void resetRuntime();
};

struct TouchPoint
{
	double x = 0.0;
	double y = 0.0;
};

struct PadState
{
	bool connected = false;
	std::unordered_set<int> buttons;
	double axes[SDL_GAMEPAD_AXIS_COUNT] = {};
};

struct RawState
{
	std::unordered_set<int> keysDown;
	std::unordered_set<int> keycodesDown;
	std::unordered_set<int> mouseButtons;
	double mouseX = 0.0;
	double mouseY = 0.0;
	std::map<int64_t, TouchPoint> touches;
	std::map<int, PadState> pads;

	void clearKeyboard();
	void clearPointer();
};

struct RawEvent
{
	enum Kind
	{
		KEY_DOWN,
		KEY_UP,
		MOUSE_DOWN,
		MOUSE_UP,
		MOUSE_MOVE,
		MOUSE_WHEEL,
		PAD_DOWN,
		PAD_UP,
		PAD_AXIS,
		PAD_ADDED,
		PAD_REMOVED,
		FINGER_DOWN,
		FINGER_UP,
		FINGER_MOVE,
		FOCUS_LOST
	};

	Kind kind = KEY_DOWN;
	uint64_t seq = 0;

	int scan = 0;
	int key = 0;
	int button = 0;
	int axis = 0;
	int device = 0;

	double value = 0.0;
	double x = 0.0;
	double y = 0.0;
	double dx = 0.0;
	double dy = 0.0;

	int64_t finger = 0;

	bool repeat = false;
};

class Context
{
public:
	Context(const std::string &name);

	std::string name;
	int priority = 0;
	bool exclusive = false;
	bool enabled = true;

	bool activeLastTick = false;
	bool pendingPush = false;
	uint64_t activationSeq = 0;

	std::vector<ActionDef> actions;
	std::unordered_map<std::string_view, size_t> actionIndex;

	ActionDef *findAction(std::string_view actionName);
	const ActionDef *findAction(std::string_view actionName) const;
	void rebuildIndex();
	void resetRuntime();
	void clear();
};

struct PointerState
{
	double x = 0.0;
	double y = 0.0;
	double dx = 0.0;
	double dy = 0.0;
	bool down = false;
	bool pressed = false;
	bool released = false;
	std::string source = "mouse";
};

class InputState
{
public:
	InputState();
	~InputState();

	Context *getOrCreateContext(const std::string &name);
	Context *getContext(const std::string &name);
	Context *getDefaultContext() const { return defaultContext; }

	void addAction(Context *context, ActionDef action);
	ActionDef *findAction(std::string_view name);
	const ActionDef *findAction(std::string_view name) const;

	void pushContext(Context *context);
	Context *popContext(Context *context);
	void removeContext(Context *context);

	void update(double dt);
	void enqueue(const RawEvent &event);
	void captureSDL(const SDL_Event &event);
	void inject(const RawEvent &event) { enqueue(event); }

	void clear();
	void setPointerTransform(const Matrix4 &matrix);
	void clearPointerTransform() { hasPointerTransform = false; }
	const Matrix4 &getPointerMatrix() const { return pointerMatrix; }
	bool hasPointerTransform = false;

	const PointerState &getPointer() const { return pointer; }
	uint64_t sequence();
	double getTime() const { return clock; }

	RawState raw;

private:
	struct Candidate;

	void refreshActiveContexts();
	void applyEvent(const RawEvent &event);
	void updatePointerEdges();
	void updatePointerSnapshot();
	void seedAction(ActionDef &action);
	void evaluateActions();
	Candidate evaluateAction(const ActionDef &action, const std::unordered_set<uint64_t> &claimed, std::vector<uint64_t> &claims) const;
	void applyCandidate(ActionDef &action, const Candidate &candidate);
	void finalizeAction(ActionDef &action, double dt);
	void openGamepad(int id);
	void closeGamepad(int id);
	void openInitialGamepads();
	void closeAllGamepads();

	static bool eventAffectsActions(const RawEvent &event);

	Context *defaultContext = nullptr;
	std::unordered_map<std::string, std::unique_ptr<Context>> contexts;

	std::vector<Context *> stack;
	std::vector<Context *> active;

	std::vector<RawEvent> queue;
	std::vector<RawEvent> drainedEvents;
	std::mutex queueMutex;
	uint64_t nextEventSeq = 0;

	std::map<int, SDL_Gamepad *> gamepadHandles;
	std::unordered_set<int> closedGamepads;

	double clock = 0.0;

	PointerState pointer;
	double pointerScreenX = 0.0;
	double pointerScreenY = 0.0;
	double previousPointerScreenX = 0.0;
	double previousPointerScreenY = 0.0;
	bool previousPointerDown = false;
	bool pointerKnown = false;
	bool suppressedMouse = false;
	bool suppressedKeyboard = false;

	Matrix4 pointerMatrix;
};

} // lovex
} // love
