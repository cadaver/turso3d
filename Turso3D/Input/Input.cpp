// For conditions of distribution and use, see copyright notice in License.txt

#include "Input.h"
#include "../UI/UI.h"

#include <SDL3/SDL.h>
#include <map>

#include <tracy/Tracy.hpp>

namespace Input
{

static IntVector2 mouseMove;
static IntVector2 mouseWheel;
static std::string textInput;
static std::map<uint32_t, ButtonState> keyStates;
static std::map<uint32_t, ButtonState> mouseButtonStates;
static bool focus = false;
static bool mouseRelative = false;
static bool shouldExit = false;
static SDL_Window* window = nullptr;

void Init(SDL_Window* window_)
{
    window = window_;
    mouseMove = IntVector2::ZERO;
    mouseWheel = IntVector2::ZERO;
}

void Update()
{
    ZoneScoped;

    if (!window)
        return;

    for (auto it = keyStates.begin(); it != keyStates.end(); ++it)
    {
        if (it->second == STATE_RELEASED)
            it->second = STATE_UP;
        else if (it->second == STATE_PRESSED)
            it->second = STATE_DOWN;
    }
    for (auto it = mouseButtonStates.begin(); it != mouseButtonStates.end(); ++it)
    {
        if (it->second == STATE_RELEASED)
            it->second = STATE_UP;
        else if (it->second == STATE_PRESSED)
            it->second = STATE_DOWN;
    }

    mouseMove = IntVector2::ZERO;
    mouseWheel = IntVector2::ZERO;
    textInput.clear();
    shouldExit = false;

    uint32_t focusFlags = SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS;

    if (focusFlags && !focus)
    {
        focus = true;
        if (mouseRelative)
            SDL_SetWindowRelativeMouseMode(window, true);
    }

    if (!focusFlags && focus)
    {
        focus = false;
        keyStates.clear();
        mouseButtonStates.clear();
        SDL_SetWindowRelativeMouseMode(window, false);
    }

    SDL_PumpEvents();
    SDL_Event event;

    while (SDL_PollEvent(&event))
    {
        UI::ProcessEvent(event);

        switch (event.type)
        {
        case SDL_EVENT_QUIT:
            shouldExit = true;
            break;

        case SDL_EVENT_KEY_DOWN:
            if (event.key.repeat == 0)
                keyStates[event.key.key] = STATE_PRESSED;
            break;

        case SDL_EVENT_KEY_UP:
            keyStates[event.key.key] = STATE_RELEASED;
            break;

        case SDL_EVENT_TEXT_INPUT:
            textInput += std::string(&event.text.text[0]);
            break;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouseButtonStates[event.button.button] = STATE_PRESSED;
            break;

        case SDL_EVENT_MOUSE_BUTTON_UP:
            mouseButtonStates[event.button.button] = STATE_RELEASED;
            break;

        case SDL_EVENT_MOUSE_MOTION:
            if (focus)
            {
                mouseMove.x += (int)event.motion.xrel;
                mouseMove.y += (int)event.motion.yrel;
            }
            break;

        case SDL_EVENT_MOUSE_WHEEL:
            if (focus)
            {
                mouseWheel.x += (int)event.wheel.x;
                mouseWheel.y += (int)event.wheel.y;
            }
            break;
        }
    }

    // Begin UI frame now that input is current, so that UI widgets can be called after Input::Update()
    UI::NewFrame();
}

void SetMouseRelative(bool enable)
{
    mouseRelative = enable;
    if (focus)
        SDL_SetWindowRelativeMouseMode(window, enable);
}

ButtonState KeyState(uint32_t keyCode)
{
    auto it = keyStates.find(keyCode);
    return it != keyStates.end() ? it->second : STATE_UP;
}

ButtonState MouseButtonState(uint32_t num)
{
    auto it = mouseButtonStates.find(num);
    return it != mouseButtonStates.end() ? it->second : STATE_UP;
}

bool KeyPressed(uint32_t keyCode)
{
    return KeyState(keyCode) == STATE_PRESSED;
}

bool KeyReleased(uint32_t keyCode)
{
    return KeyState(keyCode) == STATE_RELEASED;
}

bool KeyDown(uint32_t keyCode)
{
    // Down or pressed this frame
    return KeyState(keyCode) >= STATE_DOWN;
}

const std::string& TextInput()
{
    return textInput;
}
bool MouseButtonPressed(uint32_t button)
{
    return MouseButtonState(button) == STATE_PRESSED;
}

bool MouseButtonReleased(uint32_t button)
{
    return MouseButtonState(button) == STATE_RELEASED;
}

bool MouseButtonDown(uint32_t button)
{
    // Down or pressed this frame
    return MouseButtonState(button) >= STATE_DOWN;
}

const IntVector2& MouseMove()
{
    return mouseMove;
}

const IntVector2& MouseWheel()
{
    return mouseWheel;
}

bool IsMouseRelative()
{
    return mouseRelative;
}

bool HasFocus()
{
    return focus;
}

bool ShouldExit()
{
    return shouldExit;
}

}