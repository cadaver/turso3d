// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/Color.h"
#include "../Math/IntRect.h"
#include "../Math/Matrix3x4.h"
#include "GfxDefs.h"

class FrameBuffer;
class IndexBuffer;
class Shader;
class ShaderProgram;
class Texture;
class UniformBuffer;
class VertexBuffer;
struct ImageLevel;
struct SDL_Window;
typedef struct SDL_GLContextState* SDL_GLContext;

enum FullScreenMode
{
    WINDOWED = 0,
    FULLSCREEN,
    BORDERLESS_FULLSCREEN,
    MAX_FULLSCREEN_MODES
};

/// Low-level graphics API subsystem and application window. Not threadsafe, except where stated otherwise.
namespace Gfx
{
    /// Open application window and initialize the OpenGL context. Check success before proceeding with running the application or creating GPU objects. On success Input and UI subsystems will be initialized.
    bool Init(const char* windowTitle, const IntVector2& windowSize = IntVector2::ZERO, FullScreenMode mode = WINDOWED, bool resizable = false);
    /// Uninitialize OpenGL context and close the application window.
    void Uninit();

    /// Set window size and full screen mode. Size is in window coordinates.
    void SetScreenMode(const IntVector2& size, FullScreenMode mode);
    /// Set window size, keeping the current full screen mode.
    void Resize(const IntVector2& size);
    /// Set full screen mode, keeping the current size.
    void SetFullScreen(FullScreenMode mode);
    void SetResizable(bool enable);
    void SetVSync(bool enable);
    /// Swap buffers to present the frame, wait for remaining worker thread tasks to complete, and increment the frame number. Also flushes queued GPU data and threaded log messages.
    void Present();

    /// Queue a main thread data copy operation. Will be executed at the next Present() or earlier if requested. Threadsafe.
    void QueueData(const QueuedGfxData& data);
    /// Remove an object's data copy operations in case the object is deleted early. Threadsafe.
    void RemoveQueuedData(GfxDataTarget* source);
    /// Execute a specific object's data copy operations now. Safe only from the main thread.
    void FlushQueuedData(GfxDataTarget* source);

    /// Set framebuffer to render to. Null renders to the window backbuffer.
    void SetFrameBuffer(FrameBuffer* buffer);
    /// Set viewport in framebuffer pixels with top-left origin. A zero rect sets full framebuffer.
    void SetViewport(IntRect viewRect);
    /// Set scissor rect in framebuffer pixels with top-left origin. A zero rect disables scissor test.
    void SetScissor(const IntRect& scissorRect);
    /// Clear current framebuffer. A zero rect clears it whole. Uses and resets the scissor test; re-enable scissor test afterward if needed.
    void Clear(bool clearColor = true, bool clearDepth = true, const IntRect& clearRect = IntRect::ZERO, const Color& backgroundColor = Color::BLACK);
    /// Copy a rectangle between framebuffers. Null framebuffer is the window backbuffer. Unlike viewport and scissor, the rectangles use OpenGL bottom-left origin. Leaves the destination bound for rendering.
    void Blit(FrameBuffer* dest, const IntRect& destRect, FrameBuffer* src, const IntRect& srcRect, bool blitColor, bool blitDepth, TextureFilterMode filter);

    void SetProgram(ShaderProgram* program);
    /// Set a preset uniform by enum. Faster than setting by name, as the location is looked up on program link. Uniforms not used by the program are ignored.
    void SetUniform(ShaderProgram* program, PresetUniform uniform, float value);
    void SetUniform(ShaderProgram* program, PresetUniform uniform, const Vector2& value);
    void SetUniform(ShaderProgram* program, PresetUniform uniform, const Vector3& value);
    void SetUniform(ShaderProgram* program, PresetUniform uniform, const Vector4& value);
    void SetUniform(ShaderProgram* program, PresetUniform uniform, const Matrix3x4& value);
    void SetUniform(ShaderProgram* program, PresetUniform uniform, const Matrix4& value);
    /// Set a uniform by name. Uniforms not used by the program are ignored.
    void SetUniform(ShaderProgram* program, const char* name, float value);
    void SetUniform(ShaderProgram* program, const char* name, const Vector2& value);
    void SetUniform(ShaderProgram* program, const char* name, const Vector3& value);
    void SetUniform(ShaderProgram* program, const char* name, const Vector4& value);
    void SetUniform(ShaderProgram* program, const char* name, const Matrix3x4& value);
    void SetUniform(ShaderProgram* program, const char* name, const Matrix4& value);
    /// Bind a whole uniform buffer to a slot. Null unbinds.
    void SetUniformBuffer(uint8_t slot, UniformBuffer* buffer);
    /// Bind a range of a uniform buffer to a slot. The range start must respect the uniform buffer offset alignment.
    void SetUniformBuffer(uint8_t slot, UniformBuffer* buffer, size_t rangeStart, size_t rangeBytes);
    /// Bind a texture to a texture unit. Null unbinds.
    void SetTexture(uint8_t unit, Texture* texture);

    /// Bind a vertex buffer, enabling only the vertex attributes the shader program uses.
    void SetVertexBuffer(VertexBuffer* buffer, ShaderProgram* program);
    void SetIndexBuffer(IndexBuffer* buffer);
    void SetRenderState(BlendMode blendMode, CullMode cullMode = CULL_BACK, CompareMode depthTest = CMP_LESS, bool colorWrite = true, bool depthWrite = true);
    void SetDepthBias(float constantBias = 0.0f, float slopeScaleBias = 0.0f);

    /// Draw non-indexed geometry from the bound vertex buffer.
    void Draw(PrimitiveType type, uint32_t drawStart, uint32_t drawCount);
    /// Draw indexed geometry from the bound vertex and index buffers. Draw start is an index offset.
    void DrawIndexed(PrimitiveType type, size_t drawStart, uint32_t drawCount);
    /// Draw non-indexed instanced geometry. The instance vertex buffer contains 1-3 Vector4s per instance (e.g. a Matrix3x4 world transform), which are bound to texcoord attributes 3-5.
    void DrawInstanced(PrimitiveType type, uint32_t drawStart, uint32_t drawCount, VertexBuffer* instanceVertexBuffer, size_t instanceStart, uint32_t instanceCount);
    /// Draw indexed instanced geometry. The instance vertex buffer contains 1-3 Vector4s per instance (e.g. a Matrix3x4 world transform), which are bound to texcoord attributes 3-5.
    void DrawIndexedInstanced(PrimitiveType type, size_t drawStart, uint32_t drawCount, VertexBuffer* instanceVertexBuffer, size_t instanceStart, uint32_t instanceCount);
    /// Draw a quad covering the whole viewport, with position and texcoord attributes, for postprocessing.
    void DrawQuad();

    bool IsInitialized();
    /// Return window size in window coordinates, which may differ from pixels on high-DPI displays.
    IntVector2 Size();
    inline int Width() { return Size().x; }
    inline int Height() { return Size().y; }
    /// Return window size in pixels.
    IntVector2 RenderSize();
    inline int RenderWidth() { return RenderSize().x; }
    inline int RenderHeight() { return RenderSize().y; }
    /// Return size of the currently bound framebuffer in pixels, or the window render size if none bound.
    IntVector2 FrameBufferSize();
    inline int FrameBufferWidth() { return FrameBufferSize().x; }
    inline int FrameBufferHeight() { return FrameBufferSize().y; }
    const IntRect& Viewport();
    FullScreenMode FullScreen();
    bool IsResizable();
    bool VSync();
    SDL_Window* Window();
    /// Return current frame number, incremented on Present(). Never 0, so that 0 can be used to mean "never".
    uint32_t CurrentFrame();
    /// Return previous frame number. Takes wrapping into account.
    uint32_t PreviousFrame();
}
