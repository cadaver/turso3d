// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/RefPtr.h"

#include <vector>

/// GPU vertex buffer.
class VertexBuffer : public RefCounted, public GfxDataTarget
{
public:
    VertexBuffer();
    ~VertexBuffer();

    /// Define buffer with vertex format and optional initial data. Element offsets are calculated automatically. Safe also from non-main thread, provided there are no concurrent updates.
    bool Define(ResourceUsage usage, size_t numVertices, const std::vector<VertexElement>& elements, const void* data = nullptr);
    /// Update vertices. Discard orphans the previous buffer contents to avoid GPU stalls; data outside the updated range becomes undefined. Safe also from non-main thread, provided there are no concurrent updates.
    bool SetData(size_t firstVertex, size_t numVertices, const void* data, bool discard = false);
    /// Bind and set up vertex attribute pointers for the attributes in the mask that the buffer has. Mask 0 only binds the buffer, for setting up instancing attributes.
    void Bind(uint32_t attributeMask);
    void FreeGPU();

    /// Finish creation / data copy operation in the main thread.
    void SetQueuedData(const QueuedGfxData& data) override;

    size_t NumVertices() const { return numVertices; }
    size_t NumElements() const { return elements.size(); }
    const std::vector<VertexElement>& Elements() const { return elements; }
    /// Return vertex size in bytes.
    uint32_t VertexSize() const { return vertexSize; }
    /// Return bitmask of vertex attributes in the buffer.
    uint32_t Attributes() const { return attributes; }
    ResourceUsage Usage() const { return usage; }
    bool IsDynamic() const { return usage == USAGE_DYNAMIC; }
    /// Store current GPU data. Buffer must be large enough. Can only be called from the main thread.
    void StoreGPUData(void* dest, size_t firstVertex, size_t numVertices) const;

    uint32_t GPUBuffer() const { return buffer; }

    /// Return bitmask of vertex attributes for a vertex format.
    static uint32_t CalculateAttributeMask(const std::vector<VertexElement>& elements);
    /// Return total size of vertex elements.
    static uint32_t CalculateVertexSize(const std::vector<VertexElement>& elements);
    /// Return size of a vertex element in bytes.
    static uint32_t VertexElementSize(const VertexElement& element);

private:
    bool Create(const void* data);

    uint32_t buffer;
    ResourceUsage usage;
    size_t numVertices;
    uint32_t vertexSize;
    uint32_t attributes;
    std::vector<VertexElement> elements;
};
