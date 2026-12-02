// For conditions of distribution and use, see copyright notice in License.txt

#include "GLHeaders.h"
#include "Gfx.h"
#include "UniformBuffer.h"
#include "../IO/Log.h"

#include <set>
#include <tracy/Tracy.hpp>

static UniformBuffer* boundUniformBuffers[MAX_CONSTANT_BUFFER_SLOTS];

UniformBuffer::UniformBuffer() :
    buffer(0),
    usage(USAGE_DEFAULT),
    size(0),
    pendingData(nullptr)
{
}

UniformBuffer::~UniformBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

void UniformBuffer::Register()
{
    RegisterType<UniformBuffer>();
}

bool UniformBuffer::Define(ResourceUsage usage_, size_t numBytes, const void* data)
{
    ZoneScoped;

    assert(Gfx::IsInitialized());

    if (!numBytes)
    {
        LOGERROR("Can not define empty uniform buffer");
        return false;
    }

    size = numBytes;
    usage = usage_;
    pendingData = nullptr;

    return Create(data);
}

bool UniformBuffer::SetData(size_t offset, size_t numBytes, const void* data, bool discard)
{
    if (!numBytes)
        return true;

    if (!data)
    {
        LOGERROR("Null source data for updating uniform buffer");
        return false;
    }
    if (offset + numBytes > size)
    {
        LOGERROR("Out of bounds range for updating uniform buffer");
        return false;
    }

    if (buffer)
    {
        glBindBuffer(GL_UNIFORM_BUFFER, buffer);

        if (numBytes == size)
            glBufferData(GL_UNIFORM_BUFFER, numBytes, data, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        else
        {
            // Orphan the old buffer storage on discard, to avoid synchronizing with GPU still using the previous data
            if (discard)
                glBufferData(GL_UNIFORM_BUFFER, size, nullptr, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glBufferSubData(GL_UNIFORM_BUFFER, offset, numBytes, data);
        }
    }

    pendingData = nullptr;
    return true;
}

void UniformBuffer::Bind(uint8_t slot)
{
    if (!buffer)
        return;

    if (pendingData)
        SetData(0, pendingDataSize, pendingData, true);

    if (boundUniformBuffers[slot] == this)
        return;

    glBindBufferRange(GL_UNIFORM_BUFFER, slot, buffer, 0, size);
    boundUniformBuffers[slot] = this;
}

void UniformBuffer::Bind(uint8_t slot, size_t offset, size_t numBytes)
{
    if (!buffer)
        return;

    if (pendingData)
        SetData(0, pendingDataSize, pendingData, true);

    if (offset % uniformOffsetAlignment)
    {
        static std::set<UniformBuffer*> warningLogged;

        if (warningLogged.find(this) == warningLogged.end())
        {
            LOGWARNINGF("Unaligned range start %zu on an uniform buffer", offset);
            warningLogged.insert(this);
        }
    }

    glBindBufferRange(GL_UNIFORM_BUFFER, slot, buffer, offset, numBytes);
    // When binding partially, do not record the binding, so that can be bound as a full buffer correctly
    boundUniformBuffers [slot] = nullptr;
}

void UniformBuffer::FreeGPU()
{
    if (buffer)
    {
        glDeleteBuffers(1, &buffer);
        buffer = 0;
        size = 0;

        for (size_t i = 0; i < MAX_CONSTANT_BUFFER_SLOTS; ++i)
        {
            if (boundUniformBuffers[i] == this)
                boundUniformBuffers[i] = nullptr;
        }
    }
}

void UniformBuffer::Unbind(uint8_t slot)
{
    if (boundUniformBuffers[slot])
    {
        glBindBufferRange(GL_UNIFORM_BUFFER, slot, 0, 0, 0);
        boundUniformBuffers[slot] = nullptr;
    }
}

bool UniformBuffer::Create(const void* data)
{
    if (!buffer)
        glGenBuffers(1, &buffer);

    if (!buffer)
    {
        LOGERROR("Failed to create uniform buffer");
        return false;
    }

    glBindBuffer(GL_UNIFORM_BUFFER, buffer);
    glBufferData(GL_UNIFORM_BUFFER, size, data, usage == USAGE_DYNAMIC ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    LOGDEBUGF("Created uniform buffer size %zu", size);

    return true;
}
