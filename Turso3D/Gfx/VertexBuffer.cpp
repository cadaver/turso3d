// For conditions of distribution and use, see copyright notice in License.txt

#include "GLHeaders.h"
#include "Gfx.h"
#include "VertexBuffer.h"
#include "../IO/Log.h"

#include <tracy/Tracy.hpp>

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
    attributes(0),
    pendingData(nullptr)
{
}

VertexBuffer::~VertexBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

void VertexBuffer::Register()
{
    RegisterType<VertexBuffer>();
}

bool VertexBuffer::Define(ResourceUsage usage_, size_t numVertices_, const std::vector<VertexElement>& elements_, const void* data)
{
    ZoneScoped;

    assert(Gfx::IsInitialized());

    if (!numVertices_ || !elements_.size())
    {
        LOGERROR("Can not define vertex buffer with no vertices or no elements");
        return false;
    }

    numVertices = numVertices_;
    usage = usage_;
    pendingData = nullptr;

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

    return Create(data);
}

bool VertexBuffer::SetData(size_t firstVertex, size_t numVertices_, const void* data, bool discard)
{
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

    if (buffer)
    {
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

    pendingData = nullptr;
    return true;
}

void VertexBuffer::Bind(uint32_t attributeMask)
{
    if (!buffer)
        return;

    if (pendingData)
        SetData(0, pendingDataSize, pendingData);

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

uint32_t VertexBuffer::VertexElementSize(const VertexElement& element)
{
    return elementSizes[element.type];
}

bool VertexBuffer::Create(const void* data)
{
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
