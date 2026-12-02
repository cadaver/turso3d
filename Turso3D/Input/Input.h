// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/IntVector2.h"

struct SDL_Window;

/// Key or mouse button state. Pressed and released last for one frame, then become down and up.
enum ButtonState
{
    STATE_UP = 0,
    STATE_RELEASED,
    STATE_DOWN,
    STATE_PRESSED
};

/// %Input subsystem.
namespace Input
{

/// Initialize input. Called by Gfx::Init() after the application window has been opened.
void Init(SDL_Window* window);
/// Pump input events from the OS and update key and mouse states. Also begins a new UI frame. Call once per frame before reading input.
void Update();
/// Set mouse hiding, which enables unrestricted delta motion.
void SetMouseRelative(bool enable);

/// Return key state by SDL keycode.
ButtonState KeyState(uint32_t keyCode);
/// Return mouse button state by SDL button number, for example SDL_BUTTON_LEFT.
ButtonState MouseButtonState(uint32_t num);
/// Return whether a key went down on this frame.
bool KeyPressed(uint32_t keyCode);
/// Return whether a key went up on this frame.
bool KeyReleased(uint32_t keyCode);
/// Return whether a key is held down.
bool KeyDown(uint32_t keyCode);
/// Return text input received on this frame, in UTF-8.
const std::string& TextInput();
/// Return whether a mouse button went down on this frame.
bool MouseButtonPressed(uint32_t button);
/// Return whether a mouse button went up on this frame.
bool MouseButtonReleased(uint32_t button);
/// Return whether a mouse button is held down.
bool MouseButtonDown(uint32_t button);
/// Return accumulated mouse motion in pixels on this frame.
const IntVector2& MouseMove();
/// Return accumulated mouse wheel motion on this frame.
const IntVector2& MouseWheel();

bool IsMouseRelative();
/// Return whether the application window has input focus.
bool HasFocus();
/// Return whether the window close was requested on this frame.
bool ShouldExit();

}
