// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Gfx/GfxDefs.h"
#include "../IO/StringHash.h"
#include "../Math/BoundingBox.h"
#include "../Math/Matrix3x4.h"
#include "../Resource/Resource.h"

#include <set>

class VertexBuffer;
class IndexBuffer;
struct Geometry;

/// Description of a vertex buffer during model loading.
struct VertexBufferDesc
{
    std::vector<VertexElement> vertexElements;
    uint32_t numVertices;
    uint32_t vertexSize;
    RefArrayPtr<uint8_t> vertexData;
    RefArrayPtr<Vector3> cpuPositionData;
};

/// Description of an index buffer during model loading.
struct IndexBufferDesc
{
    uint32_t indexSize;
    uint32_t numIndices;
    RefArrayPtr<uint8_t> indexData;
};

/// Description of a subgeometry during model loading.
struct GeometryDesc
{
    float lodDistance;
    uint32_t vbRef;
    uint32_t ibRef;
    uint32_t drawStart;
    uint32_t drawCount;
};

/// Description of a skinned model's bone. Includes initial position, bounds and inverse bind pose (offset) matrix.
struct ModelBone
{
    ModelBone();
    ~ModelBone();

    std::string name;
    StringHash nameHash;
    Vector3 initialPosition;
    Quaternion initialRotation;
    Vector3 initialScale;
    /// Inverse bind pose matrix, from model space to bone space.
    Matrix3x4 offsetMatrix;
    /// Bounding sphere radius in bone space.
    float radius;
    /// Bounding box in bone space, used for the skinned model's bounds and raycasts.
    BoundingBox bounds;
    /// Parent bone index. The root bone refers to itself.
    size_t parentIndex;
    /// Whether the bone's bounding box is used for the skinned model's bounds and raycasts. False for the root bone and for bones with negligible bounds.
    bool useBounds;
};

/// Utility class for combining vertex and index buffers with same format from several models for optimized rendering.
class CombinedBuffer : public RefCounted
{
public:
    CombinedBuffer(const std::vector<VertexElement>& elements, uint32_t key);
    ~CombinedBuffer();

    /// Append vertices. Return false if there is not enough room.
    bool FillVertices(uint32_t numVertices, const void* data);
    /// Append indices. Return false if there is not enough room.
    bool FillIndices(uint32_t numIndices, const void* data);
    /// Remove from the shared buffer list if no models refer to this buffer anymore.
    void FreeIfUnused();

    uint32_t UsedVertices() const { return usedVertices; }
    uint32_t UsedIndices() const { return usedIndices; }
    VertexBuffer* GetVertexBuffer() const { return vertexBuffer; }
    IndexBuffer* GetIndexBuffer() const { return indexBuffer; }
    uint32_t Key() const { return key; }

    /// Return an existing buffer with the same vertex format and enough room, or create a new one.
    static CombinedBuffer* Allocate(const std::vector<VertexElement>& vertexElements, uint32_t numVertices, uint32_t numIndices);
    /// Release all shared buffers. Called on Gfx uninitialization.
    static void FreeAll();

private:
    RefPtr<VertexBuffer> vertexBuffer;
    RefPtr<IndexBuffer> indexBuffer;
    uint32_t usedVertices;
    uint32_t usedIndices;
    uint32_t key;

    static std::map<uint32_t, std::vector<RefPtr<CombinedBuffer> > > buffers;
};

/// %Model resource with subgeometries, LOD levels and skeleton if is skinned.
class Model : public Resource
{
    OBJECT(TYPEID_MODEL, Model);

public:
    Model();
    ~Model();

    static void Register();

    bool Load(Stream& source) override;

    void SetNumGeometries(size_t num);
    /// Set number of LOD levels for a geometry.
    void SetNumLodLevels(size_t index, size_t num);
    /// Set local space bounding box.
    void SetBounds(const BoundingBox& bounds);
    void SetBones(const std::vector<ModelBone>& bones);

    size_t NumGeometries() const { return geometries.size(); }
    /// Return number of LOD levels of the first geometry.
    size_t NumLodLevels() const { return geometries.size() ? geometries[0].size() : 0; }
    /// Return all LOD levels of a geometry.
    const std::vector<RefPtr<Geometry> >& LodGeometries(size_t index) { return geometries[index]; }
    /// Return geometry by index and LOD level, or null if out of range.
    Geometry* GetGeometry(uint32_t index, uint32_t lodLevel);
    const BoundingBox& Bounds() const { return bounds; }
    const std::vector<ModelBone>& Bones() const { return bones; }

private:
    void ApplyBoneMappings(const GeometryDesc& geomDesc, const std::vector<VertexBufferDesc>& vbDescs, const std::vector<IndexBufferDesc>& ibDescs, const std::vector<uint32_t>& boneMappings, std::set<std::pair<uint32_t, uint32_t> >& processedVertices);

    BoundingBox bounds;
    std::vector<ModelBone> bones;
    std::vector<std::vector<RefPtr<Geometry> > > geometries;
    RefPtr<CombinedBuffer> combinedBuffer;
};
