// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>

struct Matrix3x4;
class TextureBuffer;
class UniformBuffer;
class VertexBuffer;
struct BatchResult;
struct BillboardVertex;

/// Texture buffer of skin matrices for instanced skinning. Must match the number postfix of the sampler in Transform.glsl.
static const uint32_t TU_SKINMATRIXBUFFER = 13;

/// Per-frame object data shared by all Views: instance matrices, skin matrices, skin instances and billboard vertices.
/// Space is allocated threadsafely during batch collection, filled by View's tasks, and uploaded to the GPU before rendering.
namespace PerObjectData
{
    /// Reset the allocations if the data has been uploaded since the last reset, so that the first View to update in a frame starts from scratch and later Views append. Called by View.
    void BeginUpdate();
    /// Allocate instance matrices and return the start index. Threadsafe.
    uint32_t AllocateInstanceMatrices(uint32_t count);
    /// Allocate skin matrix data and return the byte offset. Allocated as bytes instead of matrices due to uniform offset alignment requirement when not using instanced skinning. Threadsafe.
    uint32_t AllocateSkinMatrices(uint16_t byteSize);
    /// Allocate skin instance data and return the start index. Threadsafe.
    uint32_t AllocateSkinInstances(uint32_t count);
    /// Allocate billboard vertices and return the start index. Threadsafe.
    uint32_t AllocateBillboards(uint32_t count);
    /// Return number of allocated instance matrices.
    uint32_t InstanceMatrixCount();
    /// Return number of allocated skin instances.
    uint32_t SkinInstanceCount();

    /// Resize the CPU-side data to the allocated sizes before it is written to. Called by View after batch collection.
    void Resize();
    /// Copy the instance matrices, skin matrices and skin instances queued in a batch result. Threadsafe for non-overlapping destination ranges.
    void Copy(const BatchResult& result);
    /// Write one skin instance. Threadsafe for non-overlapping destination indices.
    void SetSkinInstance(uint32_t index, uint32_t skinMatrixStart);
    /// Return the instance matrix data for writing during batch sorting.
    Matrix3x4* InstanceMatrices();
    /// Return the billboard vertex data for writing during batch sorting.
    BillboardVertex* BillboardVertices();
    /// Upload data written since the last upload to GPU buffers. Called by View before rendering.
    void Upload();

    VertexBuffer* InstanceVertexBuffer();
    VertexBuffer* SkinInstanceVertexBuffer();
    UniformBuffer* SkinMatrixBuffer();
    TextureBuffer* SkinMatrixTextureBuffer();

    /// Set whether to use instanced skinning (skin matrices in a texture buffer.) Not supported on WebGL2, where per-model uniform buffer ranges are always used. Change only between frames.
    void SetInstancedSkinning(bool enable);
    /// Return whether instanced skinning is in use.
    bool InstancedSkinning();
}
