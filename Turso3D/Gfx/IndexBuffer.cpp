// For conditions of distribution and use, see copyright notice in License.txt

#include "Gfx.h"
#include "GLHeaders.h"
#include "IndexBuffer.h"
#include "../IO/Log.h"

#include <tracy/Tracy.hpp>

static IndexBuffer* boundIndexBuffer = nullptr;
static size_t boundIndexSize = 0;

IndexBuffer::IndexBuffer() :
    buffer(0),
    usage(USAGE_DEFAULT),
    numIndices(0),
    indexSize(0),
    pendingData(nullptr)
{
}

IndexBuffer::~IndexBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

void IndexBuffer::Register()
{
    RegisterType<IndexBuffer>();
}

bool IndexBuffer::Define(ResourceUsage usage_, size_t numIndices_, uint32_t indexSize_, const void* data)
{
    ZoneScoped;

    assert(Gfx::IsInitialized());

    if (!numIndices_)
    {
        LOGERROR("Can not define index buffer with no indices");
        return false;
    }
    if (indexSize_ != sizeof(uint32_t) && indexSize_ != sizeof(uint16_t))
    {
        LOGERROR("Index buffer index size must be 2 or 4");
        return false;
    }

    numIndices = numIndices_;
    indexSize = indexSize_;
    usage = usage_;
    pendingData = nullptr;

    return Create(data);
}

bool IndexBuffer::SetData(size_t firstIndex, size_t numIndices_, const void* data, bool discard)
{
    if (!data)
    {
        LOGERROR("Null source data for updating index buffer");
        return false;
    }
    if (firstIndex + numIndices_ > numIndices)
    {
        LOGERROR("Out of bounds range for updating index buffer");
        return false;
    }

    if (buffer)
    {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
        boundIndexBuffer = this;
        boundIndexSize = indexSize;

        if (numIndices_ == numIndices)
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, numIndices * indexSize, data, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        else if (discard)
        {
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, numIndices * indexSize, nullptr, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, firstIndex * indexSize, numIndices_ * indexSize, data);
        }
        else
            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, firstIndex * indexSize, numIndices_ * indexSize, data);
    }

    pendingData = nullptr;
    return true;
}

void IndexBuffer::Bind()
{
    if (!buffer)
        return;

    if (pendingData)
        SetData(0, pendingDataSize, pendingData);

    if (boundIndexBuffer != this)
    {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
        boundIndexBuffer = this;
        boundIndexSize = indexSize;
    }
}

void IndexBuffer::FreeGPU()
{
    if (buffer)
    {
        glDeleteBuffers(1, &buffer);
        buffer = 0;
        numIndices = 0;
        indexSize = 0;

        if (boundIndexBuffer == this)
        {
            boundIndexBuffer = nullptr;
            boundIndexSize = 0;
        }
    }
}

size_t IndexBuffer::BoundIndexSize()
{
    return boundIndexSize;
}

bool IndexBuffer::Create(const void* data)
{
    if (!buffer)
        glGenBuffers(1, &buffer);

    if (!buffer)
    {
        LOGERROR("Failed to create index buffer");
        return false;
    }

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
    boundIndexBuffer = this;
    boundIndexSize = indexSize;

    glBufferData(GL_ELEMENT_ARRAY_BUFFER, numIndices * indexSize, data, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    LOGDEBUGF("Created index buffer numIndices %zu indexSize %u", numIndices, indexSize);

    return true;
}
