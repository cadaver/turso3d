// For conditions of distribution and use, see copyright notice in License.txt

#include "UI.h"
#include "../Base/Timer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Gfx/VertexBuffer.h"
#include "../Input/Input.h"
#include "../IO/File.h"
#include "../IO/Log.h"
#include "../Resource/Cache.h"
#include "../Resource/Image.h"

#include <SDL3/SDL.h>
#include <cfloat>
#include <cstring>

#include <tracy/Tracy.hpp>

namespace UI
{

static SDL_Window* window = nullptr;
static bool frameStarted = false;
static HiresTimer frameTimer;
static AutoPtr<VertexBuffer> vertexBuffer;
static AutoPtr<IndexBuffer> indexBuffer;
static RefPtr<ShaderProgram> shaderProgram;
static bool shaderLoadAttempted = false;
static std::vector<ImDrawVert> vertices;
static std::vector<uint32_t> indices;
static std::vector<uint8_t> textureUpdateBuffer;
static SDL_Cursor* mouseCursors[ImGuiMouseCursor_COUNT];
static ImGuiMouseCursor lastMouseCursor = ImGuiMouseCursor_COUNT;
static char* clipboardText = nullptr;

static ImGuiKey KeyToImGuiKey(SDL_Keycode key, SDL_Scancode scancode)
{
    // Keypad keys by scancode, so that they're distinct regardless of numlock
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

    if (key >= SDLK_A && key <= SDLK_Z)
        return (ImGuiKey)(ImGuiKey_A + (key - SDLK_A));
    if (key >= SDLK_0 && key <= SDLK_9)
        return (ImGuiKey)(ImGuiKey_0 + (key - SDLK_0));
    if (key >= SDLK_F1 && key <= SDLK_F12)
        return (ImGuiKey)(ImGuiKey_F1 + (key - SDLK_F1));
    if (key >= SDLK_F13 && key <= SDLK_F24)
        return (ImGuiKey)(ImGuiKey_F13 + (key - SDLK_F13));

    switch (key)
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
    case SDLK_APOSTROPHE: return ImGuiKey_Apostrophe;
    case SDLK_COMMA: return ImGuiKey_Comma;
    case SDLK_MINUS: return ImGuiKey_Minus;
    case SDLK_PERIOD: return ImGuiKey_Period;
    case SDLK_SLASH: return ImGuiKey_Slash;
    case SDLK_SEMICOLON: return ImGuiKey_Semicolon;
    case SDLK_EQUALS: return ImGuiKey_Equal;
    case SDLK_LEFTBRACKET: return ImGuiKey_LeftBracket;
    case SDLK_BACKSLASH: return ImGuiKey_Backslash;
    case SDLK_RIGHTBRACKET: return ImGuiKey_RightBracket;
    case SDLK_GRAVE: return ImGuiKey_GraveAccent;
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
    case SDLK_AC_BACK: return ImGuiKey_AppBack;
    case SDLK_AC_FORWARD: return ImGuiKey_AppForward;
    default: break;
    }

    // Non-US backslash has no keycode of its own
    if (scancode == SDL_SCANCODE_NONUSBACKSLASH)
        return ImGuiKey_Oem102;

    return ImGuiKey_None;
}

static const char* GetClipboardText(ImGuiContext* /*context*/)
{
    if (clipboardText)
        SDL_free(clipboardText);
    clipboardText = SDL_GetClipboardText();
    return clipboardText;
}

static void SetClipboardText(ImGuiContext* /*context*/, const char* text)
{
    SDL_SetClipboardText(text);
}

static void SetImeData(ImGuiContext* /*context*/, ImGuiViewport* /*viewport*/, ImGuiPlatformImeData* data)
{
    // SDL text input events are only sent while text input is active, so enable it while a text widget is active
    if (data->WantVisible || data->WantTextInput)
    {
        SDL_Rect rect;
        rect.x = (int)data->InputPos.x;
        rect.y = (int)data->InputPos.y;
        rect.w = 1;
        rect.h = (int)data->InputLineHeight;
        SDL_SetTextInputArea(window, &rect, 0);
        if (!SDL_TextInputActive(window))
            SDL_StartTextInput(window);
    }
    else if (SDL_TextInputActive(window))
        SDL_StopTextInput(window);
}

static void UpdateMouseCursor()
{
    ImGuiIO& io = ImGui::GetIO();
    if ((io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) || Input::IsMouseRelative())
    {
        lastMouseCursor = ImGuiMouseCursor_COUNT;
        return;
    }

    ImGuiMouseCursor cursor = ImGui::GetMouseCursor();
    if (cursor == lastMouseCursor)
        return;

    lastMouseCursor = cursor;

    if (io.MouseDrawCursor || cursor == ImGuiMouseCursor_None)
        SDL_HideCursor();
    else
    {
        SDL_SetCursor(mouseCursors[cursor] ? mouseCursors[cursor] : mouseCursors[ImGuiMouseCursor_Arrow]);
        SDL_ShowCursor();
    }
}

static void DestroyTexture(ImTextureData* tex)
{
    Texture* texture = reinterpret_cast<Texture*>((size_t)tex->GetTexID());
    texture->Free();
    tex->SetTexID(ImTextureID_Invalid);
    tex->SetStatus(ImTextureStatus_Destroyed);
}

static void UpdateTexture(ImTextureData* tex)
{
    if (tex->Status == ImTextureStatus_WantCreate)
    {
        assert(tex->Format == ImTextureFormat_RGBA32);

        Texture* texture = Texture::Allocate();
        ImageLevel level(IntVector2(tex->Width, tex->Height), FMT_RGBA8, tex->GetPixels());
        texture->Define(TEX_2D, IntVector2(tex->Width, tex->Height), FMT_RGBA8, 1, 1, &level);
        texture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);

        tex->SetTexID((ImTextureID)(size_t)texture);
        tex->SetStatus(ImTextureStatus_OK);
    }
    else if (tex->Status == ImTextureStatus_WantUpdates)
    {
        Texture* texture = reinterpret_cast<Texture*>((size_t)tex->GetTexID());

        // Copy each updated rect into a tightly packed buffer for upload
        for (const ImTextureRect& rect : tex->Updates)
        {
            size_t rowBytes = (size_t)rect.w * tex->BytesPerPixel;
            textureUpdateBuffer.resize(rowBytes * rect.h);
            for (int y = 0; y < rect.h; ++y)
                memcpy(&textureUpdateBuffer[y * rowBytes], tex->GetPixelsAt(rect.x, rect.y + y), rowBytes);

            ImageLevel level(IntVector2(rect.w, rect.h), FMT_RGBA8, textureUpdateBuffer.data());
            texture->SetData(0, IntRect(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h), level);
        }

        tex->SetStatus(ImTextureStatus_OK);
    }
    else if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
        DestroyTexture(tex);
}

bool Init(SDL_Window* window_)
{
    if (ImGui::GetCurrentContext())
        return true;

    window = window_;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendPlatformName = "Turso3D";
    io.BackendRendererName = "Turso3D";
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors | ImGuiBackendFlags_RendererHasTextures;

    ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
    platformIO.Platform_GetClipboardTextFn = GetClipboardText;
    platformIO.Platform_SetClipboardTextFn = SetClipboardText;
    platformIO.Platform_SetImeDataFn = SetImeData;

    mouseCursors[ImGuiMouseCursor_Arrow] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    mouseCursors[ImGuiMouseCursor_TextInput] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
    mouseCursors[ImGuiMouseCursor_ResizeAll] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_MOVE);
    mouseCursors[ImGuiMouseCursor_ResizeNS] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NS_RESIZE);
    mouseCursors[ImGuiMouseCursor_ResizeEW] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
    mouseCursors[ImGuiMouseCursor_ResizeNESW] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NESW_RESIZE);
    mouseCursors[ImGuiMouseCursor_ResizeNWSE] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NWSE_RESIZE);
    mouseCursors[ImGuiMouseCursor_Hand] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    mouseCursors[ImGuiMouseCursor_Wait] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
    mouseCursors[ImGuiMouseCursor_Progress] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_PROGRESS);
    mouseCursors[ImGuiMouseCursor_NotAllowed] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NOT_ALLOWED);

    vertexBuffer = VertexBuffer::Allocate();
    indexBuffer = IndexBuffer::Allocate();

    frameStarted = false;
    shaderLoadAttempted = false;
    lastMouseCursor = ImGuiMouseCursor_COUNT;
    frameTimer.Reset();

    return true;
}

void Uninit()
{
    if (!ImGui::GetCurrentContext())
        return;

    if (frameStarted)
    {
        ImGui::EndFrame();
        frameStarted = false;
    }

    // Destroy textures while the graphics context still exists
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
    {
        if (tex->GetTexID() != ImTextureID_Invalid)
            DestroyTexture(tex);
    }

    ImGui::DestroyContext();

    for (int i = 0; i < ImGuiMouseCursor_COUNT; ++i)
    {
        if (mouseCursors[i])
        {
            SDL_DestroyCursor(mouseCursors[i]);
            mouseCursors[i] = nullptr;
        }
    }

    if (clipboardText)
    {
        SDL_free(clipboardText);
        clipboardText = nullptr;
    }

    shaderProgram.Reset();
    vertexBuffer.Reset();
    indexBuffer.Reset();
    vertices.clear();
    indices.clear();
    window = nullptr;
}

void ProcessEvent(const SDL_Event& event)
{
    if (!ImGui::GetCurrentContext())
        return;

    ImGuiIO& io = ImGui::GetIO();

    switch (event.type)
    {
    case SDL_EVENT_MOUSE_MOTION:
        // In relative mode the cursor is hidden and should not hover the UI
        if (Input::IsMouseRelative())
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        else
            io.AddMousePosEvent(event.motion.x, event.motion.y);
        break;

    case SDL_EVENT_MOUSE_WHEEL:
        io.AddMouseWheelEvent(-event.wheel.x, event.wheel.y);
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        {
            int button = -1;
            switch (event.button.button)
            {
            case SDL_BUTTON_LEFT: button = 0; break;
            case SDL_BUTTON_RIGHT: button = 1; break;
            case SDL_BUTTON_MIDDLE: button = 2; break;
            case SDL_BUTTON_X1: button = 3; break;
            case SDL_BUTTON_X2: button = 4; break;
            }
            if (button >= 0)
                io.AddMouseButtonEvent(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        }
        break;

    case SDL_EVENT_TEXT_INPUT:
        io.AddInputCharactersUTF8(event.text.text);
        break;

    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        {
            SDL_Keymod mod = event.key.mod;
            io.AddKeyEvent(ImGuiMod_Ctrl, (mod & SDL_KMOD_CTRL) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (mod & SDL_KMOD_SHIFT) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (mod & SDL_KMOD_ALT) != 0);
            io.AddKeyEvent(ImGuiMod_Super, (mod & SDL_KMOD_GUI) != 0);

            ImGuiKey key = KeyToImGuiKey(event.key.key, event.key.scancode);
            if (key != ImGuiKey_None)
            {
                io.AddKeyEvent(key, event.type == SDL_EVENT_KEY_DOWN);
                io.SetKeyEventNativeData(key, (int)event.key.key, (int)event.key.scancode, (int)event.key.scancode);
            }
        }
        break;

    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        break;

    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        io.AddFocusEvent(true);
        break;

    case SDL_EVENT_WINDOW_FOCUS_LOST:
        io.AddFocusEvent(false);
        break;

    default:
        break;
    }
}

void NewFrame()
{
    if (!ImGui::GetCurrentContext())
        return;

    ZoneScoped;

    // If the last frame was not rendered, end it now
    if (frameStarted)
        ImGui::EndFrame();

    ImGuiIO& io = ImGui::GetIO();

    IntVector2 size = Gfx::Size();
    IntVector2 renderSize = Gfx::RenderSize();
    io.DisplaySize = ImVec2((float)size.x, (float)size.y);
    if (size.x > 0 && size.y > 0)
        io.DisplayFramebufferScale = ImVec2((float)renderSize.x / (float)size.x, (float)renderSize.y / (float)size.y);

    float dt = frameTimer.ElapsedUSec(true) * 0.000001f;
    io.DeltaTime = dt > 0.0f ? dt : 1.0f / 60.0f;

    // Leaving relative mode: let the UI know the current mouse position, as no motion events may arrive until the mouse moves
    if (!Input::IsMouseRelative() && io.MousePos.x == -FLT_MAX && (SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_FOCUS))
    {
        float x, y;
        SDL_GetMouseState(&x, &y);
        io.AddMousePosEvent(x, y);
    }

    UpdateMouseCursor();

    ImGui::NewFrame();
    frameStarted = true;
}

void Render()
{
    if (!ImGui::GetCurrentContext() || !frameStarted)
        return;

    ZoneScoped;

    ImGui::Render();
    frameStarted = false;

    ImDrawData* drawData = ImGui::GetDrawData();

    // Process texture create / update / destroy requests even if nothing is drawn
    if (drawData->Textures)
    {
        for (ImTextureData* tex : *drawData->Textures)
        {
            if (tex->Status != ImTextureStatus_OK)
                UpdateTexture(tex);
        }
    }

    int fbWidth = (int)(drawData->DisplaySize.x * drawData->FramebufferScale.x);
    int fbHeight = (int)(drawData->DisplaySize.y * drawData->FramebufferScale.y);
    if (fbWidth <= 0 || fbHeight <= 0 || !drawData->TotalVtxCount)
        return;

    if (!shaderLoadAttempted)
    {
        shaderLoadAttempted = true;
        Shader* shader = Cache::Load<Shader>("Shaders/UI.glsl");
        if (shader)
            shaderProgram = shader->CreateProgram();
        if (!shaderProgram)
            LOGERROR("Could not load UI shader");
    }

    if (!shaderProgram || !shaderProgram->Bind())
        return;

    // Combine all draw lists into one vertex and index buffer. Indices are converted to 32-bit and rebased so that vertex offsets are not needed
    vertices.resize(drawData->TotalVtxCount);
    indices.resize(drawData->TotalIdxCount);

    size_t vertexPos = 0;
    size_t indexPos = 0;

    for (int i = 0; i < drawData->CmdListsCount; ++i)
    {
        const ImDrawList* cmdList = drawData->CmdLists[i];
        memcpy(&vertices[vertexPos], cmdList->VtxBuffer.Data, cmdList->VtxBuffer.Size * sizeof(ImDrawVert));
        for (int j = 0; j < cmdList->IdxBuffer.Size; ++j)
            indices[indexPos + j] = (uint32_t)(cmdList->IdxBuffer.Data[j] + vertexPos);
        vertexPos += cmdList->VtxBuffer.Size;
        indexPos += cmdList->IdxBuffer.Size;
    }

    if (vertexBuffer->NumVertices() < vertices.size())
    {
        std::vector<VertexElement> elements {
            VertexElement(ELEM_VECTOR2, SEM_POSITION),
            VertexElement(ELEM_VECTOR2, SEM_TEXCOORD),
            VertexElement(ELEM_UBYTE4, SEM_COLOR)
        };
        vertexBuffer->Define(USAGE_DYNAMIC, vertices.size(), elements, vertices.data());
    }
    else
        vertexBuffer->SetData(0, vertices.size(), vertices.data(), true);

    if (indexBuffer->NumIndices() < indices.size())
        indexBuffer->Define(USAGE_DYNAMIC, indices.size(), sizeof(uint32_t), indices.data());
    else
        indexBuffer->SetData(0, indices.size(), indices.data(), true);

    // Map UI coordinates (top-left origin, Y down) to clip space
    const ImVec2& displayPos = drawData->DisplayPos;
    const ImVec2& displaySize = drawData->DisplaySize;
    Vector4 transform(2.0f / displaySize.x, -2.0f / displaySize.y, -1.0f - displayPos.x * 2.0f / displaySize.x, 1.0f + displayPos.y * 2.0f / displaySize.y);

    Gfx::SetViewport(IntRect(0, 0, fbWidth, fbHeight));
    Gfx::SetRenderState(BLEND_ALPHA, CULL_NONE, CMP_ALWAYS, true, false);
    Gfx::SetUniform(shaderProgram, "uiTransform", transform);
    Gfx::SetVertexBuffer(vertexBuffer, shaderProgram);
    Gfx::SetIndexBuffer(indexBuffer);

    ImVec2 clipOffset = drawData->DisplayPos;
    ImVec2 clipScale = drawData->FramebufferScale;
    indexPos = 0;

    for (int i = 0; i < drawData->CmdListsCount; ++i)
    {
        const ImDrawList* cmdList = drawData->CmdLists[i];

        for (int j = 0; j < cmdList->CmdBuffer.Size; ++j)
        {
            const ImDrawCmd* cmd = &cmdList->CmdBuffer[j];

            if (cmd->UserCallback)
            {
                // Resetting render state is not supported, other callbacks are user responsibility
                if (cmd->UserCallback != ImDrawCallback_ResetRenderState)
                    cmd->UserCallback(cmdList, cmd);
                continue;
            }

            // Clip rect to framebuffer pixels, with bottom-left origin
            float minX = (cmd->ClipRect.x - clipOffset.x) * clipScale.x;
            float minY = (cmd->ClipRect.y - clipOffset.y) * clipScale.y;
            float maxX = (cmd->ClipRect.z - clipOffset.x) * clipScale.x;
            float maxY = (cmd->ClipRect.w - clipOffset.y) * clipScale.y;
            if (maxX <= minX || maxY <= minY)
                continue;

            Gfx::SetScissor(IntRect((int)minX, (int)minY, (int)maxX, (int)maxY));
            Gfx::SetTexture(0, reinterpret_cast<Texture*>((size_t)cmd->GetTexID()));
            Gfx::DrawIndexed(PT_TRIANGLE_LIST, indexPos + cmd->IdxOffset, cmd->ElemCount);
        }

        indexPos += cmdList->IdxBuffer.Size;
    }

    Gfx::SetScissor(IntRect::ZERO);
}

bool IsInitialized()
{
    return ImGui::GetCurrentContext() != nullptr;
}

bool WantCaptureMouse()
{
    return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;
}

bool WantCaptureKeyboard()
{
    return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard;
}

}

// ImGui file functions: read through the resource cache to respect search paths, write directly to the given path

ImFileHandle ImFileOpen(const char* filename, const char* mode)
{
    if (!filename || !mode)
        return nullptr;

    if (strchr(mode, 'w') || strchr(mode, 'a'))
    {
        File* file = new File();
        bool append = strchr(mode, 'a') != nullptr;
        bool success = append ? file->Open(filename, FILE_READWRITE) || file->Open(filename, FILE_WRITE) : file->Open(filename, FILE_WRITE);
        if (!success)
        {
            delete file;
            return nullptr;
        }
        if (append)
            file->Seek(file->Size());
        return file;
    }

    // A missing file is not an error, for example the ini file on first run
    if (!Cache::Exists(filename))
        return nullptr;

    AutoPtr<Stream> stream = Cache::Open(filename);
    return stream ? stream.Detach() : nullptr;
}

bool ImFileClose(ImFileHandle file)
{
    delete static_cast<Stream*>(file);
    return true;
}

uint64_t ImFileGetSize(ImFileHandle file)
{
    return file ? static_cast<Stream*>(file)->Size() : (uint64_t)-1;
}

uint64_t ImFileRead(void* data, uint64_t size, uint64_t count, ImFileHandle file)
{
    if (!file || !size)
        return 0;
    return static_cast<Stream*>(file)->Read(data, (size_t)(size * count)) / (size_t)size;
}

uint64_t ImFileWrite(const void* data, uint64_t size, uint64_t count, ImFileHandle file)
{
    if (!file || !size)
        return 0;
    return static_cast<Stream*>(file)->Write(data, (size_t)(size * count)) / (size_t)size;
}
