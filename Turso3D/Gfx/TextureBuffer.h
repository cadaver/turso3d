// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/RefPtr.h"

/// GPU buffer texture of RGBA32F texels, read in shaders with texelFetch() from a samplerBuffer. Intended for large per-frame data such as skin matrices. Not supported on WebGL2 / OpenGL ES 3.0.
class TextureBuffer : public RefCounted
{
public:
    TextureBuffer();
    ~TextureBuffer();

    /// Upload data, resizing the buffer if necessary. The previous contents are orphaned to avoid GPU stalls. Size should be a multiple of 16 bytes (one texel.)
    bool SetData(const void* data, size_t numBytes);
    /// Bind to a texture unit.
    void Bind(uint8_t unit);
    void FreeGPU();

    /// Return buffer size in bytes.
    size_t Size() const { return size; }

    /// Return whether texture buffers are supported on the current platform.
    static bool IsSupported();
    /// Return the maximum supported size in bytes, or 0 if not supported.
    static size_t MaxSize();

private:
    uint32_t buffer;
    uint32_t texture;
    size_t size;
};
