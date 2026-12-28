
#include "FrameBuffer.h"
#include "Gfx.h"
#include "GLHeaders.h"
#include "IndexBuffer.h"
#include "Shader.h"
#include "ShaderProgram.h"
#include "Texture.h"
#include "UniformBuffer.h"
#include "VertexBuffer.h"
#include "../Base/Tasks.h"
#include "../Input/Input.h"
#include "../IO/Log.h"
#include "../Render/Material.h"
#include "../Render/Model.h"
#include "../Render/View.h"
#include "../UI/UI.h"

#include <SDL3/SDL.h>
#include <tracy/Tracy.hpp>
#include <algorithm>
#include <mutex>

#ifdef _WIN32
// Prefer the high-performance GPU on switchable GPU systems
extern "C" {
    __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

static SDL_Window* window = nullptr;
static SDL_GLContext context = nullptr;
static uint32_t currentFrame = 1;
static AutoPtr<VertexBuffer> quadVertexBuffer;
static BlendMode lastBlendMode = MAX_BLEND_MODES;
static CullMode lastCullMode = MAX_CULL_MODES;
static CompareMode lastDepthTest = MAX_COMPARE_MODES;
static IntRect viewport;
static bool lastColorWrite = false;
static bool lastDepthWrite = false;
static bool lastDepthBias = false;
static bool vsync = false;
static uint32_t instanceAttributeCount = 0;

static std::mutex queuedDataMutex;
static std::vector<QueuedGfxData> queuedData;

static const uint32_t glPrimitiveTypes[] =
{
    GL_LINES,
    GL_TRIANGLES
};

static const uint32_t glCompareFuncs[] =
{
    GL_NEVER,
    GL_LESS,
    GL_EQUAL,
    GL_LEQUAL,
    GL_GREATER,
    GL_NOTEQUAL,
    GL_GEQUAL,
    GL_ALWAYS,
};

static const uint32_t glSrcBlend[] =
{
    GL_ONE,
    GL_ONE,
    GL_DST_COLOR,
    GL_SRC_ALPHA,
    GL_SRC_ALPHA,
    GL_ONE,
    GL_ONE_MINUS_DST_ALPHA,
    GL_ONE,
    GL_SRC_ALPHA
};

static const uint32_t glDestBlend[] =
{
    GL_ZERO,
    GL_ONE,
    GL_ZERO,
    GL_ONE_MINUS_SRC_ALPHA,
    GL_ONE,
    GL_ONE_MINUS_SRC_ALPHA,
    GL_DST_ALPHA,
    GL_ONE,
    GL_ONE
};

static const uint32_t glBlendOp[] =
{
    GL_FUNC_ADD,
    GL_FUNC_ADD,
    GL_FUNC_ADD,
    GL_FUNC_ADD,
    GL_FUNC_ADD,
    GL_FUNC_ADD,
    GL_FUNC_ADD,
    GL_FUNC_REVERSE_SUBTRACT,
    GL_FUNC_REVERSE_SUBTRACT
};

namespace Gfx
{

static void DefineQuadVertexBuffer();
static void FlushAllQueuedData();

static void SetExclusiveFullScreenMode(const IntVector2& size)
{
    SDL_DisplayMode fullscreenMode;

    // If no matching display mode, fall back to borderless fullscreen
    if (SDL_GetClosestFullscreenDisplayMode(SDL_GetPrimaryDisplay(), size.x, size.y, 0.0f, (SDL_GetWindowFlags(window) & SDL_WINDOW_HIGH_PIXEL_DENSITY) != 0, &fullscreenMode))
        SDL_SetWindowFullscreenMode(window, &fullscreenMode);
    else
        SDL_SetWindowFullscreenMode(window, NULL);
}

bool Init(const char* windowTitle, const IntVector2& windowSize, FullScreenMode mode, bool resizable)
{
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS);

    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);

#ifndef GL_ES_VERSION_3_0
    // Desktop OpenGL 3.3+
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    // Note: SDL hack will convert to compatibility profile on Intel to work around bugs like vsync switching failures,
    // bad occlusion query performance, and flicker / black screen on fullscreen switching
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#else
    // GLES3
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

    const SDL_DisplayMode* desktopMode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (!desktopMode)
    {
        LOGERROR("Could not get desktop display mode");
        return false;
    }

    IntVector2 initialSize = windowSize;

    // If window size not specified or larger than desktop, use desktop size instead
    if (!initialSize.x || !initialSize.y || initialSize.x > desktopMode->w || initialSize.y > desktopMode->h)
        initialSize = IntVector2(desktopMode->w, desktopMode->h);

    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (mode == FULLSCREEN || mode == BORDERLESS_FULLSCREEN)
        flags |= SDL_WINDOW_FULLSCREEN;
    if (resizable)
        flags |= SDL_WINDOW_RESIZABLE;

    window = SDL_CreateWindow(windowTitle, initialSize.x, initialSize.y, flags);
    if (!window)
    {
        LOGERROR("Could not create window");
        return false;
    }

    if (mode == FULLSCREEN)
        SetExclusiveFullScreenMode(initialSize);
    else if (mode == BORDERLESS_FULLSCREEN)
        SDL_SetWindowFullscreenMode(window, NULL);
    
    context = SDL_GL_CreateContext(window);
    if (!context)
    {
        LOGERROR("Could not create OpenGL 3.3 context");
        return false;
    }
    
#ifndef GL_ES_VERSION_3_0
    GLenum err = glewInit();
    if (err != GLEW_OK || !GLEW_VERSION_3_2)
    {
        LOGERROR("Could not initialize OpenGL 3.3");
        return false;
    }
#endif

    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glEnable(GL_DEPTH_TEST);

#ifndef GL_ES_VERSION_3_0
    glEnable(GL_MULTISAMPLE);
    glClearDepth(1.0f);
    glDepthRange(0.0f, 1.0f);
#else
    glClearDepthf(1.0f);
    glDepthRangef(0.0f, 1.0f);
#endif

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);

    GLuint defaultVao;
    glGenVertexArrays(1, &defaultVao);
    glBindVertexArray(defaultVao);

    // Use texcoords 3-5 for instancing if supported
    glVertexAttribDivisor(ATTR_TEXCOORD3, 1);
    glVertexAttribDivisor(ATTR_TEXCOORD4, 1);
    glVertexAttribDivisor(ATTR_TEXCOORD5, 1);

    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, (GLint*)&uniformOffsetAlignment);

    DefineQuadVertexBuffer();
    SetVSync(vsync);
    viewport = IntRect(0, 0, RenderWidth(), RenderHeight());

    Input::Init(window);
    UI::Init(window);
    return true;
}

void Uninit()
{
    // Destroy UI textures and buffers while the graphics context still exists
    UI::Uninit();

    Material::FreeDefaultMaterial();
    CombinedBuffer::FreeAll();
    View::FreeTemporaryViews();

    quadVertexBuffer.Reset();

    if (context)
    {
        SDL_GL_DestroyContext(context);
        context = nullptr;
    }

    if (window)
    {
        SDL_DestroyWindow(window);
        window = nullptr;
    }

    SDL_Quit();
}

void SetScreenMode(const IntVector2& size, FullScreenMode mode)
{
    // No-op if same size and mode
    FullScreenMode lastMode = FullScreen();
    if (size == Size() && mode == lastMode)
        return;

    // Cancel full screen mode first
    if (lastMode != WINDOWED)
        SDL_SetWindowFullscreen(window, false);

    SDL_SetWindowSize(window, size.x, size.y);

    if (mode != WINDOWED)
    {
        if (mode == FULLSCREEN)
            SetExclusiveFullScreenMode(size);
        else
            SDL_SetWindowFullscreenMode(window, NULL);

        SDL_SetWindowFullscreen(window, true);
    }

    SDL_RaiseWindow(window);
    SDL_SyncWindow(window);
}

void Resize(const IntVector2& size)
{
    SetScreenMode(size, FullScreen());
}

void SetFullScreen(FullScreenMode mode)
{
    // No-op if same  mode
    FullScreenMode lastMode = FullScreen();
    if (mode == lastMode)
        return;

    // Cancel full screen mode first
    if (lastMode != WINDOWED)
        SDL_SetWindowFullscreen(window, false);

    if (mode != WINDOWED)
    {
        if (mode == FULLSCREEN)
            SetExclusiveFullScreenMode(Size());
        else
            SDL_SetWindowFullscreenMode(window, NULL);

        SDL_SetWindowFullscreen(window, true);
    }

    SDL_RaiseWindow(window);
    SDL_SyncWindow(window);
}

void SetResizable(bool enable)
{
    SDL_SetWindowResizable(window, enable);
}

void SetVSync(bool enable)
{
    SDL_GL_SetSwapInterval(enable ? 1 : 0);
    vsync = enable;
}

void Present()
{
    ZoneScoped;

    SDL_GL_SwapWindow(window);

    // Make sure scene post-update tasks complete before moving on
    // Increment framenumber only after, so that threaded processing can rely on its value being stable
    Tasks::Complete();
    ++currentFrame;

    // Wrap to 1, as some components use 0 as "never initialized"
    if (!currentFrame)
        currentFrame = 1;

    // Upload queued GPU data, reset temporary views and output any log messages from non-main threads
    FlushAllQueuedData();
    View::ResetTemporaryViews();
    Log::EndFrame();
}

void SetFrameBuffer(FrameBuffer* buffer)
{
    if (buffer)
        buffer->Bind();
    else
        FrameBuffer::Unbind();
}

void SetViewport(IntRect viewRect)
{
    if (viewRect == IntRect::ZERO)
        viewRect = IntRect(0, 0, FrameBufferSize().x, FrameBufferSize().y);
    // Use D3D top-left convention
    glViewport(viewRect.left, FrameBufferSize().y - viewRect.bottom, viewRect.right - viewRect.left, viewRect.bottom - viewRect.top);
    viewport = viewRect;
}

void SetScissor(const IntRect& scissorRect)
{
    if (scissorRect == IntRect::ZERO)
        glDisable(GL_SCISSOR_TEST);
    else
    {
        // Use D3D top-left convention to match the viewport
        glEnable(GL_SCISSOR_TEST);
        glScissor(scissorRect.left, FrameBufferSize().y - scissorRect.bottom, scissorRect.right - scissorRect.left, scissorRect.bottom - scissorRect.top);
    }
}

void Clear(bool clearColor, bool clearDepth, const IntRect& clearRect, const Color& backgroundColor)
{
    if (clearColor)
    {
        glClearColor(backgroundColor.r, backgroundColor.g, backgroundColor.b, backgroundColor.a);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        lastColorWrite = true;
    }
    if (clearDepth)
    {
        glDepthMask(GL_TRUE);
        lastDepthWrite = true;
    }

    GLenum glClearBits = 0;
    if (clearColor)
        glClearBits |= GL_COLOR_BUFFER_BIT;
    if (clearDepth)
        glClearBits |= GL_DEPTH_BUFFER_BIT;

    SetScissor(clearRect);
    glClear(glClearBits);
    if (clearRect != IntRect::ZERO)
        SetScissor(IntRect::ZERO);
}

void Blit(FrameBuffer* dest, const IntRect& destRect, FrameBuffer* src, const IntRect& srcRect, bool blitColor, bool blitDepth, TextureFilterMode filter)
{
    FrameBuffer::Bind(dest, src);

    GLenum glBlitBits = 0;
    if (blitColor)
        glBlitBits |= GL_COLOR_BUFFER_BIT;
    if (blitDepth)
        glBlitBits |= GL_DEPTH_BUFFER_BIT;

    glBlitFramebuffer(srcRect.left, srcRect.top, srcRect.right, srcRect.bottom, destRect.left, destRect.top, destRect.right, destRect.bottom, glBlitBits, filter == FILTER_POINT ? GL_NEAREST : GL_LINEAR);
}

void SetProgram(ShaderProgram* program)
{
    if (program)
        program->Bind();
}

void SetUniform(ShaderProgram* program, PresetUniform uniform, float value)
{
    if (program)
    {
        int location = program->Uniform(uniform);
        if (location >= 0)
            glUniform1f(location, value);
    }
}

void SetUniform(ShaderProgram* program, PresetUniform uniform, const Vector2& value)
{
    if (program)
    {
        int location = program->Uniform(uniform);
        if (location >= 0)
            glUniform2fv(location, 1, value.Data());
    }
}

void SetUniform(ShaderProgram* program, PresetUniform uniform, const Vector3& value)
{
    if (program)
    {
        int location = program->Uniform(uniform);
        if (location >= 0)
            glUniform3fv(location, 1, value.Data());
    }
}

void SetUniform(ShaderProgram* program, PresetUniform uniform, const Vector4& value)
{
    if (program)
    {
        int location = program->Uniform(uniform);
        if (location >= 0)
            glUniform4fv(location, 1, value.Data());
    }
}

void SetUniform(ShaderProgram* program, PresetUniform uniform, const Matrix3x4& value)
{
    if (program)
    {
        int location = program->Uniform(uniform);
        if (location >= 0)
            glUniformMatrix3x4fv(location, 1, GL_FALSE, value.Data());
    }
}

void SetUniform(ShaderProgram* program, PresetUniform uniform, const Matrix4& value)
{
    if (program)
    {
        int location = program->Uniform(uniform);
        if (location >= 0)
            glUniformMatrix4fv(location, 1, GL_FALSE, value.Data());
    }
}

void SetUniform(ShaderProgram* program, const char* name, float value)
{
    if (program)
    {
        int location = program->Uniform(name);
        if (location >= 0)
            glUniform1f(location, value);
    }
}

void SetUniform(ShaderProgram* program, const char* name, const Vector2& value)
{
    if (program)
    {
        int location = program->Uniform(name);
        if (location >= 0)
            glUniform2fv(location, 1, value.Data());
    }
}

void SetUniform(ShaderProgram* program, const char* name, const Vector3& value)
{
    if (program)
    {
        int location = program->Uniform(name);
        if (location >= 0)
            glUniform3fv(location, 1, value.Data());
    }
}

void SetUniform(ShaderProgram* program, const char* name, const Vector4& value)
{
    if (program)
    {
        int location = program->Uniform(name);
        if (location >= 0)
            glUniform4fv(location, 1, value.Data());
    }
}

void SetUniform(ShaderProgram* program, const char* name, const Matrix3x4& value)
{
    if (program)
    {
        int location = program->Uniform(name);
        if (location >= 0)
            glUniformMatrix3x4fv(location, 1, GL_FALSE, value.Data());
    }
}

void SetUniform(ShaderProgram* program, const char* name, const Matrix4& value)
{
    if (program)
    {
        int location = program->Uniform(name);
        if (location >= 0)
            glUniformMatrix4fv(location, 1, GL_FALSE, value.Data());
    }
}

void SetUniformBuffer(uint8_t slot, UniformBuffer* buffer)
{
    if (buffer)
        buffer->Bind(slot);
    else
        UniformBuffer::Unbind(slot);
}

void SetUniformBuffer(uint8_t slot, UniformBuffer* buffer, size_t rangeStart, size_t rangeBytes)
{
    if (buffer)
        buffer->Bind(slot, rangeStart, rangeBytes);
    else
        UniformBuffer::Unbind(slot);
}

void SetTexture(uint8_t unit, Texture* texture)
{
    if (texture)
        texture->Bind(unit);
    else
        Texture::Unbind(unit);
}

void SetVertexBuffer(VertexBuffer* buffer, ShaderProgram* program)
{
    if (buffer && program)
        buffer->Bind(program->Attributes());
}

void SetIndexBuffer(IndexBuffer* buffer)
{
    if (buffer)
        buffer->Bind();
}

void SetRenderState(BlendMode blendMode, CullMode cullMode, CompareMode depthTest, bool colorWrite, bool depthWrite)
{
    if (blendMode != lastBlendMode)
    {
        if (blendMode == BLEND_REPLACE)
            glDisable(GL_BLEND);
        else
        {
            glEnable(GL_BLEND);
            glBlendFunc(glSrcBlend[blendMode], glDestBlend[blendMode]);
            glBlendEquation(glBlendOp[blendMode]);
        }

        lastBlendMode = blendMode;
    }

    if (cullMode != lastCullMode)
    {
        if (cullMode == CULL_NONE)
            glDisable(GL_CULL_FACE);
        else
        {
            // Use Direct3D convention, ie. clockwise vertices define a front face
            glEnable(GL_CULL_FACE);
            glCullFace(cullMode == CULL_BACK ? GL_FRONT : GL_BACK);
        }

        lastCullMode = cullMode;
    }

    if (depthTest != lastDepthTest)
    {
        glDepthFunc(glCompareFuncs[depthTest]);
        lastDepthTest = depthTest;
    }

    if (colorWrite != lastColorWrite)
    {
        GLboolean newColorWrite = colorWrite ? GL_TRUE : GL_FALSE;
        glColorMask(newColorWrite, newColorWrite, newColorWrite, newColorWrite);
        lastColorWrite = colorWrite;
    }

    if (depthWrite != lastDepthWrite)
    {
        GLboolean newDepthWrite = depthWrite ? GL_TRUE : GL_FALSE;
        glDepthMask(newDepthWrite);
        lastDepthWrite = depthWrite;
    }
}

void SetDepthBias(float constantBias, float slopeScaleBias)
{
    if (constantBias <= 0.0f && slopeScaleBias <= 0.0f)
    {
        if (lastDepthBias)
        {
            glDisable(GL_POLYGON_OFFSET_FILL);
            lastDepthBias = false;
        }
    }
    else
    {
        if (!lastDepthBias)
        {
            glEnable(GL_POLYGON_OFFSET_FILL);
            lastDepthBias = true;
        }

        glPolygonOffset(slopeScaleBias, constantBias);
    }
}

/// Enable the instance attributes (texcoord 3 onward) needed for the instance vertex size, and disable the rest.
static void SetInstanceAttributes(uint32_t count)
{
    static const uint32_t instanceAttributes[] = { ATTR_TEXCOORD3, ATTR_TEXCOORD4, ATTR_TEXCOORD5 };

    for (uint32_t i = 0; i < 3; ++i)
    {
        bool enable = i < count;
        bool enabled = i < instanceAttributeCount;
        if (enable && !enabled)
            glEnableVertexAttribArray(instanceAttributes[i]);
        else if (!enable && enabled)
            glDisableVertexAttribArray(instanceAttributes[i]);
    }

    instanceAttributeCount = count;
}

/// Bind the instance vertex buffer and point the instance attributes at the first instance. Each Vector4 of instance data uses one texcoord attribute, up to 3 (a Matrix3x4).
static void BindInstanceData(VertexBuffer* instanceVertexBuffer, size_t instanceStart)
{
    static const uint32_t instanceAttributes[] = { ATTR_TEXCOORD3, ATTR_TEXCOORD4, ATTR_TEXCOORD5 };

    uint32_t instanceVertexSize = instanceVertexBuffer->VertexSize();
    uint32_t count = Clamp(instanceVertexSize / (uint32_t)sizeof(Vector4), 1u, 3u);
    SetInstanceAttributes(count);

    instanceVertexBuffer->Bind(0);
    for (uint32_t i = 0; i < count; ++i)
        glVertexAttribPointer(instanceAttributes[i], 4, GL_FLOAT, GL_FALSE, instanceVertexSize, (const void*)(instanceStart * instanceVertexSize + i * sizeof(Vector4)));
}

void Draw(PrimitiveType type, uint32_t drawStart, uint32_t drawCount)
{
    if (instanceAttributeCount)
        SetInstanceAttributes(0);

    glDrawArrays(glPrimitiveTypes[type], drawStart, drawCount);
}

void DrawIndexed(PrimitiveType type, size_t drawStart, uint32_t drawCount)
{
    if (instanceAttributeCount)
        SetInstanceAttributes(0);

    size_t indexSize = IndexBuffer::BoundIndexSize();
    if (indexSize)
        glDrawElements(glPrimitiveTypes[type], drawCount, indexSize == sizeof(uint16_t) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, (const void*)(size_t)(drawStart * indexSize));
}

void DrawInstanced(PrimitiveType type, uint32_t drawStart, uint32_t drawCount, VertexBuffer* instanceVertexBuffer, size_t instanceStart, uint32_t instanceCount)
{
    if (!instanceVertexBuffer)
        return;

    BindInstanceData(instanceVertexBuffer, instanceStart);
    glDrawArraysInstanced(glPrimitiveTypes[type], drawStart, drawCount, instanceCount);
}

void DrawIndexedInstanced(PrimitiveType type, size_t drawStart, uint32_t drawCount, VertexBuffer* instanceVertexBuffer, size_t instanceStart, uint32_t instanceCount)
{
    size_t indexSize = IndexBuffer::BoundIndexSize();

    if (!instanceVertexBuffer || !indexSize)
        return;

    BindInstanceData(instanceVertexBuffer, instanceStart);
    glDrawElementsInstanced(glPrimitiveTypes[type], drawCount, indexSize == sizeof(uint16_t) ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, (const void*)(drawStart * indexSize), instanceCount);
}

void DrawQuad()
{
    quadVertexBuffer->Bind(MASK_POSITION | MASK_TEXCOORD);
    Draw(PT_TRIANGLE_LIST, 0, 6);
}

bool IsInitialized()
{
    return context != nullptr;
}

IntVector2 Size()
{
    IntVector2 size;
    SDL_GetWindowSize(window, &size.x, &size.y);
    return size;
}

IntVector2 RenderSize()
{
    IntVector2 size;
    SDL_GetWindowSizeInPixels(window, &size.x, &size.y);

    // Potential SDL bug after fullscreen switch, if zero then use window size instead
    if (size.x && size.y)
        return size;
    else
        return Size();
}

IntVector2 FrameBufferSize()
{
    FrameBuffer* buffer = FrameBuffer::BoundDrawBuffer();
    return buffer ? buffer->Size() : RenderSize();
}

const IntRect& Viewport()
{
    return viewport;
}

FullScreenMode FullScreen()
{
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    if (flags & SDL_WINDOW_FULLSCREEN)
        return SDL_GetWindowFullscreenMode(window) ? FULLSCREEN : BORDERLESS_FULLSCREEN;
    else
        return WINDOWED;
}

bool IsResizable()
{
    return SDL_GetWindowFlags(window) & SDL_WINDOW_RESIZABLE;
}

bool VSync()
{
    return vsync;
}

SDL_Window* Window()
{
    return window;
}

uint32_t CurrentFrame()
{
    return currentFrame;
}

uint32_t PreviousFrame()
{
    if (currentFrame == 1)
        return M_MAX_UINT;
    else
        return currentFrame - 1;
}

void DefineQuadVertexBuffer()
{
    float quadVertexData[] = {
        // Position         // UV
        -1.0f, 1.0f, 0.0f,  0.0f, 0.0f,
        1.0f, 1.0f, 0.0f,   1.0f, 0.0f,
        -1.0f, -1.0f, 0.0f, 0.0f, 1.0f,
        1.0f, 1.0f, 0.0f,   1.0f, 0.0f,
        1.0f, -1.0f, 0.0f,  1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f, 1.0f
    };

    std::vector<VertexElement> vertexDeclaration {
        VertexElement(ELEM_VECTOR3, SEM_POSITION),
        VertexElement(ELEM_VECTOR2, SEM_TEXCOORD)
    };
    quadVertexBuffer = new VertexBuffer();
    quadVertexBuffer->Define(USAGE_DEFAULT, 6, vertexDeclaration, quadVertexData);
}

void QueueData(const QueuedGfxData& data)
{
    assert(data.target);

    std::lock_guard<std::mutex> lock(queuedDataMutex);
    data.target->numPendingData.fetch_add(1);
    queuedData.push_back(data);
}

void RemoveQueuedData(GfxDataTarget* source)
{
    std::lock_guard<std::mutex> lock(queuedDataMutex);

    for (size_t i = 0; i < queuedData.size();)
    {
        if (queuedData[i].target == source)
        {
            std::swap(queuedData[i], queuedData.back());
            queuedData.pop_back();
        }
        else
            ++i;
    }
}

void FlushQueuedData(GfxDataTarget* source)
{
    ZoneScoped;

    static std::vector<QueuedGfxData> sourceSpecificData;

    // Only collect the needed data for the object under lock guard, do GPU uploads after
    {
        std::lock_guard<std::mutex> lock(queuedDataMutex);
        for (size_t i = 0; i < queuedData.size();)
        {
            if (queuedData[i].target == source)
            {
                sourceSpecificData.push_back(queuedData[i]);
                std::swap(queuedData[i], queuedData.back());
                queuedData.pop_back();
            }
            else
                ++i;
        }
    }

    for (auto it = sourceSpecificData.begin(); it != sourceSpecificData.end(); ++it)
    {
        it->target->SetQueuedData(*it);
        it->target->numPendingData.fetch_sub(1);
    }

    sourceSpecificData.clear();
}

void FlushAllQueuedData()
{
    ZoneScoped;

    static std::vector<QueuedGfxData> queuedDataCopy;

    {
        std::lock_guard<std::mutex> lock(queuedDataMutex);
        std::swap(queuedData, queuedDataCopy);
    }

    for (auto it = queuedDataCopy.begin(); it != queuedDataCopy.end(); ++it)
    {
        it->target->SetQueuedData(*it);
        it->target->numPendingData.fetch_sub(1);
    }

    queuedDataCopy.clear();
}

}
