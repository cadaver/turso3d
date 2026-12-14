// For conditions of distribution and use, see copyright notice in License.txt

#include "GLHeaders.h"
#include "Gfx.h"
#include "VertexBuffer.h"
#include "../Base/ThreadUtils.h"
#include "../IO/Log.h"

#include <tracy/Tracy.hpp>
#include <cstring>

static uint32_t boundAttributes = 0;
static VertexBuffer* boundVertexBuffer = nullptr;
static VertexBuffer* boundVertexAttribSource = nullptr;

static const uint32_t baseAttributeIndex[] = 
{
    0,
    1,
    2,
    3,
    4,
    10,
    11
};

static const uint32_t elementGLSizes[] =
{
    1,
    1,
    2,
    3,
    4,
    4
};

static const uint32_t elementGLTypes[] =
{
    GL_INT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_UNSIGNED_BYTE,
};

VertexBuffer::VertexBuffer() :
    buffer(0),
    usage(USAGE_DEFAULT),
    numVertices(0),
    vertexSize(0),
    attributes(0)
{
}

VertexBuffer::~VertexBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

bool VertexBuffer::Define(ResourceUsage usage_, size_t numVertices_, const std::vector<VertexElement>& elements_, const void* data)
{
    ZoneScoped;

    if (!numVertices_ || !elements_.size())
    {
        LOGERROR("Can not define vertex buffer with no vertices or no elements");
        return false;
    }

    numVertices = numVertices_;
    usage = usage_;

    // Determine offset of elements and the vertex size
    vertexSize = 0;
    elements.resize(elements_.size());
    for (uint32_t i = 0; i < elements.size(); ++i)
    {
        elements[i] = elements_[i];
        elements[i].offset = vertexSize;
        vertexSize += VertexElementSize(elements[i]);
    }

    attributes = CalculateAttributeMask(elements);

    // Allow non-main thread operation for resource loading
    if (IsMainThread())
        return Create(data);
    else
    {
        if (data)
        {
            QueuedGfxData gfxData;
            gfxData.start = 0;
            gfxData.count = numVertices;
            gfxData.data = new uint8_t[numVertices * vertexSize];
            memcpy(gfxData.data, data, numVertices * vertexSize);
            QueueData(gfxData);
        }
        return true;
    }
}

bool VertexBuffer::SetData(size_t firstVertex, size_t numVertices_, const void* data, bool discard)
{
    ZoneScoped;

    if (!data)
    {
        LOGERROR("Null source data for updating vertex buffer");
        return false;
    }
    if (firstVertex + numVertices_ > numVertices)
    {
        LOGERROR("Out of bounds range for updating vertex buffer");
        return false;
    }

    if (!IsMainThread())
    {
        QueuedGfxData gfxData;
        gfxData.start = firstVertex;
        gfxData.count = numVertices_;
        gfxData.data = new uint8_t[numVertices_ * vertexSize];
        memcpy(gfxData.data, data, numVertices_ * vertexSize);
        QueueData(gfxData);
        return true;
    }

    if (buffer)
    {
        assert(IsMainThread());

        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        boundVertexBuffer = this;

        if (numVertices_ == numVertices)
            glBufferData(GL_ARRAY_BUFFER, numVertices * vertexSize, data, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        else if (discard)
        {
            glBufferData(GL_ARRAY_BUFFER, numVertices * vertexSize, nullptr, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glBufferSubData(GL_ARRAY_BUFFER, firstVertex * vertexSize, numVertices_ * vertexSize, data);
        }
        else
            glBufferSubData(GL_ARRAY_BUFFER, firstVertex * vertexSize, numVertices_ * vertexSize, data);
    }

    return true;
}

void VertexBuffer::Bind(uint32_t attributeMask)
{
    // Finish data copies early if needed now
    if (HasQueuedData())
        Gfx::FlushQueuedData(this);

    if (!buffer)
        return;

    // Special case attributeMask 0 used when binding for instancing
    if (!attributeMask)
    {
        if (boundVertexBuffer != this)
        {
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            boundVertexBuffer = this;
        }
        return;
    }

    // Do not attempt to bind elements the current vertex buffer doesn't have
    attributeMask &= attributes;

    // If attributes already bound from this buffer, no-op
    if (attributeMask == boundAttributes && boundVertexAttribSource == this)
        return;

    if (boundVertexBuffer != this)
    {
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        boundVertexBuffer = this;
    }

    uint32_t usedAttributes = 0;

    for (uint32_t i = 0; i < elements.size(); ++i)
    {
        const VertexElement& element = elements[i];

        uint32_t attributeIdx = baseAttributeIndex[element.semantic] + element.index;
        uint32_t attributeBit = 1 << attributeIdx;
        if (!(attributeMask & attributeBit))
            continue;

        if (!(boundAttributes & attributeBit))
            glEnableVertexAttribArray(attributeIdx);

        glVertexAttribPointer(attributeIdx, elementGLSizes[element.type], elementGLTypes[element.type], element.semantic == SEM_COLOR ? GL_TRUE : GL_FALSE, 
            (GLsizei)vertexSize, (const void*)(size_t)element.offset);

        usedAttributes |= attributeBit;
    }

    uint32_t disableAttributes = boundAttributes & (~usedAttributes);
    uint32_t disableIdx = 0;

    while (disableAttributes)
    {
        if (disableAttributes & 1)
            glDisableVertexAttribArray(disableIdx);
        disableAttributes >>= 1;
        ++disableIdx;
    }

    boundAttributes = usedAttributes;
    boundVertexBuffer = this;
    boundVertexAttribSource = this;
}

void VertexBuffer::FreeGPU()
{
    if (buffer)
    {
        assert(IsMainThread());

        glDeleteBuffers(1, &buffer);
        buffer = 0;
        vertexSize = 0;
        numVertices = 0;
        attributes = 0;

        if (boundVertexBuffer == this)
            boundVertexBuffer = nullptr;
        if (boundVertexAttribSource == this)
            boundVertexAttribSource = nullptr;
    }
}

void VertexBuffer::SetQueuedData(const QueuedGfxData& data)
{
    if (!buffer)
    {
        if (data.count == numVertices)
        {
            Create(data.data);
            return;
        }
        else
            Create(nullptr);
    }

    SetData(data.start, data.count, data.data);
}

void VertexBuffer::StoreGPUData(void* dest, size_t firstVertex, size_t numVertices_) const
{
    ZoneScoped;

#ifndef GL_ES_VERSION_3_0
    assert(IsMainThread());

    if (buffer)
    {
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        boundVertexBuffer = const_cast<VertexBuffer*>(this);
        glGetBufferSubData(GL_ARRAY_BUFFER, firstVertex * vertexSize, numVertices_ * vertexSize, dest);
    }
#else
    LOGERROR("StoreGPUData is not supported on WebGL2");
#endif
}

uint32_t VertexBuffer::CalculateAttributeMask(const std::vector<VertexElement>& elements)
{
    uint32_t attributes = 0;

    for (uint32_t i = 0; i < elements.size(); ++i)
    {
        uint32_t attributeIdx = baseAttributeIndex[elements[i].semantic] + elements[i].index;
        uint32_t attributeBit = 1 << attributeIdx;
        attributes |= attributeBit;
    }

    return attributes;
}

uint32_t VertexBuffer::CalculateVertexSize(const std::vector<VertexElement>& elements)
{
    uint32_t vertexSize = 0;

    for (uint32_t i = 0; i < elements.size(); ++i)
        vertexSize += elementSizes[elements[i].type];

    return vertexSize;
}

uint32_t VertexBuffer::VertexElementSize(const VertexElement& element)
{
    return elementSizes[element.type];
}

bool VertexBuffer::Create(const void* data)
{
    assert(Gfx::IsInitialized());
    assert(IsMainThread());

    if (!buffer)
        glGenBuffers(1, &buffer);

    if (!buffer)
    {
        LOGERROR("Failed to create vertex buffer");
        return false;
    }

    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    boundVertexBuffer = this;

    glBufferData(GL_ARRAY_BUFFER, numVertices * vertexSize, data, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    LOGDEBUGF("Created vertex buffer numVertices %zu vertexSize %u", numVertices, vertexSize);

    if (boundVertexAttribSource == this)
        boundVertexAttribSource = nullptr;

    return true;
}
