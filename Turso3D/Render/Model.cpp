// For conditions of distribution and use, see copyright notice in License.txt

#include "Geometry.h"
#include "Material.h"
#include "Model.h"
#include "GeometryUtils.h"
#include "StaticModel.h"
#include "Urho3DLoader.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../IO/Log.h"
#include "../IO/Stream.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../Resource/Cache.h"
#include "../Resource/ResourceRef.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>

static const size_t NODEDESC_POD_SIZE = sizeof(Vector3) + sizeof(Quaternion) + sizeof(Vector3) + sizeof(BoundingBox) + sizeof(Matrix3x4) + sizeof(uint32_t);

NodeDesc::NodeDesc() :
    position(Vector3::ZERO),
    rotation(Quaternion::IDENTITY),
    scale(Vector3::ONE)
{
}

NodeDesc::~NodeDesc()
{
}

bool NodeDesc::Load(Stream& src)
{
    if (src.Read(&position, NODEDESC_POD_SIZE) != NODEDESC_POD_SIZE)
        return false;

    name = src.Read<std::string>();

    uint32_t numChildren = src.ReadVLE();
    children.resize(numChildren);
    for (auto it = children.begin(); it != children.end(); ++it)
    { 
        if (!it->Load(src))
            return false;
    }

    return true;
}

bool NodeDesc::Save(Stream& dest) const
{
    if (dest.Write(&position, NODEDESC_POD_SIZE) != NODEDESC_POD_SIZE)
        return false;

    dest.Write(name);

    dest.WriteVLE((uint32_t)children.size());
    for (auto it = children.begin(); it != children.end(); ++it)
    {
        if (!it->Save(dest))
            return false;
    }

    return true;
}

static void InstantiateHierarchy(Scene* scene, const NodeDesc* desc, std::map<const NodeDesc*, Node*>& nodeMap, Node* parentNode = nullptr)
{
    Node* newNode = parentNode ? parentNode->CreateChild(desc->name) : scene->CreateNode(desc->name);
    newNode->SetTransform(desc->position, desc->rotation, desc->scale);
    nodeMap[desc] = newNode;

    for (auto it = desc->children.begin(); it != desc->children.end(); ++it)
        InstantiateHierarchy(scene, &*it, nodeMap, newNode);
}

static void InstantiateModels(const NodeDesc* desc, std::map<const NodeDesc*, Node*>& nodeMap)
{
    if (desc->drawableTypeId == TYPEID_STATICMODEL || desc->drawableTypeId == TYPEID_ANIMATEDMODEL)
    {
        Node* node = nodeMap[desc];
        // AnimatedModel derives from StaticModel and SetModel is virtual, so correct function will be called
        StaticModel* modelComp = static_cast<StaticModel*>(node->CreateComponent(desc->drawableTypeId));
        modelComp->SetModel(Cache::Load<Model>(desc->model.name));
        for (size_t i = 0; i < desc->materials.size(); ++i)
            modelComp->SetMaterial(i, Cache::Load<Material>(desc->materials[i].name));
        // There is no general support for attributes (as instantiating this way is meant for basic initial import) but assume shadows are wanted
        modelComp->SetCastShadows(true);
    }

    for (auto it = desc->children.begin(); it != desc->children.end(); ++it)
        InstantiateModels(&*it, nodeMap);
}


Node* NodeDesc::Instantiate(Scene* scene) const
{
    if (!scene)
        return nullptr;

    std::map<const NodeDesc*, Node*> nodeMap;
    InstantiateHierarchy(scene, this, nodeMap);
    InstantiateModels(this, nodeMap);
    return nodeMap[this];
}

NodeDesc* NodeDesc::FindRecursive(const std::string& name_)
{
    if (name == name_)
        return this;

    for (auto it = children.begin(); it != children.end(); ++it)
    {
        NodeDesc* childResult = it->FindRecursive(name_);
        if (childResult)
            return childResult;
    }

    return nullptr;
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
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<Model>());
}

bool Model::Load(Stream& src)
{
    ZoneScoped;

    std::string fileId = src.ReadFileID();
    if (fileId == "UMDL")
        return LoadUrho3DModel(*this, src);
    if (fileId != "TMDL")
        return false;

    // Reset previous stored combined buffer allocations if any
    combinedBufferRange = CombinedBufferRange();

    src.Read(&bounds, sizeof(BoundingBox));

    uint32_t numVertices = src.Read<uint32_t>();
    if (!numVertices)
    {
        LOGERROR("Can not load a model without vertices");
        return false;
    }

    uint32_t numIndices = src.Read<uint32_t>();
    bool hasWeights = false;
    
    std::vector<VertexElement> elements(src.ReadVLE());
    for (auto it = elements.begin(); it != elements.end(); ++it)
    {
        it->type = (ElementType)src.Read<uint8_t>();
        it->semantic = (ElementSemantic)src.Read<uint8_t>();
        it->index = src.Read<uint8_t>();
        if (it->semantic == SEM_BLENDWEIGHTS)
            hasWeights = true;
    }

    size_t vertexSize = VertexBuffer::CalculateVertexSize(elements);
    size_t vertexDataSize = numVertices * vertexSize;

    AutoArrayPtr<uint8_t> vertexData = new uint8_t[numVertices * vertexSize];
    if (src.Read(vertexData.Get(), vertexDataSize) != vertexDataSize)
        return false;

    RefArrayPtr<uint8_t> indexData;
    uint32_t indexSize = numVertices <= 65536 ? sizeof(uint16_t) : sizeof(uint32_t);
    size_t indexDataSize = 0;

    if (numIndices)
    {
        indexDataSize = numIndices * indexSize;
        indexData = new uint8_t[indexDataSize];
        if (src.Read(indexData.Get(), indexDataSize) != indexDataSize)
            return false;
    }

    // CPU-only models (e.g. occluders) have only positions, marked with a special semantic index, and need no GPU buffers
    bool cpuOnly = elements.size() == 1 && elements[0].index == CPU_DATA_ONLY;
    bool useCombined = !cpuOnly && numVertices <= COMBINEDBUFFER_VERTICES && numIndices <= COMBINEDBUFFER_INDICES && !hasWeights;

    // Allocate position-only CPU vertex data
    RefArrayPtr<Vector3> cpuPositionData;
    if (elements[0].type == ELEM_VECTOR3 && elements[0].semantic == SEM_POSITION)
    {
        cpuPositionData = new Vector3[numVertices];
        for (size_t i = 0; i < numVertices; ++i)
            cpuPositionData[i] = *reinterpret_cast<Vector3*>(vertexData.Get() + i * vertexSize);
    }

    RefPtr<VertexBuffer> vertexBuffer;
    RefPtr<IndexBuffer> indexBuffer;

    // Fill either own or combined buffer data
    if (useCombined)
    {
        CombinedBuffer* combined = CombinedBuffer::Allocate(elements, numVertices, numIndices);

        combined->FillVertices(numVertices, vertexData.Get(), &combinedBufferRange);
        vertexBuffer = combined->GetVertexBuffer();

        if (numIndices)
        {
            combined->FillIndices(numIndices, indexData, indexSize, combinedBufferRange.firstVertex, &combinedBufferRange);
            indexBuffer = combined->GetIndexBuffer();
        }

        SetCombinedBuffer(combined);
    }
    else if (!cpuOnly)
    {
        vertexBuffer = new VertexBuffer();
        vertexBuffer->Define(USAGE_DEFAULT, numVertices, elements, vertexData);
        
        if (numIndices)
        {
            indexBuffer = new IndexBuffer();
            indexBuffer->Define(USAGE_DEFAULT, numIndices, indexSize, indexData);
        }
    }

    uint32_t drawStartAdjust = indexBuffer ?
        (combinedBuffer ? combinedBufferRange.firstIndex : 0) :
        (combinedBuffer ? combinedBufferRange.firstVertex : 0);

    geometries.resize(src.ReadVLE());
    for (auto it = geometries.begin(); it != geometries.end(); ++it)
    {
        it->resize(src.ReadVLE());
        for (auto gIt = it->begin(); gIt != it->end(); ++gIt)
        {
            Geometry* geom = new Geometry();
            geom->drawStart = src.Read<uint32_t>();
            geom->drawCount = src.Read<uint32_t>();
            geom->lodDistance = src.Read<float>();
            geom->vertexBuffer = vertexBuffer;
            geom->indexBuffer = indexBuffer;
            geom->cpuPositionData = cpuPositionData;
            geom->cpuIndexData = indexData;
            geom->cpuIndexSize = indexSize;
            geom->cpuDrawStart = geom->drawStart;
            geom->drawStart += drawStartAdjust;
            *gIt = geom;
        }
    }

    // Read skinning and skeleton data if has bones
    skeleton = NodeDesc();
    skinData.resize(src.ReadVLE());
    skinIndices.clear();

    if (skinData.size())
    {
        for (size_t i = 0; i < skinData.size(); ++i)
        {
            src.Read(&skinData[i], sizeof(BoundingBox) + sizeof(Matrix3x4) + sizeof(StringHash));
            skinIndices[skinData[i].nameHash] = (uint32_t)i;
        }

        skeleton.Load(src);
    }

    return true;
}

bool Model::Save(Stream& dest)
{
    VertexBuffer* vertexBuffer = nullptr;
    IndexBuffer* indexBuffer = nullptr;

    for (size_t i = 0; i < geometries.size(); ++i)
    {
        for (size_t j = 0; j < geometries[i].size(); ++j)
        {
            Geometry* geom = geometries[i][j];
            if (!geom)
            {
                LOGERROR("Model must not have null geometries when saving in TMDL format");
                return false;
            }
            if (!vertexBuffer)
                vertexBuffer = geom->vertexBuffer;
            else if (geom->vertexBuffer != vertexBuffer)
            {
                LOGERROR("Model must not have multiple vertex buffers when saving in TMDL format");
                return false;
            }
            if (!indexBuffer)
                indexBuffer = geom->indexBuffer;
            else if (geom->indexBuffer != indexBuffer)
            {
                LOGERROR("Model must not have multiple index buffers when saving in TMDL format");
                return false;
            }
        }
    }

    if (geometries.empty() || geometries[0].empty())
    {
        LOGERROR("Saving an empty model is not allowed");
        return false;
    }

    dest.WriteFileID("TMDL");
    dest.Write(&bounds, sizeof(BoundingBox));

    uint32_t numVertices = 0;
    uint32_t numIndices = 0;
    Geometry* firstGeom = geometries[0][0];

    if (vertexBuffer)
    {
        numVertices = combinedBuffer ? combinedBufferRange.numVertices : (uint32_t)vertexBuffer->NumVertices();
        numIndices = indexBuffer ? (combinedBuffer ? combinedBufferRange.numIndices : (uint32_t)indexBuffer->NumIndices()) : 0;
    }
    else
    {
        // CPU-only occluder model
        if (firstGeom->cpuIndexData)
        {
            numIndices = firstGeom->drawStart + firstGeom->drawCount;
            numVertices = FindNumVertices(firstGeom->cpuIndexData, numIndices, firstGeom->cpuIndexSize);
        }
        else
        {
            numVertices = firstGeom->drawStart + firstGeom->drawCount;
            numIndices = 0;
        }
    }

    dest.Write(numVertices);
    dest.Write(numIndices);

    if (vertexBuffer)
    {
        size_t firstVertex = combinedBuffer ? combinedBufferRange.firstVertex : 0;

        const std::vector<VertexElement>& elements = vertexBuffer->Elements();
        dest.WriteVLE((uint32_t)elements.size());
        for (auto it = elements.begin(); it != elements.end(); ++it)
        {
            dest.Write((uint8_t)it->type);
            dest.Write((uint8_t)it->semantic);
            dest.Write((uint8_t)it->index);
        }
        size_t vertexDataSize = numVertices * vertexBuffer->VertexSize();
        AutoArrayPtr<uint8_t> vertexData = new uint8_t[vertexDataSize];
        vertexBuffer->StoreGPUData(vertexData, firstVertex, numVertices);
        dest.Write(vertexData, vertexDataSize);
    }
    else if (numVertices)
    {
        dest.WriteVLE(1);
        dest.Write((uint8_t)ELEM_VECTOR3);
        dest.Write((uint8_t)SEM_POSITION);
        dest.Write((uint8_t)CPU_DATA_ONLY);
        dest.Write(firstGeom->cpuPositionData, numVertices * sizeof(Vector3));
    }

    if (indexBuffer)
    {
        size_t firstIndex = combinedBuffer ? combinedBufferRange.firstIndex : 0;
        int indexDelta = combinedBuffer ? -(int)combinedBufferRange.firstVertex : 0;
        // If model uses a combined buffer, but would fit into 16-bit indices, downconvert now
        uint32_t saveIndexSize = numVertices <= 65536 ? sizeof(uint16_t) : sizeof(uint32_t);
        size_t indexDataSize = numIndices * saveIndexSize;

        if (saveIndexSize == indexBuffer->IndexSize())
        {
            AutoArrayPtr<uint8_t> indexData = new uint8_t[indexDataSize];
            indexBuffer->StoreGPUData(indexData, firstIndex, numIndices);
            AdjustIndices(indexData, numIndices, saveIndexSize, indexDelta);
            dest.Write(indexData, indexDataSize);
        }
        else
        {
            AutoArrayPtr<uint8_t> tempIndexData = new uint8_t[numIndices * indexBuffer->IndexSize()];
            AutoArrayPtr<uint8_t> indexData = new uint8_t[indexDataSize];
            indexBuffer->StoreGPUData(tempIndexData, firstIndex, numIndices);
            ConvertIndices(indexData, saveIndexSize, tempIndexData, indexBuffer->IndexSize(), numIndices, indexDelta);
            dest.Write(indexData, indexDataSize);
        }
    }
    else if (numIndices)
    {
        uint32_t saveIndexSize = numVertices <= 65536 ? sizeof(uint16_t) : sizeof(uint32_t);
        size_t indexDataSize = numIndices * saveIndexSize;

        if (saveIndexSize == firstGeom->cpuIndexSize)
            dest.Write(firstGeom->cpuIndexData, indexDataSize);
        else
        {
            AutoArrayPtr<uint8_t> indexData = new uint8_t[indexDataSize];
            ConvertIndices(indexData, saveIndexSize, firstGeom->cpuIndexData, firstGeom->cpuIndexSize, numIndices);
            dest.Write(indexData, indexDataSize);
        }
    }

    int drawStartAdjust = indexBuffer ?
        (combinedBuffer ? -(int)combinedBufferRange.firstIndex : 0) :
        (combinedBuffer ? -(int)combinedBufferRange.firstVertex : 0);

    dest.WriteVLE((uint32_t)geometries.size());
    for (auto it = geometries.begin(); it != geometries.end(); ++it)
    {
        dest.WriteVLE((uint32_t)it->size());
        for (auto lIt = it->begin(); lIt != it->end(); ++lIt)
        {
            Geometry* geom = lIt->Get();
            dest.Write(geom->drawStart + drawStartAdjust);
            dest.Write(geom->drawCount);
            dest.Write(geom->lodDistance);
        }
    }

    dest.WriteVLE((uint32_t)skinData.size());
    if (skinData.size())
    {
        for (auto it = skinData.begin(); it != skinData.end(); ++it)
            dest.Write(&it->bounds, sizeof(BoundingBox) + sizeof(Matrix3x4) + sizeof(StringHash));
        skeleton.Save(dest);
    }

    return true;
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

void Model::SetGeometry(size_t index, size_t lodLevel, Geometry* geometry)
{
    if (index < geometries.size() && lodLevel < geometries[index].size())
        geometries[index][lodLevel] = geometry;
}

void Model::SetBounds(const BoundingBox& bounds_)
{
    bounds = bounds_;
}

void Model::SetSkeleton(const NodeDesc& skeleton_)
{
    skeleton = skeleton_;
}

void Model::SetSkinData(const std::vector<SkinBoneData>& skinData_)
{
    skinData = skinData_;
    skinIndices.clear();
    for (size_t i = 0; i < skinData.size(); ++i)
        skinIndices[skinData[i].nameHash] = (uint32_t)i;
}

void Model::SetCombinedBuffer(CombinedBuffer* buffer)
{
    if (buffer == combinedBuffer)
        return;

    if (combinedBuffer)
    {
        CombinedBuffer* oldBuffer = combinedBuffer;
        combinedBuffer.Reset();
        oldBuffer->FreeIfUnused();
    }

    combinedBuffer = buffer;
}

Geometry* Model::GetGeometry(size_t index, size_t lodLevel)
{
    return index < geometries.size() && lodLevel < geometries[index].size() ? geometries[index][lodLevel] : nullptr;
}
