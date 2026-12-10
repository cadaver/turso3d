// For conditions of distribution and use, see copyright notice in License.txt

#include "Animation.h"
#include "Geometry.h"
#include "Model.h"
#include "Urho3DLoader.h"
#include "../IO/Log.h"
#include "../IO/Stream.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../Math/Sphere.h"

#include <tracy/Tracy.hpp>
#include <set>

/// \cond PRIVATE
struct VertexBufferDesc
{
    std::vector<VertexElement> vertexElements;
    uint32_t numVertices;
    uint32_t vertexSize;
    RefArrayPtr<uint8_t> vertexData;
    RefArrayPtr<Vector3> cpuPositionData;
};
/// \endcond

/// \cond PRIVATE
struct IndexBufferDesc
{
    uint32_t indexSize;
    uint32_t numIndices;
    RefArrayPtr<uint8_t> indexData;
};
/// \endcond

/// \cond PRIVATE
struct GeometryDesc
{
    float lodDistance;
    uint32_t vbRef;
    uint32_t ibRef;
    uint32_t drawStart;
    uint32_t drawCount;
};
/// \endcond

static void ApplyBoneMappings(const GeometryDesc& geomDesc, const std::vector<VertexBufferDesc>& vbDescs, const std::vector<IndexBufferDesc>& ibDescs, const std::vector<uint32_t>& boneMappings, std::set<std::pair<uint32_t, uint32_t> >& processedVertices);

bool LoadUrho3DModel(Model& dest, Stream& src)
{
    // Make sure we're past the file ID
    src.Seek(4);

    std::vector<VertexBufferDesc> vbDescs;
    std::vector<IndexBufferDesc> ibDescs;
    std::vector<std::vector<GeometryDesc> > geomDescs;

    uint32_t numVertexBuffers = src.Read<uint32_t>();
    vbDescs.resize(numVertexBuffers);
    for (size_t i = 0; i < numVertexBuffers; ++i)
    {
        VertexBufferDesc& vbDesc = vbDescs[i];

        vbDesc.numVertices = src.Read<uint32_t>();
        uint32_t elementMask = src.Read<uint32_t>();
        src.Read<uint32_t>(); // morphRangeStart
        src.Read<uint32_t>(); // morphRangeCount

        uint32_t vertexSize = 0;
        if (elementMask & 1)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR3, SEM_POSITION));
            vertexSize += sizeof(Vector3);
        }
        if (elementMask & 2)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR3, SEM_NORMAL));
            vertexSize += sizeof(Vector3);
        }
        if (elementMask & 4)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_UBYTE4, SEM_COLOR));
            vertexSize += 4;
        }
        if (elementMask & 8)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR2, SEM_TEXCOORD));
            vertexSize += sizeof(Vector2);
        }
        if (elementMask & 16)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR2, SEM_TEXCOORD, 1));
            vertexSize += sizeof(Vector2);
        }
        if (elementMask & 32)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR3, SEM_TEXCOORD));
            vertexSize += sizeof(Vector3);
        }
        if (elementMask & 64)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR3, SEM_TEXCOORD, 1));
            vertexSize += sizeof(Vector3);
        }
        if (elementMask & 128)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR4, SEM_TANGENT));
            vertexSize += sizeof(Vector4);
        }
        if (elementMask & 256)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_VECTOR4, SEM_BLENDWEIGHTS));
            vertexSize += sizeof(Vector4);
        }
        if (elementMask & 512)
        {
            vbDesc.vertexElements.push_back(VertexElement(ELEM_UBYTE4, SEM_BLENDINDICES));
            vertexSize += 4;
        }

        vbDesc.vertexSize = vertexSize;
        vbDesc.vertexData = new uint8_t[vbDesc.numVertices * vertexSize];
        src.Read(&vbDesc.vertexData[0], vbDesc.numVertices * vertexSize);

        if (elementMask & 1)
        {
            vbDesc.cpuPositionData = new Vector3[vbDesc.numVertices];
            for (size_t j = 0; j < vbDesc.numVertices; ++j)
                vbDesc.cpuPositionData[j] = *reinterpret_cast<Vector3*>(vbDesc.vertexData + j * vertexSize);
        }
    }

    size_t numIndexBuffers = src.Read<uint32_t>();
    ibDescs.resize(numIndexBuffers);
    for (size_t i = 0; i < numIndexBuffers; ++i)
    {
        IndexBufferDesc& ibDesc = ibDescs[i];

        ibDesc.numIndices = src.Read<uint32_t>();
        ibDesc.indexSize = src.Read<uint32_t>();
        ibDesc.indexData = new uint8_t[ibDesc.numIndices * ibDesc.indexSize];
        src.Read(&ibDesc.indexData[0], ibDesc.numIndices * ibDesc.indexSize);
    }

    size_t numGeometries = src.Read<uint32_t>();

    geomDescs.resize(numGeometries);

    std::vector<std::vector<uint32_t> > boneMappings;
    std::set<std::pair<uint32_t, uint32_t> > processedVertices;
    boneMappings.resize(numGeometries);

    for (size_t i = 0; i < numGeometries; ++i)
    {
        // Read bone mappings
        size_t boneMappingCount = src.Read<uint32_t>();
        boneMappings[i].resize(boneMappingCount);
        if (boneMappingCount)
            src.Read(&boneMappings[i][0], boneMappingCount * sizeof(uint32_t));

        size_t numLodLevels = src.Read<uint32_t>();
        geomDescs[i].resize(numLodLevels);

        for (size_t j = 0; j < numLodLevels; ++j)
        {
            GeometryDesc& geomDesc = geomDescs[i][j];

            geomDesc.lodDistance = src.Read<float>();
            src.Read<uint32_t>(); // Primitive type
            geomDesc.vbRef = src.Read<uint32_t>();
            geomDesc.ibRef = src.Read<uint32_t>();
            geomDesc.drawStart = src.Read<uint32_t>();
            geomDesc.drawCount = src.Read<uint32_t>();

            if (boneMappingCount)
                ApplyBoneMappings(geomDesc, vbDescs, ibDescs, boneMappings[i], processedVertices);
        }
    }

    // Read (skip) morphs
    size_t numMorphs = src.Read<uint32_t>();
    if (numMorphs)
    {
        LOGERROR("Models with vertex morphs are not supported for now");
        return false;
    }

    // Read skinning / skeleton data
    uint32_t numBones = src.Read<uint32_t>();
    std::vector<NodeDesc> bones;
    std::vector<SkinBoneData> skinData;
    std::vector<uint32_t> parentIndices;
    bones.resize(numBones);
    skinData.resize(numBones);
    parentIndices.resize(numBones);
    NodeDesc skeletonRoot;

    for (size_t i = 0; i < numBones; ++i)
    {
        NodeDesc& bone = bones[i];
        SkinBoneData& skinBone = skinData[i];
        uint32_t& parentIndex = parentIndices[i];

        bone.name = src.ReadStringLegacy();
        skinBone.nameHash = StringHash(bone.name);
        parentIndex = src.Read<uint32_t>();
        bone.position = src.Read<Vector3>();
        bone.rotation = src.Read<Quaternion>();
        bone.scale = src.Read<Vector3>();
        skinBone.offsetMatrix = src.Read<Matrix3x4>();
        uint8_t boneCollisionType = src.Read<uint8_t>();
        if (boneCollisionType & 1)
        {
            float radius = src.Read<float>();
            skinBone.bounds.Define(Sphere(Vector3::ZERO, radius));
            if (skinBone.bounds.Size().Length() < BONE_BOUNDS_THRESHOLD)
                skinBone.bounds.min.x = M_MAX_FLOAT;
        }
        if (boneCollisionType & 2)
        {
            skinBone.bounds = src.Read<BoundingBox>();
            if (skinBone.bounds.Size().Length() < BONE_BOUNDS_THRESHOLD)
                skinBone.bounds.min.x = M_MAX_FLOAT;
        }

        // Hack, remove
        if (parentIndices[i] == i || bone.name.find("Footsteps") != std::string::npos)
            skinBone.bounds.min.x = M_MAX_FLOAT;
        // Set the skeleton root
        if (parentIndex == i)
            skeletonRoot = bone;
    }

    // Collect children under root
    for (size_t i = 0; i < numBones; ++i)
    {
        if (parentIndices[i] != i)
        {
            const std::string& parentName = bones[parentIndices[i]].name;
            NodeDesc* parent = skeletonRoot.FindRecursive(parentName);
            if (parent)
                parent->children.push_back(bones[i]);
            else
                LOGWARNINGF("Parent bone %s not found when loading UMDL bone hierarchy", parentName.c_str());
        }
    }

    dest.SetSkeleton(skeletonRoot);
    dest.SetSkinData(skinData);

    // Read bounding box
    dest.SetBounds(src.Read<BoundingBox>());

    bool hasWeights = false;
    bool hasSameIndexSize = true;
    uint32_t totalIndices = 0;

    for (size_t i = 0; i < ibDescs.size(); ++i)
    {
        totalIndices += ibDescs[i].numIndices;
        if (ibDescs[i].indexSize != ibDescs[0].indexSize)
            hasSameIndexSize = false;
    }

    for (auto it = vbDescs.begin(); it != vbDescs.end(); ++it)
    {
        for (auto vIt = it->vertexElements.begin(); vIt != it->vertexElements.end(); ++vIt)
        {
            if (vIt->semantic == SEM_BLENDWEIGHTS || vIt->semantic == SEM_BLENDINDICES)
            {
                hasWeights = true;
                break;
            }
        }
        if (hasWeights)
            break;
    }

    // Create the geometry structure early and fill the CPU-side data first. Fill actual vertex and index buffers later
    dest.SetNumGeometries(geomDescs.size());

    for (size_t i = 0; i < geomDescs.size(); ++i)
    {
        dest.SetNumLodLevels(i, geomDescs[i].size());
        for (size_t j = 0; j < geomDescs[i].size(); ++j)
        {
            const GeometryDesc& geomDesc = geomDescs[i][j];
            Geometry* geom = new Geometry();

            geom->lodDistance = geomDesc.lodDistance;
            geom->drawStart = geomDesc.drawStart;
            geom->drawCount = geomDesc.drawCount;
            geom->cpuPositionData = vbDescs[geomDesc.vbRef].cpuPositionData;
            geom->cpuIndexData = ibDescs[geomDesc.ibRef].indexData;
            geom->cpuIndexSize = ibDescs[geomDesc.ibRef].indexSize;
            geom->cpuDrawStart = geomDesc.drawStart;

            dest.SetGeometry(i, j, geom);
        }
    }

    // Check if can use combined vertex / index buffers
    if (vbDescs.size() == 1 && vbDescs[0].numVertices <= COMBINEDBUFFER_VERTICES && totalIndices <= COMBINEDBUFFER_INDICES && hasSameIndexSize && !hasWeights)
    {
        CombinedBuffer* combinedBuffer = CombinedBuffer::Allocate(vbDescs[0].vertexElements, vbDescs[0].numVertices, totalIndices);
        CombinedBufferRange& usedRange = dest.GetCombinedBufferRange();
        uint32_t vertexStart = combinedBuffer->UsedVertices();
        std::vector<uint32_t> indexStarts;

        combinedBuffer->FillVertices(vbDescs[0].numVertices, vbDescs[0].vertexData, &usedRange);
        for (size_t i = 0; i < ibDescs.size(); ++i)
        {
            indexStarts.push_back(combinedBuffer->UsedIndices());
            combinedBuffer->FillIndices(ibDescs[i].numIndices, ibDescs[i].indexData, ibDescs[i].indexSize, vertexStart, &usedRange);
        }

        for (uint32_t i = 0; i < (uint32_t)geomDescs.size(); ++i)
        {
            for (uint32_t j = 0; j < (uint32_t)geomDescs[i].size(); ++j)
            {
                const GeometryDesc& geomDesc = geomDescs[i][j];
                Geometry* geom = dest.GetGeometry(i, j);

                geom->vertexBuffer = combinedBuffer->GetVertexBuffer();
                geom->indexBuffer = combinedBuffer->GetIndexBuffer();
                geom->drawStart = geomDesc.drawStart + indexStarts[geomDesc.ibRef];
            }
        }

        dest.SetCombinedBuffer(combinedBuffer);
        return true;
    }

    // If not, create individual buffers for this model and set them to the geometries
    std::vector<RefPtr<VertexBuffer> > vbs;
    for (size_t i = 0; i < vbDescs.size(); ++i)
    {
        const VertexBufferDesc& vbDesc = vbDescs[i];
        RefPtr<VertexBuffer> vb = new VertexBuffer();
        vb->Define(USAGE_DEFAULT, vbDesc.numVertices, vbDesc.vertexElements, vbDesc.vertexData);
        vbs.push_back(vb);
    }

    std::vector<RefPtr<IndexBuffer> > ibs;
    for (size_t i = 0; i < ibDescs.size(); ++i)
    {
        const IndexBufferDesc& ibDesc = ibDescs[i];
        RefPtr<IndexBuffer> ib = new IndexBuffer();
        ib->Define(USAGE_DEFAULT, ibDesc.numIndices, ibDesc.indexSize, ibDesc.indexData);
        ibs.push_back(ib);
    }

    for (uint32_t i = 0; i < (uint32_t)geomDescs.size(); ++i)
    {
        for (uint32_t j = 0; j < (uint32_t)geomDescs[i].size(); ++j)
        {
            const GeometryDesc& geomDesc = geomDescs[i][j];
            Geometry* geom = dest.GetGeometry(i, j);

            geom->vertexBuffer = vbs[geomDesc.vbRef];
            geom->indexBuffer = ibs[geomDesc.ibRef];
        }
    }

    return true;
}

void ApplyBoneMappings(const GeometryDesc& geomDesc, const std::vector<VertexBufferDesc>& vbDescs, const std::vector<IndexBufferDesc>& ibDescs, const std::vector<uint32_t>& boneMappings, std::set<std::pair<uint32_t, uint32_t> >& processedVertices)
{
    ZoneScoped;

    size_t blendIndicesOffset = 0;
    bool blendIndicesFound = false;
    const VertexBufferDesc& vbDesc = vbDescs[geomDesc.vbRef];
    for (size_t i = 0; i < vbDesc.vertexElements.size(); ++i)
    {
        if (vbDesc.vertexElements[i].semantic == SEM_BLENDINDICES)
        {
            blendIndicesFound = true;
            break;
        }
        else
            blendIndicesOffset += VertexBuffer::VertexElementSize(vbDesc.vertexElements[i]);
    }

    if (!blendIndicesFound)
        return;

    uint8_t* blendIndicesData = vbDesc.vertexData + blendIndicesOffset;

    const IndexBufferDesc& ibDesc = ibDescs[geomDesc.ibRef];

    if (ibDesc.indexSize == sizeof(uint16_t))
    {
        uint16_t* indexData = (uint16_t*)ibDesc.indexData.Get();
        indexData += geomDesc.drawStart;

        uint32_t drawCount = geomDesc.drawCount;
        while (drawCount--)
        {
            uint16_t vIndex = *indexData++;
            std::pair<uint32_t, uint32_t> vRef = std::make_pair(geomDesc.vbRef, vIndex);
            if (processedVertices.find(vRef) != processedVertices.end())
                continue;

            for (size_t i = 0; i < 4; ++i)
                blendIndicesData[vIndex * vbDesc.vertexSize + i] = (uint8_t)boneMappings[blendIndicesData[vIndex * vbDesc.vertexSize + i]];

            processedVertices.insert(vRef);
        }
    }
    else if (ibDesc.indexSize == sizeof(uint32_t))
    {
        uint32_t* indexData = (uint32_t*)ibDesc.indexData.Get();
        indexData += geomDesc.drawStart;

        uint32_t drawCount = geomDesc.drawCount;
        while (drawCount--)
        {
            uint32_t vIndex = *indexData++;
            std::pair<uint32_t, uint32_t> vRef = std::make_pair(geomDesc.vbRef, vIndex);
            if (processedVertices.find(vRef) != processedVertices.end())
                continue;
            for (size_t i = 0; i < 4; ++i)
                blendIndicesData[vIndex * vbDesc.vertexSize + i] = (uint8_t)boneMappings[blendIndicesData[vIndex * vbDesc.vertexSize + i]];
            processedVertices.insert(vRef);
        }
    }
}

bool LoadUrho3DAnimation(Animation& dest, Stream& src)
{
    // Make sure we're past the file ID
    src.Seek(4);

    // Read name and length
    dest.SetAnimationName(src.ReadStringLegacy());
    dest.SetLength(src.Read<float>());
    dest.RemoveAllTracks();

    size_t numTracks = src.Read<uint32_t>();

    // Read tracks
    for (size_t i = 0; i < numTracks; ++i)
    {
        AnimationTrack* newTrack = dest.CreateTrack(src.ReadStringLegacy());
        newTrack->channelMask = src.Read<uint8_t>();

        size_t numKeyFrames = src.Read<uint32_t>();
        newTrack->keyFrames.resize(numKeyFrames);

        // Read keyframes of the track
        for (size_t j = 0; j < numKeyFrames; ++j)
        {
            AnimationKeyFrame& newKeyFrame = newTrack->keyFrames[j];
            newKeyFrame.time = src.Read<float>();
            if (newTrack->channelMask & CHANNEL_POSITION)
                newKeyFrame.position = src.Read<Vector3>();
            if (newTrack->channelMask & CHANNEL_ROTATION)
                newKeyFrame.rotation = src.Read<Quaternion>();
            if (newTrack->channelMask & CHANNEL_SCALE)
                newKeyFrame.scale = src.Read<Vector3>();
        }
    }

    return true;
}
