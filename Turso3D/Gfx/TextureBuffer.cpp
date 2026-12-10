// For conditions of distribution and use, see copyright notice in License.txt

#include "GLHeaders.h"
#include "Gfx.h"
#include "Texture.h"
#include "TextureBuffer.h"
#include "../Base/ThreadUtils.h"
#include "../IO/Log.h"

#include <cassert>
#include <tracy/Tracy.hpp>

TextureBuffer::TextureBuffer() :
    buffer(0),
    texture(0),
    size(0)
{
}

TextureBuffer::~TextureBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

bool TextureBuffer::SetData(const void* data, size_t numBytes)
{
#ifndef GL_ES_VERSION_3_0
    ZoneScoped;

    assert(IsMainThread());

    if (!numBytes)
        return false;

    if (!buffer)
    {
        glGenBuffers(1, &buffer);
        glGenTextures(1, &texture);
        if (!buffer || !texture)
        {
            LOGERROR("Failed to create texture buffer");
            FreeGPU();
            return false;
        }
    }

    // The texture is not bound to a texture unit here, so binding the buffer to GL_TEXTURE_BUFFER does not disturb other state tracking
    glBindBuffer(GL_TEXTURE_BUFFER, buffer);
    if (numBytes > size)
    {
        if (numBytes > MaxSize())
            LOGWARNINGF("Texture buffer size %d exceeds the maximum supported %d", (int)numBytes, (int)MaxSize());

        size = numBytes;
        glBufferData(GL_TEXTURE_BUFFER, size, data, GL_STREAM_DRAW);

        // Attach the resized storage to the texture. Use the last texture unit to not disturb other bindings
        Texture::BindExternal(MAX_TEXTURE_UNITS - 1, GL_TEXTURE_BUFFER, texture);
        glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, buffer);
    }
    else
    {
        // Orphan the old contents, then upload
        glBufferData(GL_TEXTURE_BUFFER, size, nullptr, GL_STREAM_DRAW);
        glBufferSubData(GL_TEXTURE_BUFFER, 0, numBytes, data);
    }
    glBindBuffer(GL_TEXTURE_BUFFER, 0);

    return true;
#else
    (void)data;
    (void)numBytes;
    return false;
#endif
}

void TextureBuffer::Bind(uint8_t unit)
{
#ifndef GL_ES_VERSION_3_0
    if (texture)
        Texture::BindExternal(unit, GL_TEXTURE_BUFFER, texture);
#else
    (void)unit;
#endif
}

void TextureBuffer::FreeGPU()
{
    if (texture)
    {
        glDeleteTextures(1, &texture);
        texture = 0;
    }
    if (buffer)
    {
        glDeleteBuffers(1, &buffer);
        buffer = 0;
    }

    size = 0;
}

bool TextureBuffer::IsSupported()
{
#ifndef GL_ES_VERSION_3_0
    return true;
#else
    return false;
#endif
}

size_t TextureBuffer::MaxSize()
{
#ifndef GL_ES_VERSION_3_0
    static size_t maxSize = 0;
    if (!maxSize)
    {
        GLint maxTexels = 0;
        glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
        maxSize = (size_t)maxTexels * 16;
    }
    return maxSize;
#else
    return 0;
#endif
}
