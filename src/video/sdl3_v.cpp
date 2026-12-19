/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file sdl3_v.cpp Implementation of the SDL3 video driver. */

#include "../stdafx.h"
#include "../openttd.h"
#include "../gfx_func.h"
#include "../blitter/factory.hpp"
#include "../thread.h"
#include "../progress.h"
#include "../core/math_func.hpp"
#include "../core/geometry_func.hpp"
#include "../core/utf8.hpp"
#include "../fileio_func.h"
#include "../framerate_type.h"
#include "../window_func.h"
#include "sdl3_v.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>
#ifdef __EMSCRIPTEN__
#	include <emscripten.h>
#	include <emscripten/html5.h>
#endif

#include "../safeguards.h"

void VideoDriver_SDL_Base::MakeDirty(int left, int top, int width, int height)
{
	Rect r = {left, top, left + width, top + height};
	this->dirty_rect = BoundingRect(this->dirty_rect, r);
}

void VideoDriver_SDL_Base::CheckPaletteAnim()
{
	if (!CopyPalette(this->local_palette)) return;

	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	if (blitter->UsePaletteAnimation() == Blitter::PaletteAnimation::Blitter) {
		blitter->PaletteAnimate(this->local_palette);
	}
}

/**
 * Helper to map some SDL functions to behave like a std::range.
 * The kinds of functions this can be used on are those for which the last parameter is a reference to a count,
 * that return a pointer to an array of elements that needs to be freed using SDL_free once not needed anymore.
 */
template <typename T>
class SDLRange {
	T *data = nullptr; ///< The base pointer of the array.
	int count = 0; ///< The number of elements.
public:
	/**
	 * Create the range.
	 * @param func The function that returns the pointer.
	 * @param args Extra arguments to pass to the function.
	 */
	template <typename Func, typename ... Args>
	SDLRange(Func func, Args... args) { this->data = func(args..., &this->count); }
	/** Free the data. */
	~SDLRange() { SDL_free(this->data); }

	SDLRange(SDLRange &) = delete; ///< Do not copy.
	SDLRange& operator= (const SDLRange&) = delete; ///< Do not assign

	/**
	 * Iterator to the begin of the data.
	 * @return The begin.
	 */
	constexpr T* begin() const { return this->data; }

	/**
	 * Iterator to the end of the data.
	 * @return The end.
	 */
	constexpr T* end() const { return this->data + count; }

	/**
	 * The number of elements in this range.
	 * @return The size of the range.
	 */
	constexpr size_t size() const { return this->count; }
};

/** Set of common resolutions that can be used as default when none is provided by SDL. */
static const Dimension _default_resolutions[] = {
	{  640,  480 },
	{  800,  600 },
	{ 1024,  768 },
	{ 1152,  864 },
	{ 1280,  800 },
	{ 1280,  960 },
	{ 1280, 1024 },
	{ 1400, 1050 },
	{ 1600, 1200 },
	{ 1680, 1050 },
	{ 1920, 1200 }
};

/** Find and store all possible resolutions into \c _resolutions. */
static void FindResolutions()
{
	_resolutions.clear();

	for (SDL_DisplayID display : SDLRange<SDL_DisplayID>(SDL_GetDisplays)) {
		for (SDL_DisplayMode *mode : SDLRange<SDL_DisplayMode*>(SDL_GetFullscreenDisplayModes, display)) {
			if (mode->w < 640 || mode->h < 480) continue;
			if (std::ranges::find(_resolutions, Dimension(mode->w, mode->h)) != _resolutions.end()) continue;
			_resolutions.emplace_back(mode->w, mode->h);
		}
	}

	/* We have found no resolutions, show the default list */
	if (_resolutions.empty()) {
		_resolutions.assign(std::begin(_default_resolutions), std::end(_default_resolutions));
	}

	SortResolutions();
}

/**
 * Get the best resolution given the requested width and height.
 * @param[inout] w The requested width, updated with the best fit.
 * @param[inout] h The requested height, updated with the best fit.
 */
static void GetAvailableVideoMode(uint *w, uint *h)
{
	/* All modes available? */
	if (!_fullscreen || _resolutions.empty()) return;

	/* Is the wanted mode among the available modes? */
	if (std::ranges::find(_resolutions, Dimension(*w, *h)) != _resolutions.end()) return;

	/* Use the closest possible resolution */
	uint best = 0;
	uint delta = Delta(_resolutions[0].width, *w) * Delta(_resolutions[0].height, *h);
	for (uint i = 1; i != _resolutions.size(); ++i) {
		uint newdelta = Delta(_resolutions[i].width, *w) * Delta(_resolutions[i].height, *h);
		if (newdelta < delta) {
			best = i;
			delta = newdelta;
		}
	}
	*w = _resolutions[best].width;
	*h = _resolutions[best].height;
}

/**
 * Find the display we want to start OpenTTD on.
 * @param startup_display The user preferred display, MAX_UINT32 when not given.
 * @return The best display to start OpenTTD on.
 */
static uint FindStartupDisplay(uint startup_display)
{
	SDLRange<SDL_DisplayID> displays{SDL_GetDisplays};

	/* If the user indicated a valid monitor, use that. */
	if (IsInsideBS(startup_display, 0, displays.size())) return startup_display;

	/* Mouse position decides which display to use. */
	float mx, my;
	SDL_GetGlobalMouseState(&mx, &my);
	for (SDL_DisplayID display : displays) {
		SDL_Rect r;
		if (SDL_GetDisplayBounds(display, &r) == 0 && IsInsideBS(mx, r.x, r.w) && IsInsideBS(my, r.y, r.h)) {
			Debug(Facility::Driver, Severity::Error, "SDL3: Mouse is at ({}, {}), use display {} ({}, {}, {}, {})", mx, my, display, r.x, r.y, r.w, r.h);
			return display;
		}
	}

	return 0;
}

/**
 * Indicate to the driver the client-size might have changed.
 * @param w The new width of the window.
 * @param h The new height of the window.
 * @param force Whether to force full reallocation, instead of not reallocating when size did not change.
 */
void VideoDriver_SDL_Base::ClientSizeChanged(int w, int h, bool force)
{
	/* Allocate backing store of the new size. */
	if (this->AllocateBackingStore(w, h, force)) {
		CopyPalette(this->local_palette, true);

		BlitterFactory::GetCurrentBlitter()->PostResize();

		GameSizeChanged();
	}
}

bool VideoDriver_SDL_Base::CreateMainWindow(uint w, uint h, uint flags)
{
	if (this->sdl_window != nullptr) return true;

	flags |= SDL_WINDOW_RESIZABLE;

	if (_fullscreen) {
		flags |= SDL_WINDOW_FULLSCREEN;
	}

	std::string caption = VideoDriver::GetCaption();
	this->sdl_window = SDL_CreateWindow(caption.c_str(), w, h, flags);

	if (this->sdl_window == nullptr) {
		Debug(Facility::Driver, Severity::Critical, "SDL3: Couldn't allocate a window to draw on: {}", SDL_GetError());
		return false;
	}

	std::string icon_path = FioFindFullPath(Subdirectory::Baseset, "openttd.32.bmp");
	if (!icon_path.empty()) {
		/* Give the application an icon */
		SDL_Surface *icon = SDL_LoadBMP(icon_path.c_str());
		if (icon != nullptr) {
			/* Get the colourkey, which will be magenta */
			uint32_t rgbmap = SDL_MapSurfaceRGB(icon, 255, 0, 255);
			if (!SDL_SetSurfaceColorKey(icon, true, rgbmap)) {
				Debug(Facility::Driver, Severity::Error, "SDL3: SDL_SetSurfaceColorKey failed: {}", SDL_GetError());
			}

			SDL_SetWindowIcon(this->sdl_window, icon);
			SDL_DestroySurface(icon);
		}
	}

	return true;
}

/**
 * Create/update the surfaces to draw OpenTTD on.
 * @param w The new width.
 * @param h The new height.
 * @param resize Whether this is a resize, or we are creating the window from scratch
 * @return \c true iff the surfaces could be created.
 */
bool VideoDriver_SDL_Base::CreateMainSurface(uint w, uint h, bool resize)
{
	GetAvailableVideoMode(&w, &h);
	Debug(Facility::Driver, Severity::Error, "SDL3: using mode {}x{}", w, h);

	if (!this->CreateMainWindow(w, h)) return false;
	if (resize) SDL_SetWindowSize(this->sdl_window, w, h);
	this->ClientSizeChanged(w, h, true);

	/* When in full screen, we will always have the mouse cursor
	 * within the window, even though SDL does not give us the
	 * appropriate event to know this. */
	if (_fullscreen) _cursor.in_window = true;

	return true;
}

void VideoDriver_SDL_Base::ClaimMousePointer()
{
	/* Emscripten never claims the pointer, so we do not need to change the cursor visibility. */
#ifndef __EMSCRIPTEN__
	SDL_HideCursor();
#endif
}

/**
 * This is called to indicate that an edit box has gained focus, text input mode should be enabled.
 */
void VideoDriver_SDL_Base::EditBoxGainedFocus()
{
	if (!this->edit_box_focused) {
		SDL_StartTextInput(this->sdl_window);
		this->edit_box_focused = true;
	}
}

/**
 * This is called to indicate that an edit box has lost focus, text input mode should be disabled.
 */
void VideoDriver_SDL_Base::EditBoxLostFocus()
{
	if (this->edit_box_focused) {
		SDL_StopTextInput(this->sdl_window);
		this->edit_box_focused = false;
	}
}

std::vector<int> VideoDriver_SDL_Base::GetListOfMonitorRefreshRates()
{
	std::vector<int> rates = {};
	for (SDL_DisplayID display : SDLRange<SDL_DisplayID>(SDL_GetDisplays)) {
		for (SDL_DisplayMode *mode : SDLRange<SDL_DisplayMode*>(SDL_GetFullscreenDisplayModes, display)) {
			if (mode->refresh_rate != 0) rates.push_back(mode->refresh_rate);
		}
	}
	return rates;
}


/** Mapping from keycodes in the SDL world to OpenTTD's world. */
struct SDLVkMapping {
	const SDL_Keycode vk_from; ///< The first of the SDL keycodes of this mapping.
	const WindowKeyCodes map_to; ///< The first of the OpenTTD keycodes of this mapping.
	const uint8_t count; ///< The number of keycodes that are to be mapped.
	const bool unprintable; ///< Whether this keycode is unprintable.

	/**
	 * Create a mapping for several consecutive keycodes.
	 * @param vk_first The first SDL keycode.
	 * @param vk_last The last SDL keycode (inclusive).
	 * @param map_first The first OpenTTD keycode.
	 * @param map_last The last OpenTTD keycode (inclusive).
	 * @param unprintable Whether this keycode is unprintable.
	 */
	constexpr SDLVkMapping(SDL_Keycode vk_first, SDL_Keycode vk_last, WindowKeyCodes map_first, [[maybe_unused]] WindowKeyCodes map_last, bool unprintable)
		: vk_from(vk_first), map_to(map_first), count(vk_last - vk_first + 1), unprintable(unprintable)
	{
		assert(vk_first < vk_last);
		assert(map_first < map_last);
		assert(this->count == static_cast<uint>(map_last - map_first + 1));
	}

	/**
	 * Create a mapping for a single keycode.
	 * @param vk_from The SDL keycode.
	 * @param map_to The OpenTTD keycode.
	 * @param unprintable Whether this keycode is unprintable.
	 */
	constexpr SDLVkMapping(SDL_Keycode vk_from, WindowKeyCodes map_to, bool unprintable)
		: vk_from(vk_from), map_to(map_to), count(1), unprintable(unprintable) {}
};

/** Mapping of SDL keycodes to WKC. */
static constexpr SDLVkMapping _vk_mapping[] = {
	/* All unprintable characters */
	{ SDLK_PAGEUP, WKC_PAGEUP, true },
	{ SDLK_PAGEDOWN, WKC_PAGEDOWN, true },
	{ SDLK_UP, WKC_UP, true },
	{ SDLK_DOWN, WKC_DOWN, true },
	{ SDLK_LEFT, WKC_LEFT, true },
	{ SDLK_RIGHT, WKC_RIGHT, true },

	{ SDLK_HOME, WKC_HOME, true },
	{ SDLK_END, WKC_END, true },

	{ SDLK_INSERT, WKC_INSERT, true },
	{ SDLK_DELETE, WKC_DELETE, true },

	{ SDLK_ESCAPE, WKC_ESC, true },
	{ SDLK_PAUSE, WKC_PAUSE, true },
	{ SDLK_BACKSPACE, WKC_BACKSPACE, true },

	{ SDLK_F1, SDLK_F12, WKC_F1, WKC_F12, true },

	/* Map letters & digits */
	{ SDLK_A, SDLK_Z, WindowKeyCodes{'A'}, WindowKeyCodes{'Z'}, false },
	{ SDLK_0, SDLK_9, WindowKeyCodes{'0'}, WindowKeyCodes{'9'}, false },

	{ SDLK_SPACE, WKC_SPACE, false },
	{ SDLK_RETURN, WKC_RETURN, false },
	{ SDLK_TAB, WKC_TAB, false },

	/* Numeric part. */
	{ SDLK_KP_1, SDLK_KP_9, WindowKeyCodes{'1'}, WindowKeyCodes{'9'}, false },
	{ SDLK_KP_0, WindowKeyCodes{'0'}, false },
	{ SDLK_KP_DIVIDE, WKC_NUM_DIV, false },
	{ SDLK_KP_MULTIPLY, WKC_NUM_MUL, false },
	{ SDLK_KP_MINUS, WKC_NUM_MINUS, false },
	{ SDLK_KP_PLUS, WKC_NUM_PLUS, false },
	{ SDLK_KP_ENTER, WKC_NUM_ENTER, false },
	{ SDLK_KP_PERIOD, WKC_NUM_DECIMAL, false },

	/* Other non-letter keys */
	{ SDLK_SLASH, WKC_SLASH, false },
	{ SDLK_SEMICOLON, WKC_SEMICOLON, false },
	{ SDLK_EQUALS, WKC_EQUALS, false },
	{ SDLK_LEFTBRACKET, WKC_L_BRACKET, false },
	{ SDLK_BACKSLASH, WKC_BACKSLASH, false },
	{ SDLK_RIGHTBRACKET, WKC_R_BRACKET, false },

	{ SDLK_APOSTROPHE, WKC_SINGLEQUOTE, false },
	{ SDLK_COMMA, WKC_COMMA, false },
	{ SDLK_MINUS, WKC_MINUS, false },
	{ SDLK_PERIOD, WKC_PERIOD, false },
};

/**
 * Convert the SDL key into our WindowKeyCode and the printable character (if any).
 * @param key_event The keyboard event.
 * @param[out] character The pressed character (or \c '\0' when no character was pressed).
 * @return The pressed key.
 */
static uint ConvertSdlKeyIntoMy(SDL_KeyboardEvent *key_event, char32_t *character)
{
	uint key = 0;
	bool unprintable = false;

	for (const auto &map : _vk_mapping) {
		if (IsInsideBS(key_event->key, map.vk_from, map.count)) {
			key = key_event->key - map.vk_from + map.map_to;
			unprintable = map.unprintable;
			break;
		}
	}

	/* check scancode for BACKQUOTE key, because we want the key left of "1", not anything else (on non-US keyboards) */
	if (key_event->scancode == SDL_SCANCODE_GRAVE) key = WKC_BACKQUOTE;

	/* META are the command keys on mac */
	if (key_event->mod & SDL_KMOD_GUI) key |= WKC_META;
	if (key_event->mod & SDL_KMOD_SHIFT) key |= WKC_SHIFT;
	if (key_event->mod & SDL_KMOD_CTRL) key |= WKC_CTRL;
	if (key_event->mod & SDL_KMOD_ALT) key |= WKC_ALT;

	/* The mod keys have no character. Prevent '?' */
	if (key_event->mod & SDL_KMOD_GUI ||
		key_event->mod & SDL_KMOD_CTRL ||
		key_event->mod & SDL_KMOD_ALT ||
		unprintable) {
		*character = '\0';
	} else {
		*character = key_event->key;
	}

	return key;
}

/**
 * Convert a SDL_Keycode into our own key codes.
 * @param kc The SDL key code.
 * @return OpenTTD's internal key code.
 */
static uint ConvertSdlKeycodeIntoMy(SDL_Keycode kc)
{
	uint key = 0;

	for (const auto &map : _vk_mapping) {
		if (IsInsideBS(kc, map.vk_from, map.count)) {
			key = kc - map.vk_from + map.map_to;
			break;
		}
	}

	/* check scancode for BACKQUOTE key, because we want the key left
	 * of "1", not anything else (on non-US keyboards) */
	SDL_Scancode sc = SDL_GetScancodeFromKey(kc, nullptr);
	if (sc == SDL_SCANCODE_GRAVE) key = WKC_BACKQUOTE;

	return key;
}

bool VideoDriver_SDL_Base::PollEvent()
{
	SDL_Event ev;

	if (!SDL_PollEvent(&ev)) return false;

	switch (ev.type) {
		case SDL_EVENT_MOUSE_MOTION: {
			int32_t x = ev.motion.x;
			int32_t y = ev.motion.y;

			if (_cursor.fix_at) {
				/* Get all queued mouse events now in case we have to warp the cursor. In the
				 * end, we only care about the current mouse position and not bygone events. */
				while (SDL_PeepEvents(&ev, 1, SDL_GETEVENT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION)) {
					x = ev.motion.x;
					y = ev.motion.y;
				}
			}

			if (_cursor.UpdateCursorPosition(x, y)) {
				SDL_WarpMouseInWindow(this->sdl_window, _cursor.pos.x, _cursor.pos.y);
			}
			HandleMouseEvents();
			break;
		}

		case SDL_EVENT_MOUSE_WHEEL: {
			if (ev.wheel.y > 0) {
				_cursor.wheel--;
			} else if (ev.wheel.y < 0) {
				_cursor.wheel++;
			}

			/* Handle 2D scrolling. */
			const float SCROLL_BUILTIN_MULTIPLIER = 14.0f;
			_cursor.v_wheel -= ev.wheel.y * SCROLL_BUILTIN_MULTIPLIER * _settings_client.gui.scrollwheel_multiplier;
			_cursor.h_wheel += ev.wheel.x * SCROLL_BUILTIN_MULTIPLIER * _settings_client.gui.scrollwheel_multiplier;
			_cursor.wheel_moved = true;
			break;
		}

		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			if (_rightclick_emulate && SDL_GetModState() & SDL_KMOD_CTRL) {
				ev.button.button = SDL_BUTTON_RIGHT;
			}

			switch (ev.button.button) {
				case SDL_BUTTON_LEFT:
					_input_pressed.Set(ControlInput::Left);
					break;

				case SDL_BUTTON_RIGHT:
					_input_pressed.Set(ControlInput::Right);
					_input_clicked.Set(ControlInput::Right);
					break;

				case SDL_BUTTON_MIDDLE:
					_input_pressed.Set(ControlInput::Middle);
					_input_clicked.Set(ControlInput::Middle);
					break;

				case SDL_BUTTON_X1:
					_input_pressed.Set(ControlInput::X1);
					_input_clicked.Set(ControlInput::X1);
					break;

				case SDL_BUTTON_X2:
					_input_pressed.Set(ControlInput::X2);
					_input_clicked.Set(ControlInput::X2);
					break;

				default: break;
			}
			HandleMouseEvents();
			break;

		case SDL_EVENT_MOUSE_BUTTON_UP:
			if (_rightclick_emulate) {
				_input_pressed.Reset({ControlInput::Left, ControlInput::Right});
				_input_clicked.Reset(ControlInput::Left);
			} else if (ev.button.button == SDL_BUTTON_LEFT) {
				_input_pressed.Reset(ControlInput::Left);
				_input_clicked.Reset(ControlInput::Left);
			} else if (ev.button.button == SDL_BUTTON_RIGHT) {
				_input_pressed.Reset(ControlInput::Right);
			} else if (ev.button.button == SDL_BUTTON_MIDDLE) {
				_input_pressed.Reset(ControlInput::Middle);
			} else if (ev.button.button == SDL_BUTTON_X1) {
				_input_pressed.Reset(ControlInput::X1);
			} else if (ev.button.button == SDL_BUTTON_X2) {
				_input_pressed.Reset(ControlInput::X2);
			}
			HandleMouseEvents();
			break;

		case SDL_EVENT_QUIT:
			HandleExitGameRequest();
			break;

		case SDL_EVENT_KEY_DOWN: // Toggle full-screen on ALT + ENTER/F
			if ((ev.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI)) &&
					(ev.key.key == SDLK_RETURN || ev.key.key == SDLK_F)) {
				if (ev.key.repeat == 0) ToggleFullScreen(!_fullscreen);
			} else {
				char32_t character;

				uint keycode = ConvertSdlKeyIntoMy(&ev.key, &character);
				/* Only handle non-text keys here. Text is handled in
				 * SDL_EVENT_TEXT_INPUT below. */
				if (!this->edit_box_focused ||
					keycode == WKC_DELETE ||
					keycode == WKC_NUM_ENTER ||
					keycode == WKC_LEFT ||
					keycode == WKC_RIGHT ||
					keycode == WKC_UP ||
					keycode == WKC_DOWN ||
					keycode == WKC_HOME ||
					keycode == WKC_END ||
					keycode & WKC_META ||
					keycode & WKC_CTRL ||
					keycode & WKC_ALT ||
					(keycode >= WKC_F1 && keycode <= WKC_F12) ||
					!IsValidChar(character, CS_ALPHANUMERAL)) {
					HandleKeypress(keycode, character);
				}
			}
			break;

		case SDL_EVENT_TEXT_INPUT: {
			if (!this->edit_box_focused) break;
			SDL_Keycode kc = SDL_GetKeyFromName(ev.text.text);
			uint keycode = ConvertSdlKeycodeIntoMy(kc);

			if (keycode == WKC_BACKQUOTE && FocusedWindowIsConsole()) {
				auto [len, c] = DecodeUtf8(ev.text.text);
				if (len > 0) HandleKeypress(keycode, c);
			} else {
				HandleTextInput(ev.text.text);
			}
			break;
		}

		case SDL_EVENT_WINDOW_EXPOSED:
			/* Force a redraw of the entire screen. */
			this->MakeDirty(0, 0, _screen.width, _screen.height);
			break;

		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
			int w = std::max(ev.window.data1, 64);
			int h = std::max(ev.window.data2, 64);
			CreateMainSurface(w, h, w != ev.window.data1 || h != ev.window.data2);
			break;
		}

		case SDL_EVENT_WINDOW_MOUSE_ENTER:
			/* mouse entered the window, enable cursor */
			_cursor.in_window = true;
			/* Ensure pointer lock will not occur. */
			SDL_SetWindowRelativeMouseMode(this->sdl_window, false);
			break;

		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
			/* mouse left the window, undraw cursor */
			UndrawMouseCursor();
			_cursor.in_window = false;
			break;
	}

	return true;
}

/**
 * Initialize the SDL backend if needed.
 * @return An optional with the error message upon failure.
 */
static std::optional<std::string_view> InitializeSDL()
{
	/* Check if the video-driver is already initialized. */
	if (SDL_WasInit(SDL_INIT_VIDEO)) return std::nullopt;

#ifdef SDL_HINT_APP_NAME
	SDL_SetHint(SDL_HINT_APP_NAME, "OpenTTD");
#endif

	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return SDL_GetError();
	return std::nullopt;
}

/**
 * Initialize the driver.
 * @return An optional with the error message upon failure.
 */
std::optional<std::string_view> VideoDriver_SDL_Base::Initialize()
{
	this->UpdateAutoResolution();

	auto error = InitializeSDL();
	if (error) return error;

	FindResolutions();
	Debug(Facility::Driver, Severity::Warning, "Resolution for display: {}x{}", _cur_resolution.width, _cur_resolution.height);

	return std::nullopt;
}

std::optional<std::string_view> VideoDriver_SDL_Base::Start(const StringList &param)
{
	if (BlitterFactory::GetCurrentBlitter()->GetScreenDepth() == 0) return "Only real blitters supported";

	auto error = this->Initialize();
	if (error) return error;

#ifdef SDL_HINT_MOUSE_AUTO_CAPTURE
	if (GetDriverParamBool(param, "no_mouse_capture")) {
		/* By default SDL captures the mouse, while a button is pressed.
		 * This is annoying during debugging, when OpenTTD is suspended while the button was pressed.
		 */
		if (!SDL_SetHint(SDL_HINT_MOUSE_AUTO_CAPTURE, "0")) return SDL_GetError();
	}
#endif

	this->startup_display = FindStartupDisplay(GetDriverParamInt(param, "display", -1));

	if (!CreateMainSurface(_cur_resolution.width, _cur_resolution.height, false)) {
		return SDL_GetError();
	}

	const char *dname = SDL_GetCurrentVideoDriver();
	Debug(Facility::Driver, Severity::Error, "SDL3: using driver '{}'", dname);

	this->driver_info = this->GetName();
	this->driver_info += " (";
	this->driver_info += dname;
	this->driver_info += ")";

	MarkWholeScreenDirty();

	SDL_StopTextInput(this->sdl_window);
	this->edit_box_focused = false;

#ifdef __EMSCRIPTEN__
	this->is_game_threaded = false;
#else
	this->is_game_threaded = !GetDriverParamBool(param, "no_threads") && !GetDriverParamBool(param, "no_thread");
#endif

	return std::nullopt;
}

void VideoDriver_SDL_Base::Stop()
{
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	if (!SDL_WasInit(SDL_INIT_AUDIO)) {
		SDL_Quit(); // If there's nothing left, quit SDL
	}
}

void VideoDriver_SDL_Base::InputLoop()
{
	uint32_t mod = SDL_GetModState();
	const bool *key_states = SDL_GetKeyboardState(nullptr);

	bool old_ctrl_pressed = IsCtrlPressed();

	_input_pressed.Set(ControlInput::Ctrl, (mod & SDL_KMOD_CTRL) != 0);
	_input_pressed.Set(ControlInput::Shift, (mod & SDL_KMOD_SHIFT) != 0);

	/* Speedup when pressing tab, except when using ALT+TAB
	 * to switch to another application. */
	this->fast_forward_key_pressed = key_states[SDL_SCANCODE_TAB] && (mod & SDL_KMOD_ALT) == 0;

	/* Determine which directional keys are down. */
	_dirkeys.Set(DirectionKey::Left, key_states[SDL_SCANCODE_LEFT]);
	_dirkeys.Set(DirectionKey::Up, key_states[SDL_SCANCODE_UP]);
	_dirkeys.Set(DirectionKey::Right, key_states[SDL_SCANCODE_RIGHT]);
	_dirkeys.Set(DirectionKey::Down, key_states[SDL_SCANCODE_DOWN]);

	if (old_ctrl_pressed != IsCtrlPressed()) HandleCtrlChanged();
}

/** Run a single tick of the game/main loop. */
void VideoDriver_SDL_Base::LoopOnce()
{
	if (_exit_game) {
#ifdef __EMSCRIPTEN__
		/* Emscripten is event-driven, and as such the main loop is inside
		 * the browser. So if _exit_game goes true, the main loop ends (the
		 * cancel call), but we still have to call the cleanup that is
		 * normally done at the end of the main loop for non-Emscripten.
		 * After that, Emscripten just halts, and the HTML shows a nice
		 * "bye, see you next time" message. */
		extern void PostMainLoop();
		PostMainLoop();

		emscripten_cancel_main_loop();
		emscripten_exit_pointerlock();
		/* In effect, the game ends here. As emscripten_set_main_loop() caused
		 * the stack to be unwound, the code after MainLoop() in
		 * openttd_main() is never executed. */
		if (_game_mode == GameMode::Bootstrap) {
			EM_ASM(if (window["openttd_bootstrap_reload"]) openttd_bootstrap_reload());
		} else {
			EM_ASM(if (window["openttd_exit"]) openttd_exit());
		}
#endif
		return;
	}

	this->Tick();

/* Emscripten is running an event-based mainloop; there is already some
 * downtime between each iteration, so no need to sleep. */
#ifndef __EMSCRIPTEN__
	this->SleepTillNextTick();
#endif
}

void VideoDriver_SDL_Base::MainLoop()
{
#ifdef __EMSCRIPTEN__
	/* Run the main loop event-driven, based on RequestAnimationFrame. */
	emscripten_set_main_loop_arg(&this->EmscriptenLoop, this, 0, 1);
#else
	this->StartGameThread();

	while (!_exit_game) {
		LoopOnce();
	}

	this->StopGameThread();
#endif
}

bool VideoDriver_SDL_Base::ChangeResolution(int w, int h)
{
	return CreateMainSurface(w, h, true);
}

bool VideoDriver_SDL_Base::ToggleFullscreen(bool fullscreen)
{
	/* Remember current window size */
	int w, h;
	SDL_GetWindowSize(this->sdl_window, &w, &h);

	if (fullscreen) {
		/* Find fullscreen window size */
		const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(this->sdl_window));
		if (dm == nullptr) {
			Debug(Facility::Driver, Severity::Critical, "SDL_GetCurrentDisplayMode() failed: {}", SDL_GetError());
		} else {
			SDL_SetWindowSize(this->sdl_window, dm->w, dm->h);
		}
	}

	Debug(Facility::Driver, Severity::Error, "SDL3: Setting {}", fullscreen ? "fullscreen" : "windowed");
	bool success = SDL_SetWindowFullscreen(this->sdl_window, fullscreen);
	if (success) {
		/* Switching resolution succeeded, set fullscreen value of window. */
		_fullscreen = fullscreen;
		if (!fullscreen) SDL_SetWindowSize(this->sdl_window, w, h);
	} else {
		Debug(Facility::Driver, Severity::Critical, "SDL_SetWindowFullscreen() failed: {}", SDL_GetError());
	}

	InvalidateWindowClassesData(WindowClass::GameOptions, 3);
	return success;
}

bool VideoDriver_SDL_Base::AfterBlitterChange()
{
	assert(BlitterFactory::GetCurrentBlitter()->GetScreenDepth() != 0);
	int w, h;
	SDL_GetWindowSize(this->sdl_window, &w, &h);
	return CreateMainSurface(w, h, false);
}

Dimension VideoDriver_SDL_Base::GetScreenSize() const
{
	const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(this->sdl_window));
	if (mode == nullptr) return VideoDriver::GetScreenSize();

	return { static_cast<uint>(mode->w), static_cast<uint>(mode->h) };
}

bool VideoDriver_SDL_Base::LockVideoBuffer()
{
	if (this->buffer_locked) return false;
	this->buffer_locked = true;

	_screen.dst_ptr = this->GetVideoPointer();
	assert(_screen.dst_ptr != nullptr);

	return true;
}

void VideoDriver_SDL_Base::UnlockVideoBuffer()
{
	if (_screen.dst_ptr != nullptr) {
		/* Hand video buffer back to the drawing backend. */
		this->ReleaseVideoPointer();
		_screen.dst_ptr = nullptr;
	}

	this->buffer_locked = false;
}

void VideoDriver_SDL_Base::SetScreensaverInhibited(bool inhibited)
{
	if (inhibited) {
		SDL_DisableScreenSaver();
	} else {
		SDL_EnableScreenSaver();
	}
}
