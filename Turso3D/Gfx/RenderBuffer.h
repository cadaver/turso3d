// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/Object.h"
#include "../Math/IntVector2.h"

/// GPU render buffer that can be rendered to when attached to a framebuffer, but can not be sampled in shaders.
class RenderBuffer : public RefCountedObject
{
    OBJECT(TYPEID_RENDERBUFFER, RenderBuffer);

public:
    RenderBuffer();
    ~RenderBuffer();

    static void Register();

    bool Define(const IntVector2& size, TextureFormat format, int multisample = 1);
    void FreeGPU();

    const IntVector2& Size() const { return size; }
    int Width() const { return size.x; }
    int Height() const { return size.y; }
    TextureFormat Format() const { return format; }
    int Multisample() const { return multisample; }

    uint32_t GPUBuffer() const { return buffer; }

private:
    uint32_t buffer;
    IntVector2 size;
    TextureFormat format;
    int multisample;
};
