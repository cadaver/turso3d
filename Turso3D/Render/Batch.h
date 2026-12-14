// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Gfx/GfxDefs.h"
#include "../Math/BoundingBox.h"
#include "../Math/Matrix3x4.h"

#include <cassert>
#include <vector>
#include <unordered_map>

class BillboardSet;
class Drawable;
class Light;
class Pass;
struct BillboardVertex;
struct Geometry;
struct ShadowMap;

/// Collection of instance transforms for opaque static object rendering.
struct StaticBatchGroup
{
    StaticBatchGroup() :
        minDistance(M_MAX_FLOAT)
    {
    }

    std::vector<const Matrix3x4*> matrices;
    float minDistance;
};

/// Collection of skin matrix start indices for instanced skinned rendering.
struct SkinnedBatchGroup
{
    SkinnedBatchGroup() :
        minDistance(M_MAX_FLOAT)
    {
    }

    std::vector<uint32_t> skinStarts;
    float minDistance;
};

typedef std::pair<Pass*, Geometry*> BatchGroupKey;

/// Helper struct for using a pair as a key in unordered_map.
struct PairHash
{
    template <class T1, class T2>
    std::size_t operator () (const std::pair<T1, T2>& p) const 
    {
        auto h1 = std::hash<T1>{}(p.first);
        auto h2 = std::hash<T2>{}(p.second);
        return h1 ^ h2;
    }
};

typedef std::unordered_map<BatchGroupKey, StaticBatchGroup, PairHash> BatchGroupMap;
typedef std::unordered_map<BatchGroupKey, SkinnedBatchGroup, PairHash> SkinnedBatchGroupMap;

/// Recorded draw call from a Drawable for scene rendering.
struct Batch
{
    Pass* pass;
    Geometry* geometry;
    /// Geometry type (SP_* constant) which selects the shader program variation.
    uint8_t programBits;

    /// Static batches use a world transform, instanced batches an instance data offset, and skinned batches a skin matrix data offset.
    /// Skinned instanced batches use an offset into the skin instance data. When collecting a non-grouped skinned instanced (alpha) batch, it holds the skin matrix start index until converted.
    /// Billboard batches hold the source billboard set until sorted, after which they hold the first index in the shared billboard index buffer.
    union
    {
        const Matrix3x4* transform;
        const BillboardSet* billboardSet;
        uint32_t instanceStart;
        uint32_t skinMatrixStart;
        uint32_t drawStart;
    };

    /// Number of instances for instanced batches, skin matrix data size in bytes for skinned batches, or number of indices for sorted billboard batches.
    union
    {
        uint32_t instanceCount;
        uint16_t skinMatrixSize;
        uint32_t drawCount;
    };

    /// Sort key for opaque batches, distance for alpha batches' back-to-front sorting.
    union
    {
        uint64_t sortKey;
        float distance;
    };

    /// Calculate the opaque batch sort key from (most to least significant) sort group, coarse depth from farclip scaled distance, shader, pass/material and geometry.
    void CalculateSortKey(uint8_t sortGroup, float scaledDistance)
    {
        uint64_t passId = ((size_t)pass >> 4) & 0xffff;
        uint64_t geomId = ((size_t)geometry >> 4) & 0xffff;
        uint8_t depthBucket = (uint8_t)(scaledDistance * 15.0f);
        // depthBucket is not clamped, so leave bits before the sortGroup
        sortKey = ((uint64_t)sortGroup << 48) | ((uint64_t)depthBucket << 35) | ((uint64_t)programBits << 32) | (passId << 16) | geomId;
    }

    /// Sort a collection of batches, and if a valid instance write pos specified, convert static batches with adjacent same state to instances.
    /// If a valid billboard write pos specified, write billboard vertices in sort order and merge adjacent billboard batches with the same pass into one draw.
    static void Sort(std::vector<Batch>& batches, bool byDistance, Matrix3x4* instanceVertexData, uint32_t instanceWritePos = M_MAX_UINT, BillboardVertex* billboardVertexData = nullptr, uint32_t billboardWritePos = M_MAX_UINT);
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

/// Stored skin instance data (skin matrix start index per instance) copy operation.
struct SkinInstanceSource
{
    const uint32_t* skinStarts;
    uint32_t destOffset;
    uint32_t count;
};

/// Collection of batches and object data copy operations.
struct BatchResult
{
    BatchGroupMap opaqueBatchGroups;
    SkinnedBatchGroupMap skinnedBatchGroups;
    std::vector<Batch> opaqueBatches;
    std::vector<InstanceMatrixSource> groupMatrixSources;
    std::vector<SkinMatrixSource> skinMatrixSources;
    std::vector<SkinInstanceSource> skinInstanceSources;
    uint32_t totalGroupMatrices;
    uint32_t totalSkinInstances;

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
    void AddStaticGroupBatch(StaticBatchGroup& dest, const Matrix3x4* transform, float scaledDistance)
    {
        dest.matrices.push_back(transform);
        dest.minDistance = Min(dest.minDistance, scaledDistance);
        ++totalGroupMatrices;
    }

    /// Find or create the skinned instanced batch group for a pass and geometry. Caches the last lookup.
    SkinnedBatchGroup& FindSkinnedGroup(Pass* pass, Geometry* geometry)
    {
        BatchGroupKey key(pass, geometry);
        if (!lastSkinnedGroup || key != lastSkinnedKey)
        {
            lastSkinnedKey = key;
            lastSkinnedGroup = &skinnedBatchGroups[key];
        }
        return *lastSkinnedGroup;
    }

    /// Add a skinned instanced batch (opaque or shadow) to a group. The skin start is the index of the model's first matrix in the skin matrix data.
    void AddSkinnedGroupBatch(SkinnedBatchGroup& dest, uint32_t skinStart, float scaledDistance)
    {
        dest.skinStarts.push_back(skinStart);
        dest.minDistance = Min(dest.minDistance, scaledDistance);
        ++totalSkinInstances;
    }

    /// Add a non-grouped opaque batch. Its distance should be filled for sorting.
    void AddOpaqueBatch(const Batch& batch)
    {
        opaqueBatches.push_back(batch);
    }

    /// Return distance used for sorting, when the result is used for a shadow view. Main view drawables use the camera distance they have already calculated. The returned value has to be scaled with shadow camera's far clip for correct depth bucketing.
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

    void Clear();
    /// Merge another %BatchResult.
    void Merge(const BatchResult& result);
    /// Create renderable instanced batches from the static opaque and skinned batch groups.
    void CreateGroupBatches();

    /// Reset the per-frame allocators for instance, skin matrix and billboard data. Called by View.
    static void ResetPerObjectAllocations();
    /// Allocate instance matrices and return the start index. Threadsafe.
    static uint32_t AllocateInstanceMatrices(uint32_t count);
    /// Allocate skin matrix data and return the byte offset. Allocated as bytes instead of matrices due to uniform offset alignment requirement when not using instanced skinning. Threadsafe.
    static uint32_t AllocateSkinMatrices(uint16_t byteSize);
    /// Allocate skin instance data and return the start index. Threadsafe.
    static uint32_t AllocateSkinInstances(uint32_t count);
    /// Allocate billboard vertices and return the start index. Called by View after batch collection. Threadsafe.
    static uint32_t AllocateBillboards(uint32_t count);
    static uint32_t InstanceMatrixCount();
    static uint32_t SkinMatrixDataSize();
    static uint32_t SkinInstanceCount();
    static uint32_t BillboardCount();

    /// Set whether to use instanced skinning (skin matrices in a texture buffer.) Not supported on WebGL2, where per-model uniform buffer ranges are always used. Change only between frames.
    static void SetInstancedSkinning(bool enable);
    /// Return whether instanced skinning is in use.
    static bool InstancedSkinning();

    BatchGroupKey lastKey;
    StaticBatchGroup* lastGroup;
    BatchGroupKey lastSkinnedKey;
    SkinnedBatchGroup* lastSkinnedGroup;
    Vector3 sortOrigin;
    Vector3 sortDirection;
    bool sortOrthographic = false;
};

/// Main view batch / drawable collection. Adds alpha batches, lights and combined geometry bounds
struct MainBatchResult : public BatchResult
{
    std::vector<Batch> alphaBatches;
    uint32_t alphaInstanceDataSize;
    uint32_t alphaSkinInstances;
    /// Billboard vertices of opaque and alpha batches, to be allocated by View for writing during sort.
    uint32_t opaqueBillboardVertices;
    uint32_t alphaBillboardVertices;
    /// World space bounding boxes of the directional light cascade split frustums, used to clip the visible geometry bounds. Undefined if not in use. Set by View.
    BoundingBox cascadeClipBounds[2];
    /// Visible geometry bounds clipped to each cascade's clip bounds.
    BoundingBox receiverBounds[2];
    /// Last frame's combined clipped visible geometry bounds for focusing directional light shadows. Set by View.
    BoundingBox lastReceiverBounds[2];
    /// Whether the last frame's bounds are valid. If not, directional light shadows are not focused.
    bool lastReceiverBoundsValid;
    std::vector<Light*> lights;
    ShadowMap* shadowMap;

    void Clear()
    {
        BatchResult::Clear();

        alphaInstanceDataSize = 0;
        alphaSkinInstances = 0;
        opaqueBillboardVertices = 0;
        alphaBillboardVertices = 0;
        receiverBounds[0].Undefine();
        receiverBounds[1].Undefine();
        alphaBatches.clear();
        lights.clear();
        shadowMap = nullptr;
    }

    /// Merge a visible drawable's world bounds to the receiver bounds of each cascade it overlaps. Clipping to the cascades keeps the bounds tight, and makes them change continuously as drawables move out of view.
    void MergeReceiverBounds(const BoundingBox& worldBounds)
    {
        // Early-out if no shadow rendering
        if (!shadowMap)
            return;

        for (size_t i = 0; i < 2; ++i)
        {
            const BoundingBox& clip = cascadeClipBounds[i];
            if (worldBounds.max.x < clip.min.x || worldBounds.min.x > clip.max.x || worldBounds.max.y < clip.min.y || worldBounds.min.y > clip.max.y ||
                worldBounds.max.z < clip.min.z || worldBounds.min.z > clip.max.z)
                continue;

            BoundingBox clipped(worldBounds);
            clipped.Clip(clip);
            receiverBounds[i].Merge(clipped);
        }
    }

    void AddAlphaBatch(const Batch& batch)
    {
        alphaBatches.push_back(batch);

        if (batch.programBits == SP_STATIC)
            ++alphaInstanceDataSize; // Assume the batch will be converted to instanced
        else if (batch.programBits == SP_SKINNED_INSTANCED)
            ++alphaSkinInstances; // Will be converted to a single instance by View
    }

    /// Create final opaque instanced batches from the static opaque batch groups of several batch results.
    static void CreateCombinedGroupBatches(std::vector<Batch>& dest, std::vector<MainBatchResult>& src);
};
