// For conditions of distribution and use, see copyright notice in License.txt

#include "../IO/Log.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "Drawable.h"
#include "Model.h"

#include <tracy/Tracy.hpp>

// Vertex and index allocation for the combined model buffers
static const size_t COMBINEDBUFFER_VERTICES = 384 * 1024;
static const size_t COMBINEDBUFFER_INDICES = 1024 * 1024;

// Bone bounding box size required to contribute to bounding box recalculation
static const float BONE_SIZE_THRESHOLD = 0.05f;

std::map<uint32_t, std::vector<RefPtr<CombinedBuffer> > > CombinedBuffer::buffers;

CombinedBuffer::CombinedBuffer(const std::vector<VertexElement>& elements, uint32_t key_) :
    usedVertices(0),
    usedIndices(0)
{
    vertexBuffer = VertexBuffer::Allocate();
    indexBuffer = IndexBuffer::Allocate();

    vertexBuffer->Define(USAGE_DEFAULT, COMBINEDBUFFER_VERTICES, elements);
    indexBuffer->Define(USAGE_DEFAULT, COMBINEDBUFFER_INDICES, sizeof(uint32_t));
    key = key_;
}

CombinedBuffer::~CombinedBuffer()
{
}

bool CombinedBuffer::FillVertices(uint32_t numVertices, const void* data)
{
    if (usedVertices + numVertices > vertexBuffer->NumVertices())
        return false;

    vertexBuffer->SetData(usedVertices, numVertices, data);
    usedVertices += numVertices;
    return true;
}

bool CombinedBuffer::FillIndices(uint32_t numIndices, const void* data)
{
    if (usedIndices + numIndices > indexBuffer->NumIndices())
        return false;

    indexBuffer->SetData(usedIndices, numIndices, data);
    usedIndices += numIndices;
    return true;
}

void CombinedBuffer::FreeIfUnused()
{
    // If map contains the last reference, erase
    // Erase only this buffer, as others with the same key may still be in use
    if (Refs() == 1)
    {
        auto it = buffers.find(key);
        if (it == buffers.end())
            return;

        std::vector<RefPtr<CombinedBuffer> >& keyBuffers = it->second;
        for (auto bIt = keyBuffers.begin(); bIt != keyBuffers.end(); ++bIt)
        {
            if (*bIt == this)
            {
                // This destroys the buffer, so must be the last operation
                keyBuffers.erase(bIt);
                return;
            }
        }
    }
}

CombinedBuffer* CombinedBuffer::Allocate(const std::vector<VertexElement>& elements, uint32_t numVertices, uint32_t numIndices)
{
    uint32_t key = VertexBuffer::CalculateAttributeMask(elements);
    auto it = buffers.find(key);
    if (it != buffers.end())
    {
        std::vector<RefPtr<CombinedBuffer> >& keyBuffers = it->second;

        for (size_t i = 0; i < keyBuffers.size();)
        {
            CombinedBuffer* buffer = keyBuffers[i];
            // Clean up expired buffers
            if (!buffer)
            {
                keyBuffers.erase(keyBuffers.begin() + i);
                continue;
            }

            if (buffer->usedVertices + numVertices <= buffer->vertexBuffer->NumVertices() && buffer->usedIndices + numIndices <= buffer->indexBuffer->NumIndices())
                return buffer;

            ++i;
        }
    }

    // No existing buffer, make new
    LOGDEBUGF("Creating new combined buffer for attribute mask %d", key);
    CombinedBuffer* buffer = new CombinedBuffer(elements, key);

#ifdef _DEBUG
    if (it != buffers.end())
    {
        for (auto vIt = it->second.begin(); vIt != it->second.end(); ++vIt)
        {
            CombinedBuffer* prevBuffer = vIt->Get();
            LOGDEBUGF("Previous buffer use %d/%d %d/%d", prevBuffer->usedVertices, prevBuffer->vertexBuffer->NumVertices(), prevBuffer->usedIndices, prevBuffer->indexBuffer->NumIndices());
        }
    }
#endif

    buffers[key].push_back(buffer);
    return buffer;
}

void CombinedBuffer::FreeAll()
{
    buffers.clear();
}

ModelBone::ModelBone() :
    initialPosition(Vector3::ZERO),
    initialRotation(Quaternion::IDENTITY),
    initialScale(Vector3::ONE),
    offsetMatrix(Matrix3x4::IDENTITY),
    radius(0.0f),
    bounds(0.0f, 0.0f),
    parentIndex(0),
    useBounds(true)
{
}

ModelBone::~ModelBone()
{
}

Model::Model()
{
}

Model::~Model()
{
    // If is the last reference to combined buffer, erase
    if (combinedBuffer)
    {
        CombinedBuffer* buffer = combinedBuffer;
        combinedBuffer.Reset();
        buffer->FreeIfUnused();
    }
}

void Model::Register()
{
    RegisterType<Model>();
}

bool Model::Load(Stream& source)
{
    ZoneScoped;

    // TODO: Develop own format for Turso3D
    if (source.ReadFileID() != "UMDL")
    {
        LOGERROR(source.Name() + " is not a valid model file");
        return false;
    }

    std::vector<VertexBufferDesc> vbDescs;
    std::vector<IndexBufferDesc> ibDescs;
    std::vector<std::vector<GeometryDesc> > geomDescs;

    uint32_t numVertexBuffers = source.Read<uint32_t>();
    vbDescs.resize(numVertexBuffers);
    for (size_t i = 0; i < numVertexBuffers; ++i)
    {
        VertexBufferDesc& vbDesc = vbDescs[i];

        vbDesc.numVertices = source.Read<uint32_t>();
        uint32_t elementMask = source.Read<uint32_t>();
        source.Read<uint32_t>(); // morphRangeStart
        source.Read<uint32_t>(); // morphRangeCount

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
        source.Read(&vbDesc.vertexData[0], vbDesc.numVertices * vertexSize);

        if (elementMask & 1)
        {
            vbDesc.cpuPositionData = new Vector3[vbDesc.numVertices];
            for (size_t j = 0; j < vbDesc.numVertices; ++j)
                vbDesc.cpuPositionData[j] = *reinterpret_cast<Vector3*>(vbDesc.vertexData + j * vertexSize);
        }
    }

    size_t numIndexBuffers = source.Read<uint32_t>();
    ibDescs.resize(numIndexBuffers);
    for (size_t i = 0; i < numIndexBuffers; ++i)
    {
        IndexBufferDesc& ibDesc = ibDescs[i];
    
        ibDesc.numIndices = source.Read<uint32_t>();
        ibDesc.indexSize = source.Read<uint32_t>();
        ibDesc.indexData = new uint8_t[ibDesc.numIndices * ibDesc.indexSize];
        source.Read(&ibDesc.indexData[0], ibDesc.numIndices * ibDesc.indexSize);
    }

    size_t numGeometries = source.Read<uint32_t>();

    geomDescs.resize(numGeometries);

    std::vector<std::vector<uint32_t> > boneMappings;
    std::set<std::pair<uint32_t, uint32_t> > processedVertices;
    boneMappings.resize(numGeometries);

    for (size_t i = 0; i < numGeometries; ++i)
    {
        // Read bone mappings
        size_t boneMappingCount = source.Read<uint32_t>();
        boneMappings[i].resize(boneMappingCount);
        if (boneMappingCount)
            source.Read(&boneMappings[i][0], boneMappingCount * sizeof(uint32_t));

        size_t numLodLevels = source.Read<uint32_t>();
        geomDescs[i].resize(numLodLevels);

        for (size_t j = 0; j < numLodLevels; ++j)
        {
            GeometryDesc& geomDesc = geomDescs[i][j];

            geomDesc.lodDistance = source.Read<float>();
            source.Read<uint32_t>(); // Primitive type
            geomDesc.vbRef = source.Read<uint32_t>();
            geomDesc.ibRef = source.Read<uint32_t>();
            geomDesc.drawStart = source.Read<uint32_t>();
            geomDesc.drawCount = source.Read<uint32_t>();

            if (boneMappingCount)
                ApplyBoneMappings(geomDesc, vbDescs, ibDescs, boneMappings[i], processedVertices);
        }
    }

    // Read (skip) morphs
    size_t numMorphs = source.Read<uint32_t>();
    if (numMorphs)
    {
        LOGERROR("Models with vertex morphs are not supported for now");
        return false;
    }

    // Read skeleton
    size_t numBones = source.Read<uint32_t>();
    bones.resize(numBones);
    for (size_t i = 0; i < numBones; ++i)
    {
        ModelBone& bone = bones[i];
        bone.name = source.ReadStringLegacy();
        bone.nameHash = StringHash(bone.name);
        bone.parentIndex = source.Read<uint32_t>();
        bone.initialPosition = source.Read<Vector3>();
        bone.initialRotation = source.Read<Quaternion>();
        bone.initialScale = source.Read<Vector3>();
        bone.offsetMatrix = source.Read<Matrix3x4>();

        uint8_t boneCollisionType = source.Read<uint8_t>();
        if (boneCollisionType & 1)
        {
            bone.radius = source.Read<float>();
            if (bone.radius < BONE_SIZE_THRESHOLD * 0.5f)
                bone.useBounds = false;
        }
        if (boneCollisionType & 2)
        {
            bone.bounds = source.Read<BoundingBox>();
            if (bone.bounds.Size().Length() < BONE_SIZE_THRESHOLD)
                bone.useBounds = false;
        }

        // Hack, remove
        if (bone.parentIndex == i || bone.name.find("Footsteps") != std::string::npos)
            bone.useBounds = false;
    }

    // Read bounding box
    bounds = source.Read<BoundingBox>();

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
    geometries.resize(geomDescs.size());
    for (size_t i = 0; i < geomDescs.size(); ++i)
    {
        geometries[i].resize(geomDescs[i].size());
        for (size_t j = 0; j < geomDescs[i].size(); ++j)
        {
            const GeometryDesc& geomDesc = geomDescs[i][j];
            if (!geometries[i][j])
                geometries[i][j] = new Geometry();

            Geometry* geom = geometries[i][j];

            geom->lodDistance = geomDesc.lodDistance;
            geom->drawStart = geomDesc.drawStart;
            geom->drawCount = geomDesc.drawCount;
            geom->cpuPositionData = vbDescs[geomDesc.vbRef].cpuPositionData;
            geom->cpuIndexData = ibDescs[geomDesc.ibRef].indexData;
            geom->cpuIndexSize = ibDescs[geomDesc.ibRef].indexSize;
            geom->cpuDrawStart = geomDesc.drawStart;
        }
    }

    // Check if can use combined vertex / index buffers
    if (vbDescs.size() == 1 && vbDescs[0].numVertices < COMBINEDBUFFER_VERTICES && totalIndices < COMBINEDBUFFER_INDICES && hasSameIndexSize && !hasWeights)
    {
        combinedBuffer = CombinedBuffer::Allocate(vbDescs[0].vertexElements, vbDescs[0].numVertices, totalIndices);
        uint32_t vertexStart = (uint32_t)combinedBuffer->UsedVertices();

        for (size_t i = 0; i < ibDescs.size(); ++i)
        {
            IndexBufferDesc& ibDesc = ibDescs[i];

            if (ibDesc.indexSize == sizeof(uint16_t))
            {
                uint16_t* oldIndexData = (uint16_t*)&ibDesc.indexData[0];
                RefArrayPtr<uint8_t> newIndices(new uint8_t[sizeof(uint32_t) * ibDesc.numIndices]);
                uint32_t* newIndexData = (uint32_t*)newIndices.Get();
                for (size_t j = 0; j < ibDescs[i].numIndices; ++j)
                    newIndexData[j] = (uint32_t)oldIndexData[j] + vertexStart;
                
                ibDesc.indexData = newIndices;
                ibDesc.indexSize = sizeof(uint32_t);
            }
            else
            {
                // Note: the CPU-side index data must remain referring to the non-combined vertices
                uint32_t* oldIndexData = (uint32_t*)&ibDesc.indexData[0];
                RefArrayPtr<uint8_t> newIndices(new uint8_t[sizeof(uint32_t) * ibDesc.numIndices]);
                uint32_t* newIndexData = (uint32_t*)newIndices.Get();
                for (size_t j = 0; j < ibDescs[i].numIndices; ++j)
                    newIndexData[j] = oldIndexData[j] + vertexStart;

                ibDesc.indexData = newIndices;
            }
        }

        std::vector<uint32_t> indexStarts;

        combinedBuffer->FillVertices(vbDescs[0].numVertices, vbDescs[0].vertexData);
        for (size_t i = 0; i < ibDescs.size(); ++i)
        {
            indexStarts.push_back(combinedBuffer->UsedIndices());
            combinedBuffer->FillIndices(ibDescs[i].numIndices, ibDescs[i].indexData);
        }

        for (size_t i = 0; i < geomDescs.size(); ++i)
        {
            for (size_t j = 0; j < geomDescs[i].size(); ++j)
            {
                const GeometryDesc& geomDesc = geomDescs[i][j];
                Geometry& geom = geometries[i][j];

                geom.vertexBuffer = combinedBuffer->GetVertexBuffer();
                geom.indexBuffer = combinedBuffer->GetIndexBuffer();
                geom.drawStart = geomDesc.drawStart + indexStarts[geomDesc.ibRef];
            }
        }

        vbDescs.clear();
        ibDescs.clear();
        geomDescs.clear();

        return true;
    }

    // If not, create individual buffers for this model and set them to the geometries
    std::vector<RefPtr<VertexBuffer> > vbs;
    for (size_t i = 0; i < vbDescs.size(); ++i)
    {
        const VertexBufferDesc& vbDesc = vbDescs[i];
        RefPtr<VertexBuffer> vb = VertexBuffer::Allocate();
        vb->Define(USAGE_DEFAULT, vbDesc.numVertices, vbDesc.vertexElements, vbDesc.vertexData);
        vbs.push_back(vb);
    }

    std::vector<RefPtr<IndexBuffer> > ibs;
    for (size_t i = 0; i < ibDescs.size(); ++i)
    {
        const IndexBufferDesc& ibDesc = ibDescs[i];
        RefPtr<IndexBuffer> ib = IndexBuffer::Allocate();
        ib->Define(USAGE_DEFAULT, ibDesc.numIndices, ibDesc.indexSize, ibDesc.indexData);
        ibs.push_back(ib);
    }

    geometries.resize(geomDescs.size());
    for (size_t i = 0; i < geomDescs.size(); ++i)
    {
        geometries[i].resize(geomDescs[i].size());
        for (size_t j = 0; j < geomDescs[i].size(); ++j)
        {
            const GeometryDesc& geomDesc = geomDescs[i][j];
            Geometry& geom = geometries[i][j];

            geom.vertexBuffer = vbs[geomDesc.vbRef];
            geom.indexBuffer = ibs[geomDesc.ibRef];
        }
    }

    return true;
}

void Model::ApplyBoneMappings(const GeometryDesc& geomDesc, const std::vector<VertexBufferDesc>& vbDescs, const std::vector<IndexBufferDesc>& ibDescs, const std::vector<uint32_t>& boneMappings, std::set<std::pair<uint32_t, uint32_t> >& processedVertices)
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

void Model::SetNumGeometries(size_t num)
{
    geometries.resize(num);
    // Ensure that each geometry has at least 1 LOD level
    for (size_t i = 0; i < geometries.size(); ++i)
    {
        if (!geometries[i].size())
            SetNumLodLevels(i, 1);
    }
}

void Model::SetNumLodLevels(size_t index, size_t num)
{
    if (index >= geometries.size())
        return;

    geometries[index].resize(num);
}

void Model::SetBounds(const BoundingBox& bounds_)
{
    bounds = bounds_;
}

void Model::SetBones(const std::vector<ModelBone>& bones_)
{
    bones = bones_;
}

Geometry* Model::GetGeometry(uint32_t index, uint32_t lodLevel)
{
    return index < geometries.size() && lodLevel < geometries[index].size() ? geometries[index][lodLevel] : nullptr;
}
