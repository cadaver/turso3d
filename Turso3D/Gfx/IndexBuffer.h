// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/Object.h"

/// GPU index buffer.
class IndexBuffer : public RefCountedObject
{
    OBJECT(TYPEID_INDEXBUFFER, IndexBuffer);

public:
    IndexBuffer();
    ~IndexBuffer();

    static void Register();

    /// Define buffer with optional initial data. Index size must be 2 or 4 bytes.
    bool Define(ResourceUsage usage, size_t numIndices, uint32_t indexSize, const void* data = nullptr);
    /// Update indices. Discard orphans the previous buffer contents to avoid GPU stalls; data outside the updated range becomes undefined.
    bool SetData(size_t firstIndex, size_t numIndices, const void* data, bool discard = false);
    /// Set data to be uploaded from the start of the buffer on next Bind(). Safe to call outside the main thread. The data must remain valid until then. Zero index count means the whole buffer.
    void SetPendingData(const void* data, size_t numIndices_ = 0) { pendingData = data; pendingDataSize = numIndices_ ? numIndices_ : numIndices; }
    void Bind();
    void FreeGPU();

    size_t NumIndices() const { return numIndices; }
    uint32_t IndexSize() const { return indexSize; }
    ResourceUsage Usage() const { return usage; }
    bool IsDynamic() const { return usage == USAGE_DYNAMIC; }

    uint32_t GPUBuffer() const { return buffer; }

    /// Return index size of the currently bound index buffer, or 0 if none.
    static size_t BoundIndexSize();

private:
    bool Create(const void* data);

    uint32_t buffer;
    ResourceUsage usage;
    size_t numIndices;
    uint32_t indexSize;
    const void* pendingData;
    size_t pendingDataSize;
};
