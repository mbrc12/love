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

#include "ImGui.h"
#include "InputArbiter.h"

// LOVE
#include "common/Exception.h"
#include "common/Module.h"
#include "common/Matrix.h"
#include "filesystem/Filesystem.h"
#include "filesystem/FileData.h"
#include "graphics/Graphics.h"
#include "graphics/Mesh.h"
#include "graphics/Texture.h"
#include "image/Image.h"
#include "image/ImageData.h"
#if defined(LOVE_ENABLE_WINDOW)
#include "window/Window.h"
#endif

// Dear ImGui
#include "libraries/imgui/imgui.h"

// SDL
#include <SDL3/SDL.h>

// STD
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <utility>
#include <vector>

namespace love
{
namespace lovex
{

love::Type ImGuiContext::type("ImguiContext", &Object::type);

namespace
{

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

SDL_Window *currentSDLWindow()
{
#if defined(LOVE_ENABLE_WINDOW)
	auto window = Module::getInstance<window::Window>(Module::M_WINDOW);
	if (window)
		return static_cast<SDL_Window *>(window->getHandle());
#endif
	return nullptr;
}

ImGuiKey keyEventToImGuiKey(SDL_Keycode keycode, SDL_Scancode scancode)
{
	// Keypad keys are identified by scancode in SDL3.
	switch (scancode)
	{
		case SDL_SCANCODE_KP_0: return ImGuiKey_Keypad0;
		case SDL_SCANCODE_KP_1: return ImGuiKey_Keypad1;
		case SDL_SCANCODE_KP_2: return ImGuiKey_Keypad2;
		case SDL_SCANCODE_KP_3: return ImGuiKey_Keypad3;
		case SDL_SCANCODE_KP_4: return ImGuiKey_Keypad4;
		case SDL_SCANCODE_KP_5: return ImGuiKey_Keypad5;
		case SDL_SCANCODE_KP_6: return ImGuiKey_Keypad6;
		case SDL_SCANCODE_KP_7: return ImGuiKey_Keypad7;
		case SDL_SCANCODE_KP_8: return ImGuiKey_Keypad8;
		case SDL_SCANCODE_KP_9: return ImGuiKey_Keypad9;
		case SDL_SCANCODE_KP_PERIOD: return ImGuiKey_KeypadDecimal;
		case SDL_SCANCODE_KP_DIVIDE: return ImGuiKey_KeypadDivide;
		case SDL_SCANCODE_KP_MULTIPLY: return ImGuiKey_KeypadMultiply;
		case SDL_SCANCODE_KP_MINUS: return ImGuiKey_KeypadSubtract;
		case SDL_SCANCODE_KP_PLUS: return ImGuiKey_KeypadAdd;
		case SDL_SCANCODE_KP_ENTER: return ImGuiKey_KeypadEnter;
		case SDL_SCANCODE_KP_EQUALS: return ImGuiKey_KeypadEqual;
		default: break;
	}

	switch (keycode)
	{
		case SDLK_TAB: return ImGuiKey_Tab;
		case SDLK_LEFT: return ImGuiKey_LeftArrow;
		case SDLK_RIGHT: return ImGuiKey_RightArrow;
		case SDLK_UP: return ImGuiKey_UpArrow;
		case SDLK_DOWN: return ImGuiKey_DownArrow;
		case SDLK_PAGEUP: return ImGuiKey_PageUp;
		case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
		case SDLK_HOME: return ImGuiKey_Home;
		case SDLK_END: return ImGuiKey_End;
		case SDLK_INSERT: return ImGuiKey_Insert;
		case SDLK_DELETE: return ImGuiKey_Delete;
		case SDLK_BACKSPACE: return ImGuiKey_Backspace;
		case SDLK_SPACE: return ImGuiKey_Space;
		case SDLK_RETURN: return ImGuiKey_Enter;
		case SDLK_ESCAPE: return ImGuiKey_Escape;
		case SDLK_COMMA: return ImGuiKey_Comma;
		case SDLK_PERIOD: return ImGuiKey_Period;
		case SDLK_SEMICOLON: return ImGuiKey_Semicolon;
		case SDLK_CAPSLOCK: return ImGuiKey_CapsLock;
		case SDLK_SCROLLLOCK: return ImGuiKey_ScrollLock;
		case SDLK_NUMLOCKCLEAR: return ImGuiKey_NumLock;
		case SDLK_PRINTSCREEN: return ImGuiKey_PrintScreen;
		case SDLK_PAUSE: return ImGuiKey_Pause;
		case SDLK_LCTRL: return ImGuiKey_LeftCtrl;
		case SDLK_LSHIFT: return ImGuiKey_LeftShift;
		case SDLK_LALT: return ImGuiKey_LeftAlt;
		case SDLK_LGUI: return ImGuiKey_LeftSuper;
		case SDLK_RCTRL: return ImGuiKey_RightCtrl;
		case SDLK_RSHIFT: return ImGuiKey_RightShift;
		case SDLK_RALT: return ImGuiKey_RightAlt;
		case SDLK_RGUI: return ImGuiKey_RightSuper;
		case SDLK_APPLICATION: return ImGuiKey_Menu;
		case SDLK_0: return ImGuiKey_0;
		case SDLK_1: return ImGuiKey_1;
		case SDLK_2: return ImGuiKey_2;
		case SDLK_3: return ImGuiKey_3;
		case SDLK_4: return ImGuiKey_4;
		case SDLK_5: return ImGuiKey_5;
		case SDLK_6: return ImGuiKey_6;
		case SDLK_7: return ImGuiKey_7;
		case SDLK_8: return ImGuiKey_8;
		case SDLK_9: return ImGuiKey_9;
		case SDLK_A: return ImGuiKey_A;
		case SDLK_B: return ImGuiKey_B;
		case SDLK_C: return ImGuiKey_C;
		case SDLK_D: return ImGuiKey_D;
		case SDLK_E: return ImGuiKey_E;
		case SDLK_F: return ImGuiKey_F;
		case SDLK_G: return ImGuiKey_G;
		case SDLK_H: return ImGuiKey_H;
		case SDLK_I: return ImGuiKey_I;
		case SDLK_J: return ImGuiKey_J;
		case SDLK_K: return ImGuiKey_K;
		case SDLK_L: return ImGuiKey_L;
		case SDLK_M: return ImGuiKey_M;
		case SDLK_N: return ImGuiKey_N;
		case SDLK_O: return ImGuiKey_O;
		case SDLK_P: return ImGuiKey_P;
		case SDLK_Q: return ImGuiKey_Q;
		case SDLK_R: return ImGuiKey_R;
		case SDLK_S: return ImGuiKey_S;
		case SDLK_T: return ImGuiKey_T;
		case SDLK_U: return ImGuiKey_U;
		case SDLK_V: return ImGuiKey_V;
		case SDLK_W: return ImGuiKey_W;
		case SDLK_X: return ImGuiKey_X;
		case SDLK_Y: return ImGuiKey_Y;
		case SDLK_Z: return ImGuiKey_Z;
		case SDLK_F1: return ImGuiKey_F1;
		case SDLK_F2: return ImGuiKey_F2;
		case SDLK_F3: return ImGuiKey_F3;
		case SDLK_F4: return ImGuiKey_F4;
		case SDLK_F5: return ImGuiKey_F5;
		case SDLK_F6: return ImGuiKey_F6;
		case SDLK_F7: return ImGuiKey_F7;
		case SDLK_F8: return ImGuiKey_F8;
		case SDLK_F9: return ImGuiKey_F9;
		case SDLK_F10: return ImGuiKey_F10;
		case SDLK_F11: return ImGuiKey_F11;
		case SDLK_F12: return ImGuiKey_F12;
		case SDLK_F13: return ImGuiKey_F13;
		case SDLK_F14: return ImGuiKey_F14;
		case SDLK_F15: return ImGuiKey_F15;
		case SDLK_F16: return ImGuiKey_F16;
		case SDLK_F17: return ImGuiKey_F17;
		case SDLK_F18: return ImGuiKey_F18;
		case SDLK_F19: return ImGuiKey_F19;
		case SDLK_F20: return ImGuiKey_F20;
		case SDLK_F21: return ImGuiKey_F21;
		case SDLK_F22: return ImGuiKey_F22;
		case SDLK_F23: return ImGuiKey_F23;
		case SDLK_F24: return ImGuiKey_F24;
		case SDLK_AC_BACK: return ImGuiKey_AppBack;
		case SDLK_AC_FORWARD: return ImGuiKey_AppForward;
		default: break;
	}

	switch (scancode)
	{
		case SDL_SCANCODE_GRAVE: return ImGuiKey_GraveAccent;
		case SDL_SCANCODE_MINUS: return ImGuiKey_Minus;
		case SDL_SCANCODE_EQUALS: return ImGuiKey_Equal;
		case SDL_SCANCODE_LEFTBRACKET: return ImGuiKey_LeftBracket;
		case SDL_SCANCODE_RIGHTBRACKET: return ImGuiKey_RightBracket;
		case SDL_SCANCODE_NONUSBACKSLASH: return ImGuiKey_Oem102;
		case SDL_SCANCODE_BACKSLASH: return ImGuiKey_Backslash;
		case SDL_SCANCODE_SEMICOLON: return ImGuiKey_Semicolon;
		case SDL_SCANCODE_APOSTROPHE: return ImGuiKey_Apostrophe;
		case SDL_SCANCODE_COMMA: return ImGuiKey_Comma;
		case SDL_SCANCODE_PERIOD: return ImGuiKey_Period;
		case SDL_SCANCODE_SLASH: return ImGuiKey_Slash;
		default: break;
	}

	return ImGuiKey_None;
}

void updateKeyModifiers(unsigned int mods)
{
	ImGuiIO &io = ImGui::GetIO();
	io.AddKeyEvent(ImGuiMod_Ctrl, (mods & SDL_KMOD_CTRL) != 0);
	io.AddKeyEvent(ImGuiMod_Shift, (mods & SDL_KMOD_SHIFT) != 0);
	io.AddKeyEvent(ImGuiMod_Alt, (mods & SDL_KMOD_ALT) != 0);
	io.AddKeyEvent(ImGuiMod_Super, (mods & SDL_KMOD_GUI) != 0);
}

int mapMouseButton(Uint8 button)
{
	switch (button)
	{
		case SDL_BUTTON_LEFT: return 0;
		case SDL_BUTTON_RIGHT: return 1;
		case SDL_BUTTON_MIDDLE: return 2;
		case SDL_BUTTON_X1: return 3;
		case SDL_BUTTON_X2: return 4;
		default: return -1;
	}
}

} // namespace

struct ImGuiContext::Impl
{
	struct RawEvent
	{
		enum Kind
		{
			MOUSE_POS,
			MOUSE_BUTTON,
			MOUSE_WHEEL,
			KEY,
			TEXT,
			FOCUS
		};

		Kind kind = MOUSE_POS;
		double x = 0.0;
		double y = 0.0;
		int button = 0;
		int key = 0;
		int scancode = 0;
		unsigned int mods = 0;
		bool down = false;
		bool repeat = false;
		std::string text;
	};

	struct MeshSlot
	{
		StrongRef<graphics::Mesh> mesh;
		int vertexCapacity = 0;
	};

	::ImGuiContext *ctx = nullptr;
	Settings settings;

	bool frameActive = false;

	bool inputInstalled = false;
	bool textInputStartedByUs = false;
	mutable std::mutex queueMutex;
	std::vector<RawEvent> queue;

	SDL_Window *watchedWindow = nullptr;
	std::atomic<SDL_WindowID> watchedWindowID{0};

	graphics::Graphics *graphicsInstance = nullptr;
	StrongRef<graphics::Texture> fontTexture;
	std::vector<MeshSlot> meshes;

	std::vector<unsigned char> fontData;

	Matrix4 screenProjection;
	int displayWidth = 0;
	int displayHeight = 0;
	double displayScale = 1.0;

	std::string clipboardText;

	Impl(const Settings &settings_) : settings(settings_) {}
	~Impl();

	static bool SDLCALL eventWatch(void *userdata, SDL_Event *event)
	{
		static_cast<Impl *>(userdata)->captureSDL(*event);
		return true;
	}

	bool belongsToWindow(Uint32 windowID) const
	{
		SDL_WindowID watched = watchedWindowID.load(std::memory_order_relaxed);
		if (watched == 0)
			return windowID == 0;
		return windowID == 0 || windowID == watched;
	}

	void enqueue(RawEvent event)
	{
		std::lock_guard<std::mutex> lock(queueMutex);
		queue.push_back(std::move(event));
	}

	void captureSDL(const SDL_Event &event)
	{
		RawEvent queued;

		switch (event.type)
		{
			case SDL_EVENT_MOUSE_MOTION:
				if (event.motion.which == SDL_TOUCH_MOUSEID || !belongsToWindow(event.motion.windowID))
					return;
				queued.kind = RawEvent::MOUSE_POS;
				queued.x = event.motion.x;
				queued.y = event.motion.y;
				enqueue(std::move(queued));
				break;
			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			case SDL_EVENT_MOUSE_BUTTON_UP:
			{
				if (event.button.which == SDL_TOUCH_MOUSEID || !belongsToWindow(event.button.windowID))
					return;
				int button = mapMouseButton(event.button.button);
				if (button < 0)
					return;
				queued.kind = RawEvent::MOUSE_POS;
				queued.x = event.button.x;
				queued.y = event.button.y;
				enqueue(std::move(queued));
				queued = RawEvent();
				queued.kind = RawEvent::MOUSE_BUTTON;
				queued.button = button;
				queued.down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
				enqueue(std::move(queued));
				break;
			}
			case SDL_EVENT_MOUSE_WHEEL:
			{
				if (event.wheel.which == SDL_TOUCH_MOUSEID || !belongsToWindow(event.wheel.windowID))
					return;
				queued.kind = RawEvent::MOUSE_WHEEL;
				double wheelX = event.wheel.x;
				double wheelY = event.wheel.y;
				if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
				{
					wheelX = -wheelX;
					wheelY = -wheelY;
				}
				queued.x = -wheelX;
				queued.y = wheelY;
				enqueue(std::move(queued));
				break;
			}
			case SDL_EVENT_KEY_DOWN:
			case SDL_EVENT_KEY_UP:
				if (!belongsToWindow(event.key.windowID))
					return;
				queued.kind = RawEvent::KEY;
				queued.key = (int) event.key.key;
				queued.scancode = (int) event.key.scancode;
				queued.mods = (unsigned int) event.key.mod;
				queued.down = event.type == SDL_EVENT_KEY_DOWN;
				queued.repeat = event.key.repeat != 0;
				enqueue(std::move(queued));
				break;
			case SDL_EVENT_TEXT_INPUT:
				if (!belongsToWindow(event.text.windowID))
					return;
				queued.kind = RawEvent::TEXT;
				queued.text = event.text.text ? event.text.text : "";
				enqueue(std::move(queued));
				break;
			case SDL_EVENT_WINDOW_FOCUS_GAINED:
			case SDL_EVENT_WINDOW_FOCUS_LOST:
				if (!belongsToWindow(event.window.windowID))
					return;
				queued.kind = RawEvent::FOCUS;
				queued.down = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
				enqueue(std::move(queued));
				break;
			default:
				break;
		}
	}

	void installInput()
	{
		if (inputInstalled)
			return;

		SDL_InitSubSystem(SDL_INIT_EVENTS);
		watchedWindow = currentSDLWindow();
		watchedWindowID = watchedWindow ? SDL_GetWindowID(watchedWindow) : 0;
		SDL_AddEventWatch(eventWatch, this);
		inputInstalled = true;

		float mx = 0.0f;
		float my = 0.0f;
		SDL_GetMouseState(&mx, &my);
		RawEvent initial;
		initial.kind = RawEvent::MOUSE_POS;
		initial.x = mx;
		initial.y = my;
		enqueue(std::move(initial));
	}

	void uninstallInput()
	{
		if (!inputInstalled)
			return;
		SDL_RemoveEventWatch(eventWatch, this);
		inputInstalled = false;
		if (textInputStartedByUs && watchedWindow != nullptr)
		{
			SDL_StopTextInput(watchedWindow);
			textInputStartedByUs = false;
		}
		{
			std::lock_guard<std::mutex> lock(queueMutex);
			queue.clear();
		}
		SDL_QuitSubSystem(SDL_INIT_EVENTS);
	}

	void updateScreen(graphics::Graphics *gfx)
	{
		int width = gfx->getWidth();
		int height = gfx->getHeight();
		if (width <= 0 || height <= 0)
			throw love::Exception("lovex.gui.imgui requires a positive window size");

		double scale = 1.0;
		int pixelWidth = gfx->getPixelWidth();
		if (pixelWidth > 0)
			scale = (double) pixelWidth / (double) width;

		if (graphicsInstance != gfx)
		{
			graphicsInstance = gfx;
			meshes.clear();
			fontTexture.set(nullptr, Acquire::NORETAIN);
		}

		if (fontTexture.get() == nullptr)
			createFontTexture(gfx);

		if (width != displayWidth || height != displayHeight || scale != displayScale)
		{
			displayWidth = width;
			displayHeight = height;
			displayScale = scale;
			screenProjection = Matrix4::ortho(0.0f, (float) width, (float) height, 0.0f, -10.0f, 10.0f);

			ImGuiIO &io = ImGui::GetIO();
			io.DisplaySize = ImVec2((float) width, (float) height);
			io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
		}
	}

	void createFontTexture(graphics::Graphics *gfx)
	{
		auto image = Module::getInstance<image::Image>(Module::M_IMAGE);
		if (image == nullptr)
			throw love::Exception("lovex.gui.imgui requires the love.image module");

		ImGuiIO &io = ImGui::GetIO();
		unsigned char *pixels = nullptr;
		int width = 0;
		int height = 0;
		io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
		if (pixels == nullptr || width <= 0 || height <= 0)
			throw love::Exception("Could not build the ImGui font atlas");

		StrongRef<image::ImageData> imageData(image->newImageData(width, height, PIXELFORMAT_RGBA8_UNORM), Acquire::NORETAIN);
		if (imageData.get() == nullptr)
			throw love::Exception("Could not create the ImGui font atlas image");

		std::memcpy(imageData->getData(), pixels, imageData->getSize());

		graphics::Texture::Settings settings;
		settings.type = graphics::TEXTURE_2D;
		settings.width = width;
		settings.height = height;
		settings.mipmaps = graphics::Texture::MIPMAPS_NONE;

		graphics::Texture::Slices slices(graphics::TEXTURE_2D);
		slices.set(0, 0, imageData.get());

		fontTexture.set(gfx->newTexture(settings, &slices), Acquire::NORETAIN);
		if (fontTexture.get() == nullptr)
			throw love::Exception("Could not create the ImGui font atlas texture");

		graphics::SamplerState sampler;
		sampler.minFilter = graphics::SamplerState::FILTER_LINEAR;
		sampler.magFilter = graphics::SamplerState::FILTER_LINEAR;
		sampler.mipmapFilter = graphics::SamplerState::MIPMAP_FILTER_NONE;
		sampler.wrapU = graphics::SamplerState::WRAP_CLAMP;
		sampler.wrapV = graphics::SamplerState::WRAP_CLAMP;
		sampler.wrapW = graphics::SamplerState::WRAP_CLAMP;
		fontTexture->setSamplerState(sampler);

		io.Fonts->SetTexID((ImTextureID) (uintptr_t) fontTexture.get());
	}

	void configureFonts(graphics::Graphics *gfx)
	{
		ImGuiIO &io = ImGui::GetIO();

		double dpiScale = 1.0;
		int width = gfx->getWidth();
		int pixelWidth = gfx->getPixelWidth();
		if (width > 0 && pixelWidth > 0)
			dpiScale = (double) pixelWidth / (double) width;

		float fontSize = (float) settings.fontSize;

		if (settings.font.empty())
		{
			ImFontConfig config;
			config.SizePixels = fontSize;
			config.RasterizerDensity = (float) dpiScale;
			if (io.Fonts->AddFontDefault(&config) == nullptr)
				throw love::Exception("Could not load the default ImGui font");
		}
		else
		{
			auto filesystem = Module::getInstance<filesystem::Filesystem>(Module::M_FILESYSTEM);
			if (filesystem == nullptr)
				throw love::Exception("lovex.gui.imgui requires the love.filesystem module");

			StrongRef<filesystem::FileData> fileData(filesystem->read(settings.font.c_str()), Acquire::NORETAIN);
			if (fileData.get() == nullptr)
				throw love::Exception("Could not open ImGui font: %s", settings.font.c_str());
			if (fileData->getSize() == 0)
				throw love::Exception("ImGui font is empty: %s", settings.font.c_str());

			const unsigned char *bytes = static_cast<const unsigned char *>(fileData->getData());
			fontData.assign(bytes, bytes + fileData->getSize());

			ImFontConfig config;
			config.FontDataOwnedByAtlas = false;
			config.SizePixels = fontSize;
			config.RasterizerDensity = (float) dpiScale;
			if (io.Fonts->AddFontFromMemoryTTF(fontData.data(), (int) fontData.size(), fontSize, &config) == nullptr)
				throw love::Exception("Could not load ImGui font: %s", settings.font.c_str());
		}

		io.FontGlobalScale = 1.0f;
	}

	static const char *getClipboardText(::ImGuiContext *)
	{
		ImGuiIO &io = ImGui::GetIO();
		auto *impl = static_cast<Impl *>(io.BackendPlatformUserData);
		char *text = SDL_GetClipboardText();
		if (impl != nullptr)
		{
			impl->clipboardText = text ? text : "";
		}
		if (text != nullptr)
			SDL_free(text);
		return impl != nullptr ? impl->clipboardText.c_str() : "";
	}

	static void setClipboardText(::ImGuiContext *, const char *text)
	{
		SDL_SetClipboardText(text ? text : "");
	}

	static void setImeData(::ImGuiContext *, ::ImGuiViewport *, ::ImGuiPlatformImeData *data)
	{
		ImGuiIO &io = ImGui::GetIO();
		auto *impl = static_cast<Impl *>(io.BackendPlatformUserData);
		if (impl == nullptr)
			return;

		SDL_Window *window = impl->watchedWindow;
		if (window == nullptr)
			window = currentSDLWindow();
		if (window == nullptr)
			return;

		if (data != nullptr && data->WantVisible)
		{
			SDL_Rect rect;
			rect.x = (int) data->InputPos.x;
			rect.y = (int) data->InputPos.y;
			rect.w = 1;
			rect.h = (int) data->InputLineHeight;
			SDL_SetTextInputArea(window, &rect, 0);
			if (!SDL_TextInputActive(window))
			{
				SDL_StartTextInput(window);
				impl->textInputStartedByUs = true;
			}
		}
		else if (impl->textInputStartedByUs)
		{
			SDL_StopTextInput(window);
			impl->textInputStartedByUs = false;
		}
	}

	void applyQueuedEvents()
	{
		std::vector<RawEvent> events;
		{
			std::lock_guard<std::mutex> lock(queueMutex);
			events.swap(queue);
		}

		if (!inputInstalled)
			return;

		ImGuiIO &io = ImGui::GetIO();
		for (const RawEvent &queued : events)
		{
			RawEvent event = queued;
			if (event.kind == RawEvent::MOUSE_POS)
			{
				clampToWindow(event.x, event.y);
				windowToDPICoords(event.x, event.y);
			}
			switch (event.kind)
			{
				case RawEvent::MOUSE_POS:
					io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
					io.AddMousePosEvent((float) event.x, (float) event.y);
					break;
				case RawEvent::MOUSE_BUTTON:
					io.AddMouseButtonEvent(event.button, event.down);
					break;
				case RawEvent::MOUSE_WHEEL:
					io.AddMouseWheelEvent((float) event.x, (float) event.y);
					break;
				case RawEvent::KEY:
				{
					updateKeyModifiers(event.mods);
					ImGuiKey key = keyEventToImGuiKey((SDL_Keycode) event.key, (SDL_Scancode) event.scancode);
					if (key != ImGuiKey_None)
					{
						io.AddKeyEvent(key, event.down);
						io.SetKeyEventNativeData(key, event.key, event.scancode, event.scancode);
					}
					break;
				}
				case RawEvent::TEXT:
					io.AddInputCharactersUTF8(event.text.c_str());
					break;
				case RawEvent::FOCUS:
					io.AddFocusEvent(event.down);
					break;
			}
		}
	}

	graphics::Mesh *ensureMesh(graphics::Graphics *gfx, size_t slotIndex, int vertexCount)
	{
		if (slotIndex >= meshes.size())
			meshes.resize(slotIndex + 1);

		constexpr int MAX_IMGUI_VERTICES = 65535;
		if (vertexCount <= 0 || vertexCount > MAX_IMGUI_VERTICES)
			throw love::Exception("ImGui draw list has %d vertices; 16-bit indices support at most %d", vertexCount, MAX_IMGUI_VERTICES);

		MeshSlot &slot = meshes[slotIndex];
		if (slot.mesh.get() == nullptr || slot.vertexCapacity < vertexCount)
		{
			int capacity = 256;
			if (slot.vertexCapacity > 0)
				capacity = slot.vertexCapacity;
			while (capacity < vertexCount)
				capacity *= 2;
			capacity = std::min(capacity, MAX_IMGUI_VERTICES);
			if (capacity < vertexCount)
				capacity = vertexCount;

			graphics::Mesh *mesh = gfx->newMesh(graphics::Mesh::getDefaultVertexFormat(), capacity, graphics::PRIMITIVE_TRIANGLES, graphics::BUFFERDATAUSAGE_DYNAMIC);
			if (mesh == nullptr)
				throw love::Exception("Could not create an ImGui mesh");

			slot.mesh.set(mesh, Acquire::NORETAIN);
			slot.vertexCapacity = capacity;
		}
		return slot.mesh.get();
	}

	void renderDrawData(graphics::Graphics *gfx)
	{
		if (graphicsInstance != gfx)
		{
			graphicsInstance = gfx;
			meshes.clear();
			fontTexture.set(nullptr, Acquire::NORETAIN);
		}
		if (fontTexture.get() == nullptr)
			createFontTexture(gfx);

		ImDrawData *drawData = ImGui::GetDrawData();
		if (drawData == nullptr || !drawData->Valid || drawData->TotalVtxCount <= 0 || drawData->CmdListsCount <= 0)
			return;

		bool pushed = false;
		std::vector<ImDrawIdx> adjustedScratch;
		try
		{
			gfx->push(graphics::Graphics::STACK_ALL);
			pushed = true;

			// ImGui always draws to the root screen, ignoring cameras and active canvases.
			gfx->setRenderTarget();
			gfx->replaceTransform(Matrix4());
			gfx->setProjection(screenProjection);

			gfx->setShader();
			gfx->setColor(Colorf(1.0f, 1.0f, 1.0f, 1.0f));
			gfx->setBlendMode(graphics::BLEND_ALPHA, graphics::BLENDALPHA_MULTIPLY);
			gfx->setMeshCullMode(graphics::CULL_NONE);
			gfx->setWireframe(false);
			gfx->setDepthMode(graphics::COMPARE_ALWAYS, false);
			gfx->setStencilMode();

			const ImTextureID fontTexID = (ImTextureID) (uintptr_t) fontTexture.get();

			for (int listIndex = 0; listIndex < drawData->CmdListsCount; listIndex++)
			{
				ImDrawList *list = drawData->CmdLists[listIndex];
				const int vertexCount = list->VtxBuffer.Size;
				const int indexCount = list->IdxBuffer.Size;
				if (vertexCount <= 0 || indexCount <= 0)
					continue;

				static_assert(sizeof(ImDrawVert) == sizeof(graphics::Vertex), "ImGui vertex layout must match love.graphics.Vertex");
				static_assert(sizeof(ImDrawIdx) == 2, "lovex.gui.imgui expects 16-bit ImDrawIdx");

				graphics::Mesh *mesh = ensureMesh(gfx, (size_t) listIndex, vertexCount);
				graphics::Vertex *vertices = static_cast<graphics::Vertex *>(mesh->getVertexData());
				std::memcpy(vertices, list->VtxBuffer.Data, (size_t) vertexCount * sizeof(ImDrawVert));
				mesh->setVertexDataModified(0, (size_t) vertexCount * mesh->getVertexStride());

				bool needsAdjust = false;
				for (int c = 0; c < list->CmdBuffer.Size; c++)
				{
					if (list->CmdBuffer[c].ElemCount > 0 && list->CmdBuffer[c].VtxOffset != 0)
					{
						needsAdjust = true;
						break;
					}
				}

				if (needsAdjust)
				{
					adjustedScratch.assign((size_t) list->IdxBuffer.Size, 0);
					for (int c = 0; c < list->CmdBuffer.Size; c++)
					{
						const ImDrawCmd &cmd = list->CmdBuffer[c];
						if (cmd.ElemCount == 0)
							continue;
						for (unsigned int i = 0; i < cmd.ElemCount; i++)
						{
							unsigned int source = cmd.IdxOffset + i;
							if (source >= (unsigned int) list->IdxBuffer.Size)
								continue;
							unsigned int value = (unsigned int) list->IdxBuffer[source] + cmd.VtxOffset;
							if (value > 65535u)
								throw love::Exception("ImGui draw command exceeds the 16-bit index limit");
							adjustedScratch[source] = (ImDrawIdx) value;
						}
					}
					mesh->setVertexMap(graphics::INDEX_UINT16, adjustedScratch.data(), adjustedScratch.size() * sizeof(ImDrawIdx));
				}
				else
				{
					mesh->setVertexMap(graphics::INDEX_UINT16, list->IdxBuffer.Data, list->IdxBuffer.Size * sizeof(ImDrawIdx));
				}

				mesh->setTexture(fontTexture.get());

				for (int c = 0; c < list->CmdBuffer.Size; c++)
				{
					const ImDrawCmd &cmd = list->CmdBuffer[c];
					if (cmd.UserCallback != nullptr || cmd.ElemCount == 0)
						continue;

					ImTextureID texID = cmd.GetTexID();
					if (texID != 0 && texID != fontTexID)
						continue;

					float x0 = std::floor(cmd.ClipRect.x);
					float y0 = std::floor(cmd.ClipRect.y);
					float x1 = std::ceil(cmd.ClipRect.z);
					float y1 = std::ceil(cmd.ClipRect.w);
					x0 = std::max(0.0f, std::min(x0, (float) displayWidth));
					y0 = std::max(0.0f, std::min(y0, (float) displayHeight));
					x1 = std::max(0.0f, std::min(x1, (float) displayWidth));
					y1 = std::max(0.0f, std::min(y1, (float) displayHeight));
					if (x1 <= x0 || y1 <= y0)
						continue;

					gfx->setScissor(FRect{x0, y0, x1 - x0, y1 - y0});
					mesh->setDrawRange((int) cmd.IdxOffset, (int) cmd.ElemCount);
					gfx->draw(mesh, Matrix4());
				}
			}
		}
		catch (...)
		{
			if (pushed)
				gfx->pop();
			throw;
		}

		if (pushed)
			gfx->pop();
	}
};

ImGuiContext::Impl::~Impl()
{
	input_arbiter::clearClaims(this);
	uninstallInput();
	meshes.clear();
	fontTexture.set(nullptr, Acquire::NORETAIN);

	if (ctx != nullptr)
	{
		::ImGuiContext *previous = ImGui::GetCurrentContext();
		ImGui::SetCurrentContext(ctx);
		if (frameActive)
			ImGui::EndFrame();
		ImGuiIO &io = ImGui::GetIO();
		io.BackendPlatformUserData = nullptr;
		io.BackendPlatformName = nullptr;
		io.BackendRendererName = nullptr;
		ImGui::DestroyContext(ctx);
		ctx = nullptr;
		ImGui::SetCurrentContext(previous == ctx ? nullptr : previous);
	}
}

ImGuiContext::ImGuiContext(const Settings &settings)
	: impl(new Impl(settings))
{
	if (!std::isfinite(settings.fontSize) || settings.fontSize <= 0.0)
		throw love::Exception("imgui fontSize must be a positive finite number");
	if (settings.theme != "dark" && settings.theme != "light")
		throw love::Exception("imgui theme must be 'dark' or 'light'");

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before a lovex.gui.imgui context");

	::ImGuiContext *previous = ImGui::GetCurrentContext();

	IMGUI_CHECKVERSION();
	::ImGuiContext *created = ImGui::CreateContext();
	if (created == nullptr)
		throw love::Exception("Could not create the ImGui context");

	impl->ctx = created;
	ImGui::SetCurrentContext(created);

	try
	{
		ImGuiIO &io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.LogFilename = nullptr;
		io.BackendPlatformName = "love";
		io.BackendPlatformUserData = impl.get();
		io.BackendRendererName = "lovex.gui.imgui";

		if (settings.theme == "light")
			ImGui::StyleColorsLight();
		else
			ImGui::StyleColorsDark();

		impl->configureFonts(gfx);
		impl->updateScreen(gfx);

		ImGuiPlatformIO &platformIo = ImGui::GetPlatformIO();
		platformIo.Platform_GetClipboardTextFn = Impl::getClipboardText;
		platformIo.Platform_SetClipboardTextFn = Impl::setClipboardText;
		platformIo.Platform_SetImeDataFn = Impl::setImeData;

		if (settings.input)
			impl->installInput();
	}
	catch (...)
	{
		input_arbiter::clearClaims(impl.get());
		impl->uninstallInput();
		impl->meshes.clear();
		impl->fontTexture.set(nullptr, Acquire::NORETAIN);
		ImGuiIO &io = ImGui::GetIO();
		io.BackendPlatformUserData = nullptr;
		io.BackendPlatformName = nullptr;
		io.BackendRendererName = nullptr;
		ImGui::DestroyContext(created);
		impl->ctx = nullptr;
		ImGui::SetCurrentContext(previous == created ? nullptr : previous);
		throw;
	}

	ImGui::SetCurrentContext(previous);
}

ImGuiContext::~ImGuiContext()
{
}

void ImGuiContext::setCurrentContext() const
{
	ImGui::SetCurrentContext(impl->ctx);
}

void ImGuiContext::beginFrame(double dt)
{
	if (!std::isfinite(dt) || dt <= 0.0)
		throw love::Exception("lovex.gui.imgui.beginFrame dt must be a positive finite number");
	if (impl->frameActive)
		throw love::Exception("lovex.gui.imgui.beginFrame called while a frame is already active");

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before starting an ImGui frame");

	setCurrentContext();

	impl->updateScreen(gfx);
	if (impl->inputInstalled)
	{
		SDL_Window *window = currentSDLWindow();
		if (window != nullptr)
		{
			impl->watchedWindow = window;
			impl->watchedWindowID.store(SDL_GetWindowID(window), std::memory_order_relaxed);
		}
	}
	impl->applyQueuedEvents();

	ImGuiIO &io = ImGui::GetIO();
	io.DeltaTime = (float) dt;
	ImGui::NewFrame();

	impl->frameActive = true;
	if (impl->inputInstalled)
		input_arbiter::setClaims(impl.get(), io.WantCaptureMouse, io.WantCaptureKeyboard || io.WantTextInput);
	else
		input_arbiter::clearClaims(impl.get());
}

bool ImGuiContext::isFrameActive() const
{
	return impl->frameActive;
}

void ImGuiContext::render()
{
	if (!impl->frameActive)
		throw love::Exception("lovex.gui.imgui.render called before beginFrame");

	auto gfx = Module::getInstance<graphics::Graphics>(Module::M_GRAPHICS);
	if (gfx == nullptr)
		throw love::Exception("love.graphics must be created before rendering ImGui");

	setCurrentContext();

	ImGui::Render();
	impl->frameActive = false;

	impl->renderDrawData(gfx);
}

void ImGuiContext::setInputEnabled(bool enabled)
{
	if (enabled == impl->inputInstalled)
		return;

	if (enabled)
	{
		impl->installInput();
	}
	else
	{
		input_arbiter::clearClaims(impl.get());
		impl->uninstallInput();
	}
}

bool ImGuiContext::isInputEnabled() const
{
	return impl->inputInstalled;
}

} // lovex
} // love
