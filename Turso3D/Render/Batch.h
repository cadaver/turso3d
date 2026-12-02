// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Gfx/GfxDefs.h"
#include "../Math/BoundingBox.h"
#include "../Math/Matrix3x4.h"

#include <cassert>
#include <map>
#include <vector>

class Drawable;
class Light;
class Pass;
struct BillboardVertex;
struct Geometry;
class ShadowMap;

/// Collection of instance transforms for opaque static object rendering.
struct StaticBatchGroup
{
    StaticBatchGroup() :
        maxDistance(0.0f)
    {
    }

    std::vector<const Matrix3x4*> matrices;
    float maxDistance;
};

typedef std::pair<Pass*, Geometry*> BatchGroupKey;
typedef std::map<BatchGroupKey, StaticBatchGroup> BatchGroupMap;

/// Recorded draw call from a Drawable for scene rendering.
struct Batch
{
    Pass* pass;
    Geometry* geometry;
    /// Geometry type (SP_* constant) which selects the shader program variation.
    uint8_t programBits;
    /// Set on an instanced batch converted from adjacent static batches, which remain in the batch list after it. Rendering skips them by advancing instanceCount batches.
    bool skipInstances;

    /// Static batches use a world transform, instanced batches an instance data offset, and skinned batches a skin matrix data offset.
    union
    {
        const Matrix3x4* transform;
        uint32_t instanceStart;
        uint32_t skinMatrixStart;
    };

    /// Number of instances for instanced batches, or skin matrix data size in bytes for skinned batches.
    union
    {
        uint32_t instanceCount;
        uint16_t skinMatrixSize;
    };

    // Distance is filled when the batch is collected, and is replaced by the sort key when opaque batches are sorted
    union
    {
        uint64_t sortKey;
        float distance;
    };

    /// Calculate the opaque batch front-to-back sort key from the material sort group, the pass's max. distance (coarse front-to-back by pass) and the batch's own distance.
    void CalculateSortKey(uint8_t sortGroup, float passDistance)
    {
        uint64_t passId = ((size_t)pass >> 4) & 0xfff;
        uint64_t geomId = ((size_t)geometry >> 4) & 0xffff;
        uint64_t geomDistance = DistanceSortBits(distance);
        sortKey = ((uint64_t)(sortGroup & 0xf) << 60) | (DistanceSortBits(passDistance) << 44) | (passId << 32) | (geomDistance << 16) | geomId;
    }

    /// Return 16-bit coarse sort value for a distance. Uses the high bits of the float, which sort the same way as positive floats
    static uint64_t DistanceSortBits(float distance)
    {
        union { float f; uint32_t u; } bits;
        bits.f = distance > 0.0f ? distance : 0.0f;
        return bits.u >> 16;
    }

    /// Sort a collection of batches, and if a valid instance write pos specified, convert static batches with adjacent same state to instances.
    static void Sort(std::vector<Batch>& batches, bool byDistance, Matrix3x4* instanceVertexData, uint32_t instanceWritePos = M_MAX_UINT);
};

/// Stored instance matrix copy operation.
struct InstanceMatrixSource
{
    const Matrix3x4** matrices;
    uint32_t destOffset;
    uint32_t count;
};

/// Stored skin matrix copy operation.
struct SkinMatrixSource
{
    const Matrix3x4* matrices;
    uint32_t destOffset;
    uint16_t byteSize;
};

/// Stored billboard vertex data copy operation.
struct BillboardSource
{
    const BillboardVertex* vertexData;
    uint32_t destOffset;
    uint32_t count;
};

/// Collection of batches and object data copy operations.
struct BatchResult
{
    BatchGroupMap opaqueBatchGroups;
    std::vector<Batch> opaqueBatches;
    std::vector<InstanceMatrixSource> groupMatrixSources;
    std::vector<SkinMatrixSource> skinMatrixSources;
    std::vector<BillboardSource> billboardSources;
    uint32_t totalGroupMatrices;

    /// Find or create the static batch group for a pass and geometry. Caches the last lookup.
    StaticBatchGroup& FindStaticGroup(Pass* pass, Geometry* geometry)
    {
        BatchGroupKey key(pass, geometry);
        if (!lastGroup || key != lastKey)
        {
            lastKey = key;
            lastGroup = &opaqueBatchGroups[key];
        }
        return *lastGroup;
    }

    /// Add a grouped static opaque batch. Find the correct group beforehand with FindStaticGroup().
    void AddStaticGroupBatch(StaticBatchGroup& dest, const Matrix3x4* transform, float distance)
    {
        dest.matrices.push_back(transform);
        dest.maxDistance = Max(dest.maxDistance, distance);
        ++totalGroupMatrices;
    }

    /// Add a non-grouped opaque batch. Its distance should be filled for sorting
    void AddOpaqueBatch(const Batch& batch)
    {
        // Static opaques should go to a group directly
        assert(batch.programBits);
        opaqueBatches.push_back(batch);
    }

    /// Return distance used for sorting, when the result is used for a shadow view. Main view drawables use the camera distance they have already calculated
    float SortDistance(const Vector3& position) const
    {
        Vector3 offset = position - sortOrigin;
        return sortOrthographic ? offset.DotProduct(sortDirection) : offset.Length();
    }

    /// Set the reference for sort distances. Orthographic uses distance along the direction, otherwise distance from the origin
    void SetSortReference(const Vector3& origin, const Vector3& direction, bool orthographic)
    {
        sortOrigin = origin;
        sortDirection = direction;
        sortOrthographic = orthographic;
    }

    /// Queue skin matrices for copying to the per-object uniform buffer and return their byte offset in it.
    uint32_t AddSkinMatrices(const Matrix3x4* matrices, uint16_t byteSize)
    {
        SkinMatrixSource src;
        src.matrices = matrices;
        src.destOffset = AllocateSkinMatrices(byteSize);
        src.byteSize = byteSize;
        skinMatrixSources.push_back(src);

        return src.destOffset;
    }

    /// Queue billboard vertices (4 per billboard) for copying to the shared billboard vertex buffer and return the start vertex in it.
    uint32_t AddBillboards(const BillboardVertex* vertexData, uint32_t count)
    {
        BillboardSource src;
        src.vertexData = vertexData;
        src.destOffset = AllocateBillboards(count);
        src.count = count;
        billboardSources.push_back(src);

        return src.destOffset;
    }

    void Clear();
    /// Merge another %BatchResult.
    void Merge(const BatchResult& result);
    /// Create renderable opaque instanced batches from the static opaque batch groups.
    void CreateGroupBatches();

    /// Reset the per-frame allocators for instance, skin matrix and billboard data. Called by View.
    static void ResetPerObjectAllocations();
    /// Allocate instance matrices and return the start index. Threadsafe.
    static uint32_t AllocateInstanceMatrices(uint32_t count);
    /// Allocate skin matrix data and return the byte offset. Allocated as bytes instead of matrices due to uniform offset alignment requirement. Threadsafe.
    static uint32_t AllocateSkinMatrices(uint16_t byteSize);
    /// Allocate billboard vertices and return the start index. Threadsafe.
    static uint32_t AllocateBillboards(uint32_t count);
    static uint32_t InstanceMatrixCount();
    static uint32_t SkinMatrixDataSize();
    static uint32_t BillboardCount();

    BatchGroupKey lastKey;
    StaticBatchGroup* lastGroup;
    Vector3 sortOrigin;
    Vector3 sortDirection;
    bool sortOrthographic = false;
};

/// Main view batch / drawable collection. Adds alpha batches, lights and combined geometry bounds
struct MainBatchResult : public BatchResult
{
    std::vector<Batch> alphaBatches;
    uint32_t alphaInstanceDataSize;
    BoundingBox combinedBounds;
    BoundingBox lastCombinedBounds;
    std::vector<Light*> lights;
    ShadowMap* shadowMap;

    void Clear()
    {
        BatchResult::Clear();

        alphaInstanceDataSize = 0;
        combinedBounds.Undefine();
        alphaBatches.clear();
        lights.clear();
        shadowMap = nullptr;
    }

    void AddAlphaBatch(const Batch& batch)
    {
        alphaBatches.push_back(batch);

        if (!batch.programBits)
            ++alphaInstanceDataSize; // Assume the batch will be converted to instanced
    }

    /// Create final opaque instanced batches from the static opaque batch groups of several batch results.
    static void CreateCombinedGroupBatches(std::vector<Batch>& dest, std::vector<MainBatchResult>& src);
};
