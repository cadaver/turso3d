// For conditions of distribution and use, see copyright notice in License.txt

#include "Gfx.h"
#include "GLHeaders.h"
#include "IndexBuffer.h"
#include "../Base/ThreadUtils.h"
#include "../IO/Log.h"

#include <tracy/Tracy.hpp>
#include <cstring>

static IndexBuffer* boundIndexBuffer = nullptr;
static size_t boundIndexSize = 0;

IndexBuffer::IndexBuffer() :
    buffer(0),
    usage(USAGE_DEFAULT),
    numIndices(0),
    indexSize(0)
{
}

IndexBuffer::~IndexBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

bool IndexBuffer::Define(ResourceUsage usage_, size_t numIndices_, uint32_t indexSize_, const void* data)
{
    ZoneScoped;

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

    // Allow non-main thread operation for resource loading
    if (IsMainThread())
        return Create(data);
    else
    {
        if (data)
        {
            QueuedGfxData gfxData;
            gfxData.start = 0;
            gfxData.count = numIndices;
            gfxData.data = new uint8_t[numIndices * indexSize];
            memcpy(gfxData.data, data, numIndices * indexSize);
            QueueData(gfxData);
        }
        return true;
    }
}

bool IndexBuffer::SetData(size_t firstIndex, size_t numIndices_, const void* data, bool discard)
{
    ZoneScoped;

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

    if (!IsMainThread())
    {
        QueuedGfxData gfxData;
        gfxData.start = firstIndex;
        gfxData.count = numIndices_;
        gfxData.data = new uint8_t[numIndices_ * indexSize];
        memcpy(gfxData.data, data, numIndices_ * indexSize);
        QueueData(gfxData);
        return true;
    }

    if (buffer)
    {
        assert(IsMainThread());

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

    return true;
}

void IndexBuffer::Bind()
{
    // Finish data copies early if needed now
    if (HasQueuedData())
        Gfx::FlushQueuedData(this);

    if (!buffer)
        return;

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
        assert(IsMainThread());
        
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

void IndexBuffer::SetQueuedData(const QueuedGfxData& data)
{
    if (!buffer)
    {
        if (data.count == numIndices)
        {
            Create(data.data);
            return;
        }
        else
            Create(nullptr);
    }

    SetData(data.start, data.count, data.data);
}

void IndexBuffer::StoreGPUData(void* dest, size_t firstIndex, size_t numIndices_) const
{
    ZoneScoped;

#ifndef GL_ES_VERSION_3_0
    assert(IsMainThread());

    if (buffer)
    {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
        boundIndexBuffer = const_cast<IndexBuffer*>(this);
        boundIndexSize = indexSize;
        glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, firstIndex * indexSize, numIndices_ * indexSize, dest);
    }
#else
    LOGERROR("StoreGPUData is not supported on WebGL2");
#endif
}

size_t IndexBuffer::BoundIndexSize()
{
    return boundIndexSize;
}

bool IndexBuffer::Create(const void* data)
{
    assert(Gfx::IsInitialized());
    assert(IsMainThread());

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
