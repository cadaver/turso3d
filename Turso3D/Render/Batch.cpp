// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "Material.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/GfxDefs.h"
#include "../Math/Matrix3x4.h"

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <tracy/Tracy.hpp>

static std::atomic<uint32_t> instanceMatrixCount(0);
static std::atomic<uint32_t> skinMatrixDataSize(0);
static std::atomic<uint32_t> billboardCount(0);

void Batch::Sort(std::vector<Batch>& batches, bool byDistance, Matrix3x4* instanceMatrixData, uint32_t instanceWritePos)
{
    if (!byDistance)
    {
        // Find the max. distance of each pass, then replace the distances with sort keys
        static thread_local std::unordered_map<Pass*, float> passDistances;
        passDistances.clear();

        for (auto it = batches.begin(); it != batches.end(); ++it)
        {
            auto pIt = passDistances.find(it->pass);
            if (pIt == passDistances.end())
                passDistances[it->pass] = it->distance;
            else
                pIt->second = Max(pIt->second, it->distance);
        }

        for (auto it = batches.begin(); it != batches.end(); ++it)
            it->CalculateSortKey(it->pass->Parent()->SortGroup(), passDistances[it->pass]);

        std::sort(batches.begin(), batches.end(), [](const Batch& lhs, const Batch& rhs) { return lhs.sortKey < rhs.sortKey; });
    }
    else
        std::sort(batches.begin(), batches.end(), [](const Batch& lhs, const Batch& rhs) { return lhs.distance > rhs.distance; });

    for (auto it = batches.begin(); it < batches.end(); ++it)
    {
        if (it->programBits || instanceWritePos == M_MAX_UINT)
            continue;

        // Always convert static batches to instances to avoid extra shader variation compile when a 1-sized instance would be rendered as static instead
        uint32_t start = instanceWritePos;
        auto next = it + 1;
        it->programBits = SP_INSTANCED;
        instanceMatrixData[instanceWritePos++] = *(const Matrix3x4*)it->transform;

        while (next != batches.end() && next->pass == it->pass && next->geometry == it->geometry && !next->programBits)
        {
            instanceMatrixData[instanceWritePos++] = *(const Matrix3x4*)next->transform;
            ++next;
        }

        // Finalize the conversion by writing instance count
        uint32_t count = instanceWritePos - start;
        it->skipInstances = true; // Should skip the converted batches
        it->instanceStart = start;
        it->instanceCount = count;
        it += count - 1;
    }
}

void BatchResult::Clear()
{
    // Remove batch groups which did not get any matrices last time, otherwise only clear matrices to avoid per-frame vector reallocation
    for (auto it = opaqueBatchGroups.begin(); it != opaqueBatchGroups.end();)
    {
        if (it->second.matrices.empty())
            it = opaqueBatchGroups.erase(it);
        else
        {
            it->second.matrices.clear();
            it->second.maxDistance = 0.0f;
            ++it;
        }
    }

    opaqueBatches.clear();
    groupMatrixSources.clear();
    skinMatrixSources.clear();
    billboardSources.clear();
    totalGroupMatrices = 0;
    lastGroup = nullptr;
    lastKey = BatchGroupKey(nullptr, nullptr);
}

void BatchResult::Merge(const BatchResult& result)
{
    skinMatrixSources.insert(skinMatrixSources.end(), result.skinMatrixSources.begin(), result.skinMatrixSources.end());
    opaqueBatches.insert(opaqueBatches.end(), result.opaqueBatches.begin(), result.opaqueBatches.end());

    for (auto it = result.opaqueBatchGroups.begin(); it != result.opaqueBatchGroups.end(); ++it)
    {
        StaticBatchGroup& dest = opaqueBatchGroups[it->first];
        dest.matrices.insert(dest.matrices.end(), it->second.matrices.begin(), it->second.matrices.end());
        dest.maxDistance = Max(dest.maxDistance, it->second.maxDistance);
    }

    totalGroupMatrices += result.totalGroupMatrices;
}

void BatchResult::CreateGroupBatches()
{
    for (auto it = opaqueBatchGroups.begin(); it != opaqueBatchGroups.end(); ++it)
    {
        if (it->second.matrices.empty())
            continue;

        Batch groupBatch;
        groupBatch.pass = it->first.first;
        groupBatch.geometry = it->first.second;
        groupBatch.programBits = SP_INSTANCED;
        groupBatch.skipInstances = false;
        groupBatch.instanceCount = (uint32_t)it->second.matrices.size();
        groupBatch.instanceStart = AllocateInstanceMatrices(groupBatch.instanceCount);
        groupBatch.distance = it->second.maxDistance;

        InstanceMatrixSource src;
        src.matrices = it->second.matrices.data();
        src.destOffset = groupBatch.instanceStart;
        src.count = groupBatch.instanceCount;

        opaqueBatches.push_back(groupBatch);
        groupMatrixSources.push_back(src);
    }
}

void BatchResult::ResetPerObjectAllocations()
{
    instanceMatrixCount.store(0);
    skinMatrixDataSize.store(0);
    billboardCount.store(0);
}

uint32_t BatchResult::AllocateInstanceMatrices(uint32_t count)
{
    return instanceMatrixCount.fetch_add(count);
}

uint32_t BatchResult::AllocateSkinMatrices(uint16_t byteSize)
{
    uint32_t size = (byteSize + uniformOffsetAlignment - 1) / uniformOffsetAlignment * uniformOffsetAlignment;

    return skinMatrixDataSize.fetch_add(size);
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

uint32_t BatchResult::BillboardCount()
{
    return billboardCount.load();
}

void MainBatchResult::CreateCombinedGroupBatches(std::vector<Batch>& dest, std::vector<MainBatchResult>& results)
{
    static std::map<BatchGroupKey, size_t> destIdx;
    static std::map<BatchGroupKey, uint32_t> writePos;
    destIdx.clear();
    writePos.clear();

    // First pass: create all group batches and build total instance counts per batch
    for (auto it = results.begin(); it != results.end(); ++it)
    {
        for (auto gIt = it->opaqueBatchGroups.begin(); gIt != it->opaqueBatchGroups.end(); ++gIt)
        {
            if (gIt->second.matrices.empty())
                continue;

            auto dIt = destIdx.find(gIt->first);
            if (dIt == destIdx.end())
            {
                Batch groupBatch;
                groupBatch.pass = gIt->first.first;
                groupBatch.geometry = gIt->first.second;
                groupBatch.programBits = SP_INSTANCED;
                groupBatch.skipInstances = false;
                groupBatch.instanceCount = (uint32_t)gIt->second.matrices.size();
                groupBatch.distance = gIt->second.maxDistance;

                destIdx[gIt->first] = dest.size();
                dest.push_back(groupBatch);
            }
            else
            {
                Batch& groupBatch = dest[dIt->second];
                groupBatch.instanceCount += (uint32_t)gIt->second.matrices.size();
                groupBatch.distance = Max(groupBatch.distance, gIt->second.maxDistance);
            }
        }
    }

    // Second pass: allocate total instance counts
    for (auto dIt = destIdx.begin(); dIt != destIdx.end(); ++dIt)
    {
        Batch& groupBatch = dest[dIt->second];
        groupBatch.instanceStart = writePos[dIt->first] = AllocateInstanceMatrices(groupBatch.instanceCount);
    }

    // Final pass: setup copy operations into each partial BatchResult
    for (auto it = results.begin(); it != results.end(); ++it)
    {
        for (auto gIt = it->opaqueBatchGroups.begin(); gIt != it->opaqueBatchGroups.end(); ++gIt)
        {
            if (gIt->second.matrices.empty())
                continue;

            uint32_t& pos = writePos[gIt->first];

            InstanceMatrixSource src;
            src.matrices = gIt->second.matrices.data();
            src.destOffset = pos;
            src.count = (uint32_t)gIt->second.matrices.size();
            pos += src.count;

            it->groupMatrixSources.push_back(src);
        }
    }
}
