// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "BillboardSet.h"
#include "Model.h"
#include "PerObjectData.h"
#include "../Gfx/GfxDefs.h"
#include "../Gfx/TextureBuffer.h"
#include "../Gfx/UniformBuffer.h"
#include "../Gfx/VertexBuffer.h"

#include <atomic>
#include <cstring>
#include <vector>
#include <tracy/Tracy.hpp>

namespace PerObjectData
{

static std::atomic<uint32_t> instanceMatrixCount(0);
static std::atomic<uint32_t> skinMatrixDataSize(0);
static std::atomic<uint32_t> skinInstanceCount(0);
static std::atomic<uint32_t> billboardCount(0);
static bool instancedSkinning = TextureBuffer::IsSupported();
static bool uploaded = false;
// Element counts (byte size for skin matrices) written since the last upload. Zero if nothing to upload
static size_t dirtyInstanceMatrices = 0;
static size_t dirtySkinMatrixBytes = 0;
static size_t dirtySkinInstances = 0;
static size_t dirtyBillboards = 0;

static std::vector<Matrix3x4> instanceMatrixData;
static std::vector<uint8_t> skinMatrixData;
static std::vector<Vector4> skinInstanceData;
static std::vector<BillboardVertex> billboardData;

static AutoPtr<VertexBuffer> instanceVertexBuffer;
static AutoPtr<UniformBuffer> skinMatrixBuffer;
static RefPtr<TextureBuffer> skinMatrixTextureBuffer;
static AutoPtr<VertexBuffer> skinInstanceVertexBuffer;

/// Upload instance data to a vertex buffer, redefining it larger if necessary.
template <class T> static void UploadInstanceData(AutoPtr<VertexBuffer>& buffer, const std::vector<T>& data, size_t count, const std::vector<VertexElement>& elements)
{
    if (!buffer)
        buffer = new VertexBuffer();

    if (buffer->NumVertices() < count)
        buffer->Define(USAGE_DYNAMIC, count, elements, data.data());
    else
        buffer->SetData(0, count, data.data(), true);
}

void BeginUpdate()
{
    if (!uploaded)
        return;

    instanceMatrixCount.store(0);
    skinMatrixDataSize.store(0);
    skinInstanceCount.store(0);
    billboardCount.store(0);
    uploaded = false;
}

uint32_t AllocateInstanceMatrices(uint32_t count)
{
    return instanceMatrixCount.fetch_add(count);
}

uint32_t AllocateSkinMatrices(uint16_t byteSize)
{
    // Texture buffer skinning only needs whole matrices, while uniform buffer ranges must obey the offset alignment
    uint32_t alignment = instancedSkinning ? (uint32_t)sizeof(Matrix3x4) : uniformOffsetAlignment;
    uint32_t size = (byteSize + alignment - 1) / alignment * alignment;

    return skinMatrixDataSize.fetch_add(size);
}

uint32_t AllocateSkinInstances(uint32_t count)
{
    return skinInstanceCount.fetch_add(count);
}

uint32_t AllocateBillboards(uint32_t count)
{
    return billboardCount.fetch_add(count);
}

uint32_t InstanceMatrixCount()
{
    return instanceMatrixCount.load();
}

uint32_t SkinInstanceCount()
{
    return skinInstanceCount.load();
}

void Resize()
{
    ZoneScoped;

    // Vectors only grow, so that a View appending to the data of a previous View in the same frame does not reallocate needlessly
    dirtyInstanceMatrices = instanceMatrixCount.load();
    dirtySkinMatrixBytes = skinMatrixDataSize.load();
    dirtySkinInstances = skinInstanceCount.load();
    dirtyBillboards = billboardCount.load();

    if (instanceMatrixData.size() < dirtyInstanceMatrices)
        instanceMatrixData.resize(dirtyInstanceMatrices);
    // Extra room in the skin matrix buffer to ensure WebGL2 does not fail draw call validation for the last model due to unbound range
    if (skinMatrixData.size() < dirtySkinMatrixBytes + MAX_BONES * sizeof(Matrix3x4))
        skinMatrixData.resize(dirtySkinMatrixBytes + MAX_BONES * sizeof(Matrix3x4));
    if (skinInstanceData.size() < dirtySkinInstances)
        skinInstanceData.resize(dirtySkinInstances);
    if (billboardData.size() < dirtyBillboards)
        billboardData.resize(dirtyBillboards);
}

void Copy(const BatchResult& result)
{
    ZoneScoped;

    for (auto it = result.groupMatrixSources.begin(); it != result.groupMatrixSources.end(); ++it)
    {
        Matrix3x4* dest = &instanceMatrixData[it->destOffset];
        for (uint32_t i = 0; i < it->count; ++i)
            dest[i] = *it->matrices[i];
    }

    for (auto it = result.skinMatrixSources.begin(); it != result.skinMatrixSources.end(); ++it)
        memcpy(skinMatrixData.data() + it->destOffset, it->matrices, it->byteSize);

    for (auto it = result.skinInstanceSources.begin(); it != result.skinInstanceSources.end(); ++it)
    {
        Vector4* dest = &skinInstanceData[it->destOffset];
        for (uint32_t i = 0; i < it->count; ++i)
            dest[i] = Vector4((float)it->skinStarts[i], 0.0f, 0.0f, 0.0f);
    }
}

void SetSkinInstance(uint32_t index, uint32_t skinMatrixStart)
{
    skinInstanceData[index] = Vector4((float)skinMatrixStart, 0.0f, 0.0f, 0.0f);
}

Matrix3x4* InstanceMatrices()
{
    return instanceMatrixData.data();
}

BillboardVertex* BillboardVertices()
{
    return billboardData.data();
}

void Upload()
{
    ZoneScoped;

    if (dirtyInstanceMatrices)
    {
        static const std::vector<VertexElement> elements {
            VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 3),
            VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 4),
            VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 5)
        };

        UploadInstanceData(instanceVertexBuffer, instanceMatrixData, dirtyInstanceMatrices, elements);
        dirtyInstanceMatrices = 0;
    }

    if (dirtySkinMatrixBytes)
    {
        if (instancedSkinning)
        {
            // Texture buffer for instanced skinning: no padding needed at the end, as there is no fixed-size range binding
            if (!skinMatrixTextureBuffer)
                skinMatrixTextureBuffer = new TextureBuffer();

            skinMatrixTextureBuffer->SetData(skinMatrixData.data(), dirtySkinMatrixBytes);
        }
        else
        {
            if (!skinMatrixBuffer)
                skinMatrixBuffer = new UniformBuffer();

            // Include the padding at the end, see Resize()
            size_t numBytes = dirtySkinMatrixBytes + MAX_BONES * sizeof(Matrix3x4);
            if (skinMatrixBuffer->Size() < numBytes)
                skinMatrixBuffer->Define(USAGE_DYNAMIC, numBytes, skinMatrixData.data());
            else
                skinMatrixBuffer->SetData(0, numBytes, skinMatrixData.data(), true);
        }

        dirtySkinMatrixBytes = 0;
    }

    if (dirtySkinInstances)
    {
        static const std::vector<VertexElement> elements {
            VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 3)
        };

        UploadInstanceData(skinInstanceVertexBuffer, skinInstanceData, dirtySkinInstances, elements);
        dirtySkinInstances = 0;
    }

    if (dirtyBillboards)
    {
        BillboardSet::UploadVertices(billboardData.data(), dirtyBillboards);
        dirtyBillboards = 0;
    }

    uploaded = true;
}

VertexBuffer* InstanceVertexBuffer()
{
    return instanceVertexBuffer;
}

VertexBuffer* SkinInstanceVertexBuffer()
{
    return skinInstanceVertexBuffer;
}

UniformBuffer* SkinMatrixBuffer()
{
    return skinMatrixBuffer;
}

TextureBuffer* SkinMatrixTextureBuffer()
{
    return skinMatrixTextureBuffer;
}

void SetInstancedSkinning(bool enable)
{
    instancedSkinning = enable && TextureBuffer::IsSupported();
}

bool InstancedSkinning()
{
    return instancedSkinning;
}

}
