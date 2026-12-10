// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/RefPtr.h"
#include "../Gfx/GfxDefs.h"

#include <map>
#include <vector>

class IndexBuffer;
class VertexBuffer;

/// Vertex and index allocation for the combined model buffers.
static const size_t COMBINEDBUFFER_VERTICES = 384 * 1024;
static const size_t COMBINEDBUFFER_INDICES = 1024 * 1024;

/// Utility structure to remember the combined buffer range used by a model for saving.
struct CombinedBufferRange
{
    CombinedBufferRange() :
        firstVertex(0),
        firstIndex(0),
        numVertices(0),
        numIndices(0)
    {
    }

    uint32_t firstVertex;
    uint32_t firstIndex;
    uint32_t numVertices;
    uint32_t numIndices;
};

/// Utility class for combining vertex and index buffers with same format from several models for optimized rendering.
class CombinedBuffer : public RefCounted
{
public:
    CombinedBuffer(const std::vector<VertexElement>& elements, uint32_t key);
    ~CombinedBuffer();

    /// Append vertices. Return false if there is not enough room.
    bool FillVertices(uint32_t numVertices, const void* data, CombinedBufferRange* storeRange = nullptr);
    /// Append indices. Return false if there is not enough room.
    bool FillIndices(uint32_t numIndices, const void* data, CombinedBufferRange* storeRange = nullptr);
    /// Append indices while converting and adding vertex delta. Original data is not modified. Return false if there is not enough room.
    bool FillIndices(uint32_t numIndices, const void* data, uint32_t srcIndexSize, uint32_t vertexStart, CombinedBufferRange* storeRange = nullptr);
    /// Remove from the shared buffer list if no models refer to this buffer anymore.
    void FreeIfUnused();

    uint32_t UsedVertices() const { return usedVertices; }
    uint32_t UsedIndices() const { return usedIndices; }
    VertexBuffer* GetVertexBuffer() const { return vertexBuffer; }
    IndexBuffer* GetIndexBuffer() const { return indexBuffer; }
    uint32_t Key() const { return key; }

    /// Return an existing buffer with the same vertex format and enough room, or create a new one.
    static CombinedBuffer* Allocate(const std::vector<VertexElement>& vertexElements, uint32_t numVertices, uint32_t numIndices);
    /// Release all shared buffers. Called on Gfx uninitialization.
    static void FreeAll();

private:
    RefPtr<VertexBuffer> vertexBuffer;
    RefPtr<IndexBuffer> indexBuffer;
    uint32_t usedVertices;
    uint32_t usedIndices;
    uint32_t key;

    static std::map<uint32_t, std::vector<RefPtr<CombinedBuffer> > > buffers;
};
