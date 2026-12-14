// For conditions of distribution and use, see copyright notice in License.txt

#include "GeometryUtils.h"
#include "../IO/Log.h"
#include "../Math/Math.h"
#include "../Render/Geometry.h"
#include "../Render/Model.h"

#include <meshoptimizer.h>
#include <tracy/Tracy.hpp>
#include <cstring>

void AdjustIndices(void* dest, size_t numIndices, uint32_t indexSize, int delta)
{
    if (!delta)
        return;

    ZoneScoped;

    if (indexSize == sizeof(uint16_t))
    {
        uint16_t* destData = reinterpret_cast<uint16_t*>(dest);
        for (size_t i = 0; i < numIndices; ++i)
            destData[i] += (uint16_t)delta;
    }
    else if (indexSize == sizeof(uint32_t))
    {
        uint32_t* destData = reinterpret_cast<uint32_t*>(dest);
        for (size_t i = 0; i < numIndices; ++i)
            destData[i] += delta;
    }
}

void ConvertIndices(void* dest, uint32_t destIndexSize, const void* src, uint32_t srcIndexSize, size_t numIndices, int delta)
{
    ZoneScoped;

    if (destIndexSize == sizeof(uint16_t))
    {
        uint16_t* destData = reinterpret_cast<uint16_t*>(dest);
        if (srcIndexSize == sizeof(uint16_t))
        {
            const uint16_t* srcData = reinterpret_cast<const uint16_t*>(src);
            for (size_t i = 0; i < numIndices; ++i)
                destData[i] = srcData[i] + (int16_t)delta;
        }
        else if (srcIndexSize == sizeof(uint32_t))
        {
            const uint32_t* srcData = reinterpret_cast<const uint32_t*>(src);
            for (size_t i = 0; i < numIndices; ++i)
                destData[i] = (uint16_t)(srcData[i] + delta);
        }
    }
    else if (destIndexSize == sizeof(uint32_t))
    {
        uint32_t* destData = reinterpret_cast<uint32_t*>(dest);
        if (srcIndexSize == sizeof(uint16_t))
        {
            const uint16_t* srcData = reinterpret_cast<const uint16_t*>(src);
            for (size_t i = 0; i < numIndices; ++i)
                destData[i] = srcData[i] + delta;
        }
        else if (srcIndexSize == sizeof(uint32_t))
        {
            const uint32_t* srcData = reinterpret_cast<const uint32_t*>(src);
            for (size_t i = 0; i < numIndices; ++i)
                destData[i] = srcData[i] + delta;
        }
    }
}

uint32_t FindNumVertices(void* src, size_t numIndices, uint32_t indexSize)
{
    ZoneScoped;

    uint32_t ret = 0;

    if (indexSize == sizeof(uint16_t))
    {
        const uint16_t* srcData = reinterpret_cast<const uint16_t*>(src);
        for (size_t i = 0; i < numIndices; ++i)
            ret = Max((uint32_t)srcData[i] + 1, ret);
    }
    else if (indexSize == sizeof(uint32_t))
    {
        const uint32_t* srcData = reinterpret_cast<const uint32_t*>(src);
        for (size_t i = 0; i < numIndices; ++i)
            ret = Max(srcData[i] + 1, ret);
    }

    return ret;
}

RefPtr<Model> GenerateOccluderModel(Model* src, uint32_t targetNumIndices, uint64_t geometryMask, float relativeError, uint16_t options)
{
    ZoneScoped;

    const Vector3* positions = nullptr;
    std::vector<uint32_t> srcIndices;
    std::vector<uint32_t> outIndices;
    std::vector<Vector3> outVertices;
    std::map<uint32_t, uint32_t> vertexMap;

    for (size_t i = 0; i < src->NumGeometries(); ++i)
    {
        uint64_t bit = 1ULL << (i < 63 ? i : 63);
        if (!(geometryMask & bit))
            continue;
        Geometry* geom = src->GetGeometry(i, 0);
        if (!geom || !geom->cpuPositionData || !geom->cpuIndexData)
            continue;

        // All subgeometries should use the same positions
        if (!i)
            positions = geom->cpuPositionData.Get();
        else if (positions != geom->cpuPositionData.Get())
        {
            LOGERROR("Subgeometries use different CPU position data, can not generate occluder model");
        }

        size_t destPos = srcIndices.size();
        srcIndices.resize(destPos + geom->drawCount);
        ConvertIndices(srcIndices.data() + destPos, sizeof(uint32_t), ((uint8_t*)geom->cpuIndexData) + geom->cpuDrawStart * geom->cpuIndexSize, geom->cpuIndexSize, geom->drawCount);
    } 

    if (!positions)
    {
        LOGERROR("CPU position data missing, can not generate occluder model");
        return nullptr;
    }

    size_t numVertices = FindNumVertices(srcIndices.data(), srcIndices.size(), sizeof(uint32_t));
    outIndices.resize(srcIndices.size());
    
    size_t numResultIndices = meshopt_simplify(outIndices.data(), srcIndices.data(), srcIndices.size(), (const float*)positions, numVertices, sizeof(Vector3), 
        targetNumIndices, relativeError, options, nullptr);

    outIndices.resize(numResultIndices);
    LOGDEBUGF("Produced occluder model %zu indices from %zu indices", numResultIndices, outIndices.size());
    
    for (size_t i = 0; i < numResultIndices; ++i)
    {
        uint32_t origVertex = outIndices[i];
        auto it = vertexMap.find(origVertex);
        if (it == vertexMap.end())
        {
            outIndices[i] = vertexMap[origVertex] = (uint32_t)outVertices.size();
            outVertices.push_back(positions[origVertex]);
        }
        else
            outIndices[i] = it->second;
    }

    Geometry* outGeom = new Geometry;
    outGeom->cpuPositionData = new Vector3[outVertices.size()];
    memcpy((void*)outGeom->cpuPositionData.Get(), outVertices.data(), outVertices.size() * sizeof(Vector3));
    outGeom->cpuIndexSize = outVertices.size() <= 65536 ? sizeof(uint16_t) : sizeof(uint32_t);
    outGeom->cpuIndexData = new uint8_t[outIndices.size() * outGeom->cpuIndexSize];
    ConvertIndices(outGeom->cpuIndexData, outGeom->cpuIndexSize, outIndices.data(), sizeof(uint32_t), outIndices.size());
    outGeom->drawCount = (uint32_t)outIndices.size();

    RefPtr<Model> ret = Model::Allocate();
    ret->SetName(src->Name() + ".occ");
    ret->SetBounds(src->Bounds());
    ret->SetNumGeometries(1);
    ret->SetGeometry(0, 0, outGeom);

    return ret;
}
