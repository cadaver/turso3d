// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/Object.h"

/// GPU uniform buffer. Not recommended for often changed data; prefer filling large buffers and binding partially.
class UniformBuffer : public RefCountedObject
{
    OBJECT(TYPEID_UNIFORMBUFFER, UniformBuffer);

public:
    UniformBuffer();
    ~UniformBuffer();

    static void Register();

    bool Define(ResourceUsage usage, size_t numBytes, const void* data = nullptr);
    /// Update data. Discard orphans the previous buffer contents to avoid GPU stalls; data outside the updated range becomes undefined.
    bool SetData(size_t offset, size_t numBytes, const void* data, bool discard = false);
    /// Set data to be uploaded from the start of the buffer on next Bind(). Safe to call outside the main thread. The data must remain valid until then. Zero byte count means the whole buffer.
    void SetPendingData(const void* data, size_t numBytes = 0) { pendingData = data; pendingDataSize = numBytes ? numBytes : size; }
    /// Bind the whole buffer. TODO: should check largest supported uniform block size.
    void Bind(uint8_t slot);
    /// Bind a range of the buffer.
    void Bind(uint8_t slot, size_t offset, size_t numBytes);
    void FreeGPU();
    
    size_t Size() const { return size; }
    ResourceUsage Usage() const { return usage; }
    bool IsDynamic() const { return usage == USAGE_DYNAMIC; }

    uint32_t GPUBuffer() const { return buffer; }

    static void Unbind(uint8_t slot);

private:
    bool Create(const void* data);

    uint32_t buffer;
    ResourceUsage usage;
    size_t size;
    const void* pendingData;
    size_t pendingDataSize;
};
