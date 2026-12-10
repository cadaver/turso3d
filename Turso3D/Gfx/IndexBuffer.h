// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/RefPtr.h"

/// GPU index buffer.
class IndexBuffer : public RefCounted, public GfxDataTarget
{
public:
    IndexBuffer();
    ~IndexBuffer();

    /// Define buffer with optional initial data. Index size must be 2 or 4 bytes. Safe also from non-main thread, provided there are no concurrent updates.
    bool Define(ResourceUsage usage, size_t numIndices, uint32_t indexSize, const void* data = nullptr);
    /// Update indices. Discard orphans the previous buffer contents to avoid GPU stalls; data outside the updated range becomes undefined. Safe also from non-main thread, provided there are no concurrent updates.
    bool SetData(size_t firstIndex, size_t numIndices, const void* data, bool discard = false);
    void Bind();
    void FreeGPU();

    /// Finish creation / data copy operation in the main thread.
    void SetQueuedData(const QueuedGfxData& data) override;

    size_t NumIndices() const { return numIndices; }
    uint32_t IndexSize() const { return indexSize; }
    ResourceUsage Usage() const { return usage; }
    bool IsDynamic() const { return usage == USAGE_DYNAMIC; }
    /// Store current GPU data. Buffer must be large enough. Can only be called from the main thread.
    void StoreGPUData(void* dest, size_t firstIndex, size_t numIndices) const;

    uint32_t GPUBuffer() const { return buffer; }

    /// Return index size of the currently bound index buffer, or 0 if none.
    static size_t BoundIndexSize();

private:
    bool Create(const void* data);

    uint32_t buffer;
    ResourceUsage usage;
    size_t numIndices;
    uint32_t indexSize;
};
