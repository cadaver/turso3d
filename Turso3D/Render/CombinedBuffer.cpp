// For conditions of distribution and use, see copyright notice in License.txt

#include "CombinedBuffer.h"
#include "GeometryUtils.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../IO/Log.h"

#include <mutex>

std::map<uint32_t, std::vector<RefPtr<CombinedBuffer> > > CombinedBuffer::buffers;
std::mutex bufferMutex;

CombinedBuffer::CombinedBuffer(const std::vector<VertexElement>& elements, uint32_t key_) :
    usedVertices(0),
    usedIndices(0)
{
    vertexBuffer = new VertexBuffer();
    indexBuffer = new IndexBuffer();

    vertexBuffer->Define(USAGE_DEFAULT, COMBINEDBUFFER_VERTICES, elements);
    indexBuffer->Define(USAGE_DEFAULT, COMBINEDBUFFER_INDICES, sizeof(uint32_t));
    key = key_;
}

CombinedBuffer::~CombinedBuffer()
{
}

bool CombinedBuffer::FillVertices(uint32_t numVertices, const void* data, CombinedBufferRange* storeRange)
{
    std::lock_guard<std::mutex> lock(bufferMutex);

    if (usedVertices + numVertices > vertexBuffer->NumVertices())
        return false;

    if (storeRange)
    {
        storeRange->firstVertex = usedVertices;
        storeRange->numVertices = numVertices;
    }

    vertexBuffer->SetData(usedVertices, numVertices, data);
    usedVertices += numVertices;

    return true;
}

bool CombinedBuffer::FillIndices(uint32_t numIndices, const void* data, CombinedBufferRange* storeRange)
{
    std::lock_guard<std::mutex> lock(bufferMutex);

    if (usedIndices + numIndices > indexBuffer->NumIndices())
        return false;

    if (storeRange)
    {
        storeRange->firstIndex = usedIndices;
        storeRange->numIndices = numIndices;
    }

    indexBuffer->SetData(usedIndices, numIndices, data);
    usedIndices += numIndices;
    return true;
}

bool CombinedBuffer::FillIndices(uint32_t numIndices, const void* data, uint32_t srcIndexSize, uint32_t vertexStart, CombinedBufferRange* storeRange)
{
    if (srcIndexSize == sizeof(uint32_t) && !vertexStart)
        return FillIndices(numIndices, data, storeRange);

    AutoArrayPtr<uint32_t> newData = new uint32_t[numIndices];
    ConvertIndices(newData, sizeof(uint32_t), data, srcIndexSize, numIndices, vertexStart);

    return FillIndices(numIndices, newData, storeRange);
}

void CombinedBuffer::FreeIfUnused()
{
    assert(IsMainThread());

    // Guard new buffer allocations at the same time, but freeing accesses GPU objects and must happen on the main thread
    std::lock_guard<std::mutex> lock(bufferMutex);

    // If map contains the last reference, erase
    // Erase only this buffer, as others with the same key may still be in use
    if (Refs() == 1)
    {
        auto it = buffers.find(key);
        if (it == buffers.end())
            return;

        std::vector<RefPtr<CombinedBuffer> >& keyBuffers = it->second;
        for (auto bIt = keyBuffers.begin(); bIt != keyBuffers.end(); ++bIt)
        {
            if (*bIt == this)
            {
                // This destroys the buffer, so must be the last operation
                keyBuffers.erase(bIt);
                return;
            }
        }
    }
}

CombinedBuffer* CombinedBuffer::Allocate(const std::vector<VertexElement>& elements, uint32_t numVertices, uint32_t numIndices)
{
    uint32_t key = VertexBuffer::CalculateAttributeMask(elements);

    std::lock_guard<std::mutex> lock(bufferMutex);

    auto it = buffers.find(key);
    if (it != buffers.end())
    {
        std::vector<RefPtr<CombinedBuffer> >& keyBuffers = it->second;

        for (size_t i = 0; i < keyBuffers.size();)
        {
            CombinedBuffer* buffer = keyBuffers[i];
            // Clean up expired buffers
            if (!buffer)
            {
                keyBuffers.erase(keyBuffers.begin() + i);
                continue;
            }

            if (buffer->usedVertices + numVertices <= buffer->vertexBuffer->NumVertices() && buffer->usedIndices + numIndices <= buffer->indexBuffer->NumIndices())
                return buffer;

            ++i;
        }
    }

    // No existing buffer, make new
    LOGDEBUGF("Creating new combined buffer for attribute mask %d", key);
    CombinedBuffer* buffer = new CombinedBuffer(elements, key);

#ifdef _DEBUG
    if (it != buffers.end())
    {
        for (auto vIt = it->second.begin(); vIt != it->second.end(); ++vIt)
        {
            CombinedBuffer* prevBuffer = vIt->Get();
            LOGDEBUGF("Previous buffer use %d/%d %d/%d", prevBuffer->usedVertices, prevBuffer->vertexBuffer->NumVertices(), prevBuffer->usedIndices, prevBuffer->indexBuffer->NumIndices());
        }
    }
#endif

    buffers[key].push_back(buffer);
    return buffer;
}

void CombinedBuffer::FreeAll()
{
    assert(IsMainThread());

    std::lock_guard<std::mutex> lock(bufferMutex);
    buffers.clear();
}
