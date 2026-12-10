// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "BillboardSet.h"
#include "Material.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/GfxDefs.h"
#include "../Gfx/TextureBuffer.h"
#include "../Math/Matrix3x4.h"

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <tracy/Tracy.hpp>

static std::atomic<uint32_t> instanceMatrixCount(0);
static std::atomic<uint32_t> skinMatrixDataSize(0);
static std::atomic<uint32_t> skinInstanceCount(0);
static bool instancedSkinning = TextureBuffer::IsSupported();
static std::atomic<uint32_t> billboardCount(0);

void Batch::Sort(std::vector<Batch>& batches, bool byDistance, Matrix3x4* instanceMatrixData, uint32_t instanceWritePos, BillboardVertex* billboardVertexData, uint32_t billboardWritePos)
{
    if (!byDistance)
        std::sort(batches.begin(), batches.end(), [](const Batch& lhs, const Batch& rhs) { return lhs.sortKey < rhs.sortKey; });
    else
        std::sort(batches.begin(), batches.end(), [](const Batch& lhs, const Batch& rhs) { return lhs.distance > rhs.distance; });

    bool merged = false;

    // Merge adjacent static batches with same state into one instanced batch, as well as adjacent billboard batches with same state into one combined draw range.
    // The merged batches are removed afterward.
    for (auto it = batches.begin(); it < batches.end(); ++it)
    {
        if (it->programBits == SP_STATIC && instanceWritePos < M_MAX_UINT)
        {
            auto next = it + 1;
            uint32_t start = instanceWritePos;

            while (next != batches.end() && next->pass == it->pass && next->geometry == it->geometry && next->programBits == SP_STATIC)
            {
                if (it->programBits != SP_INSTANCED)
                {
                    instanceMatrixData[instanceWritePos++] = *(const Matrix3x4*)it->transform;
                    it->programBits = SP_INSTANCED;
                }

                instanceMatrixData[instanceWritePos++] = *(const Matrix3x4*)next->transform;
                next->pass = nullptr;
                merged = true;
                ++next;
            }

            // Finalize the conversion by writing instance count
            if (it->programBits == SP_INSTANCED)
            {
                uint32_t count = instanceWritePos - start;
                it->instanceStart = start;
                it->instanceCount = count;
                it += count - 1;
            }
        }

        if (it->programBits == SP_BILLBOARD && billboardWritePos < M_MAX_UINT)
        { 
            uint32_t start = billboardWritePos;
            billboardWritePos += it->billboardSet->WriteVertices(billboardVertexData + billboardWritePos);

            auto next = it + 1;
            while (next != batches.end() && next->programBits == SP_BILLBOARD && next->pass == it->pass)
            {
                billboardWritePos += next->billboardSet->WriteVertices(billboardVertexData + billboardWritePos);
                next->pass = nullptr;
                merged = true;
                ++next;
            }

            // 4 vertices and 6 indices per billboard
            it->drawStart = start / 4 * 6;
            it->drawCount = (billboardWritePos - start) / 4 * 6;
            it = next - 1;
        }
    }

    if (merged)
        batches.erase(std::remove_if(batches.begin(), batches.end(), [](const Batch& batch) { return batch.pass == nullptr; }), batches.end());
}

/// Remove batch groups which did not get any instances last time, otherwise only clear the instances to avoid per-frame vector reallocation.
template <class Group, class Item> static void ClearGroups(std::unordered_map<BatchGroupKey, Group, PairHash>& groups, std::vector<Item> Group::*items)
{
    for (auto it = groups.begin(); it != groups.end();)
    {
        if ((it->second.*items).empty())
            it = groups.erase(it);
        else
        {
            (it->second.*items).clear();
            it->second.minDistance = M_MAX_FLOAT;
            ++it;
        }
    }
}

template <class Group, class Item> static void MergeGroups(std::unordered_map<BatchGroupKey, Group, PairHash>& dest, const std::unordered_map<BatchGroupKey, Group, PairHash>& src, std::vector<Item> Group::*items)
{
    for (auto it = src.begin(); it != src.end(); ++it)
    {
        Group& destGroup = dest[it->first];
        (destGroup.*items).insert((destGroup.*items).end(), (it->second.*items).begin(), (it->second.*items).end());
        destGroup.minDistance = Min(destGroup.minDistance, it->second.minDistance);
    }
}

/// Create instanced batches from batch groups of one result. AddSource is called with (data pointer, dest offset, count) to queue the instance data copy.
template <class Group, class Item, class AddSource> static void CreateGroupBatchesImpl(const std::unordered_map<BatchGroupKey, Group, PairHash>& groups, std::vector<Item> Group::*items,
    uint8_t programBits, uint32_t (*allocate)(uint32_t), std::vector<Batch>& dest, AddSource addSource)
{
    for (auto it = groups.begin(); it != groups.end(); ++it)
    {
        const std::vector<Item>& groupItems = it->second.*items;
        if (groupItems.empty())
            continue;

        Batch groupBatch;
        groupBatch.pass = it->first.first;
        groupBatch.geometry = it->first.second;
        groupBatch.programBits = programBits;
        groupBatch.instanceCount = (uint32_t)groupItems.size();
        groupBatch.instanceStart = allocate(groupBatch.instanceCount);
        groupBatch.CalculateSortKey(groupBatch.pass->Parent()->SortGroup(), it->second.minDistance);

        dest.push_back(groupBatch);
        addSource(groupItems.data(), groupBatch.instanceStart, groupBatch.instanceCount);
    }
}

/// Create instanced batches from the batch groups of several results, combining same pass and geometry into one batch. AddSource is called with (result, data pointer, dest offset, count).
template <class Group, class Item, class AddSource> static void CreateCombinedGroupBatchesImpl(std::vector<MainBatchResult>& results, std::unordered_map<BatchGroupKey, Group, PairHash> BatchResult::*groupMap,
    std::vector<Item> Group::*items, uint8_t programBits, uint32_t (*allocate)(uint32_t), std::vector<Batch>& dest, AddSource addSource)
{
    static std::unordered_map<BatchGroupKey, size_t, PairHash> destIdx;
    static std::unordered_map<BatchGroupKey, uint32_t, PairHash> writePos;
    destIdx.clear();
    writePos.clear();

    // First pass: create all group batches and build total instance counts per batch
    for (auto it = results.begin(); it != results.end(); ++it)
    {
        const std::unordered_map<BatchGroupKey, Group, PairHash>& groups = (*it).*groupMap;
        for (auto gIt = groups.begin(); gIt != groups.end(); ++gIt)
        {
            const std::vector<Item>& groupItems = gIt->second.*items;
            if (groupItems.empty())
                continue;

            auto dIt = destIdx.find(gIt->first);
            if (dIt == destIdx.end())
            {
                Batch groupBatch;
                groupBatch.pass = gIt->first.first;
                groupBatch.geometry = gIt->first.second;
                groupBatch.programBits = programBits;
                groupBatch.instanceCount = (uint32_t)groupItems.size();
                groupBatch.distance = gIt->second.minDistance;

                destIdx[gIt->first] = dest.size();
                dest.push_back(groupBatch);
            }
            else
            {
                Batch& groupBatch = dest[dIt->second];
                groupBatch.instanceCount += (uint32_t)groupItems.size();
                groupBatch.distance = Min(groupBatch.distance, gIt->second.minDistance);
            }
        }
    }

    // Second pass: allocate total instance counts, calculate sort keys
    for (auto dIt = destIdx.begin(); dIt != destIdx.end(); ++dIt)
    {
        Batch& groupBatch = dest[dIt->second];
        groupBatch.instanceStart = writePos[dIt->first] = allocate(groupBatch.instanceCount);
        groupBatch.CalculateSortKey(groupBatch.pass->Parent()->SortGroup(), groupBatch.distance);
    }

    // Final pass: setup copy operations into each partial BatchResult
    for (auto it = results.begin(); it != results.end(); ++it)
    {
        const std::unordered_map<BatchGroupKey, Group, PairHash>& groups = (*it).*groupMap;
        for (auto gIt = groups.begin(); gIt != groups.end(); ++gIt)
        {
            const std::vector<Item>& groupItems = gIt->second.*items;
            if (groupItems.empty())
                continue;

            uint32_t& pos = writePos[gIt->first];
            addSource(*it, groupItems.data(), pos, (uint32_t)groupItems.size());
            pos += (uint32_t)groupItems.size();
        }
    }
}

void BatchResult::Clear()
{
    ClearGroups(opaqueBatchGroups, &StaticBatchGroup::matrices);
    ClearGroups(skinnedBatchGroups, &SkinnedBatchGroup::skinStarts);

    opaqueBatches.clear();
    groupMatrixSources.clear();
    skinMatrixSources.clear();
    skinInstanceSources.clear();
    totalGroupMatrices = 0;
    totalSkinInstances = 0;
    lastGroup = nullptr;
    lastKey = BatchGroupKey(nullptr, nullptr);
    lastSkinnedGroup = nullptr;
    lastSkinnedKey = BatchGroupKey(nullptr, nullptr);
}

void BatchResult::Merge(const BatchResult& result)
{
    skinMatrixSources.insert(skinMatrixSources.end(), result.skinMatrixSources.begin(), result.skinMatrixSources.end());
    opaqueBatches.insert(opaqueBatches.end(), result.opaqueBatches.begin(), result.opaqueBatches.end());

    MergeGroups(opaqueBatchGroups, result.opaqueBatchGroups, &StaticBatchGroup::matrices);
    MergeGroups(skinnedBatchGroups, result.skinnedBatchGroups, &SkinnedBatchGroup::skinStarts);

    totalGroupMatrices += result.totalGroupMatrices;
    totalSkinInstances += result.totalSkinInstances;
}

void BatchResult::CreateGroupBatches()
{
    CreateGroupBatchesImpl(opaqueBatchGroups, &StaticBatchGroup::matrices, SP_INSTANCED, &AllocateInstanceMatrices, opaqueBatches,
        [this](const Matrix3x4* const* matrices, uint32_t destOffset, uint32_t count)
        {
            InstanceMatrixSource src;
            src.matrices = const_cast<const Matrix3x4**>(matrices);
            src.destOffset = destOffset;
            src.count = count;
            groupMatrixSources.push_back(src);
        });

    CreateGroupBatchesImpl(skinnedBatchGroups, &SkinnedBatchGroup::skinStarts, SP_SKINNED_INSTANCED, &AllocateSkinInstances, opaqueBatches,
        [this](const uint32_t* skinStarts, uint32_t destOffset, uint32_t count)
        {
            SkinInstanceSource src;
            src.skinStarts = skinStarts;
            src.destOffset = destOffset;
            src.count = count;
            skinInstanceSources.push_back(src);
        });
}

void BatchResult::ResetPerObjectAllocations()
{
    instanceMatrixCount.store(0);
    skinMatrixDataSize.store(0);
    skinInstanceCount.store(0);
    billboardCount.store(0);
}

uint32_t BatchResult::AllocateInstanceMatrices(uint32_t count)
{
    return instanceMatrixCount.fetch_add(count);
}

uint32_t BatchResult::AllocateSkinMatrices(uint16_t byteSize)
{
    // Texture buffer skinning only needs whole matrices, while uniform buffer ranges must obey the offset alignment
    uint32_t alignment = instancedSkinning ? (uint32_t)sizeof(Matrix3x4) : uniformOffsetAlignment;
    uint32_t size = (byteSize + alignment - 1) / alignment * alignment;

    return skinMatrixDataSize.fetch_add(size);
}

uint32_t BatchResult::AllocateSkinInstances(uint32_t count)
{
    return skinInstanceCount.fetch_add(count);
}

uint32_t BatchResult::AllocateBillboards(uint32_t count)
{
    return billboardCount.fetch_add(count);
}

uint32_t BatchResult::InstanceMatrixCount()
{
    return instanceMatrixCount.load();
}

uint32_t BatchResult::SkinMatrixDataSize()
{
    return skinMatrixDataSize.load();
}

uint32_t BatchResult::SkinInstanceCount()
{
    return skinInstanceCount.load();
}

uint32_t BatchResult::BillboardCount()
{
    return billboardCount.load();
}

void BatchResult::SetInstancedSkinning(bool enable)
{
    instancedSkinning = enable && TextureBuffer::IsSupported();
}

bool BatchResult::InstancedSkinning()
{
    return instancedSkinning;
}

void MainBatchResult::CreateCombinedGroupBatches(std::vector<Batch>& dest, std::vector<MainBatchResult>& results)
{
    CreateCombinedGroupBatchesImpl(results, &BatchResult::opaqueBatchGroups, &StaticBatchGroup::matrices, SP_INSTANCED, &AllocateInstanceMatrices, dest,
        [](BatchResult& result, const Matrix3x4* const* matrices, uint32_t destOffset, uint32_t count)
        {
            InstanceMatrixSource src;
            src.matrices = const_cast<const Matrix3x4**>(matrices);
            src.destOffset = destOffset;
            src.count = count;
            result.groupMatrixSources.push_back(src);
        });

    CreateCombinedGroupBatchesImpl(results, &BatchResult::skinnedBatchGroups, &SkinnedBatchGroup::skinStarts, SP_SKINNED_INSTANCED, &AllocateSkinInstances, dest,
        [](BatchResult& result, const uint32_t* skinStarts, uint32_t destOffset, uint32_t count)
        {
            SkinInstanceSource src;
            src.skinStarts = skinStarts;
            src.destOffset = destOffset;
            src.count = count;
            result.skinInstanceSources.push_back(src);
        });
}
