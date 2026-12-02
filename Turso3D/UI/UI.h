// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <imgui.h>

class Texture;
struct SDL_Window;
union SDL_Event;

/// %UI subsystem using Dear ImGui.
namespace UI
{
    /// Initialize UI. Called by Gfx::Init() after the application window has been opened.
    bool Init(SDL_Window* window);
    /// Free UI resources including textures. Called by Gfx::Uninit() before destroying the GPU context.
    void Uninit();

    /// Forward an SDL event to the UI. Called by Input::Update().
    void ProcessEvent(const SDL_Event& event);
    /// Begin a new UI frame. Called by Input::Update() after processing events. If the previous frame was not rendered, it is ended without rendering.
    void NewFrame();
    /// End the UI frame and render it to the current framebuffer, covering the whole window.
    void Render();

    bool IsInitialized();
    /// Return whether the UI wants mouse input, ie. the mouse is over a UI window or a widget is being interacted with.
    bool WantCaptureMouse();
    /// Return whether the UI wants keyboard input, ie. a widget has keyboard focus.
    bool WantCaptureKeyboard();
}

inline ImTextureID ToTextureID(Texture* texture) { return (ImTextureID)(size_t)texture; }