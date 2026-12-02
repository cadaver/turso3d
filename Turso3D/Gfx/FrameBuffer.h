// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/Object.h"
#include "../Math/IntVector2.h"
#include "GfxDefs.h"

#include <vector>

class RenderBuffer;
class Texture;

/// Framebuffer abstraction that combines one or more color buffer and a depth buffer.
class FrameBuffer : public RefCountedObject
{
    OBJECT(TYPEID_FRAMEBUFFER, FrameBuffer);

public:
    FrameBuffer();
    ~FrameBuffer();

    static void Register();

    /// Define from renderbuffers. Either may be null.
    bool Define(RenderBuffer* colorBuffer, RenderBuffer* depthStencilBuffer);
    /// Define from 2D textures. Either may be null.
    bool Define(Texture* colorTexture, Texture* depthStencilTexture);
    /// Define from a cube map face and an optional 2D depth texture.
    bool Define(Texture* colorTexture, uint8_t cubeMapFace, Texture* depthStencilTexture);
    /// Define for multiple render targets.
    bool Define(const std::vector<Texture*>& colorTextures, Texture* depthStencilTexture);
    /// Bind as both draw and read framebuffer.
    void Bind();
    void FreeGPU();

    const IntVector2& Size() const { return size; }
    int Width() const { return size.x; }
    int Height() const { return size.y; }
    /// Return the color texture, or the first one in case of multiple render targets. Null if defined from renderbuffers. The framebuffer does not keep the textures alive.
    Texture* ColorTexture() const { return colorTexture; }
    /// Return the depth texture. Null if defined from renderbuffers. The framebuffer does not keep the textures alive.
    Texture* DepthStencilTexture() const { return depthStencilTexture; }

    uint32_t GPUBuffer() const { return buffer; }

    /// Bind separate draw and read framebuffers. Null binds the window backbuffer.
    static void Bind(FrameBuffer* draw, FrameBuffer* read);
    /// Bind the window backbuffer for both drawing and reading.
    static void Unbind();
    static FrameBuffer* BoundDrawBuffer();
    static FrameBuffer* BoundReadBuffer();

private:
    bool Create();

    Texture* colorTexture;
    Texture* depthStencilTexture;

    uint32_t buffer;
    IntVector2 size;
};
