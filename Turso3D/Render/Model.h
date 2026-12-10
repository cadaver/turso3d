// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "CombinedBuffer.h"
#include "../Gfx/GfxDefs.h"
#include "../IO/StringHash.h"
#include "../Math/BoundingBox.h"
#include "../Math/Matrix3x4.h"
#include "../Resource/Resource.h"
#include "../Resource/ResourceRef.h"

class Model;
class Node;
class Scene;
struct Geometry;

/// Maximum supported skinned bone count by skinning shaders.
static const size_t MAX_BONES = 96;

/// Skinning weight threshold at which a vertex contributes to its bone's bounding box
static const float SKINWEIGHT_BOUNDS_THRESHOLD = 0.5f;

// Bone bounding box size required to contribute to bounding box recalculation
static const float BONE_BOUNDS_THRESHOLD = 0.05f;

// Semantic index to mark model as CPU-only
static const uint8_t CPU_DATA_ONLY = 0xff;

/// Description of a scene node within a model's skeleton or GLTFFile's scene description.
struct NodeDesc
{
    NodeDesc();
    ~NodeDesc();

    /// Load self and children from a binary stream for model's skeleton serialization. Return true on success.
    bool Load(Stream& src);
    /// Save self and children as binary for model's skeleton serialization. Model/material refs are not saved.
    bool Save(Stream& dest) const;

    /// Instantiate into a scene. Create StaticModel or AnimatedModel components based on whether the model has skinning. Return the created node.
    Node* Instantiate(Scene* scene) const;
    /// Find a node desc recursively by name or null if not found. Note risk of pointer invalidation if a parent's child vector is mutated.
    NodeDesc* FindRecursive(const std::string& name);

    /// Node transform in parent space.
    Vector3 position;
    Quaternion rotation;
    Vector3 scale;
    std::string name;
    /// Drawable type. GLTFFile supports StaticModel & AnimatedModel for now. Zero if no drawable in this scene node.
    uint32_t drawableTypeId;
    ResourceRef model;
    std::vector<ResourceRef> materials;
    /// Child nodes.
    std::vector<NodeDesc> children;
};

/// Skinning data for a model's bone.
struct SkinBoneData
{
    /// Bounds in bone space. If minimum vector X is set to M_MAX_FLOAT, does not contribute to the bounding box or raycasts.
    BoundingBox bounds;
    /// Skinning offset matrix.
    Matrix3x4 offsetMatrix;
    /// Bone name hash for matching it to the skeleton.
    StringHash nameHash;
};

typedef std::map<StringHash, uint32_t> SkinIndexMap;

/// %Model resource with subgeometries, LOD levels and skeleton if is skinned.
class Model : public Resource
{
    OBJECT(TYPEID_MODEL, Model);

public:
    Model();
    ~Model();

    static void Register();

    /// Load from binary stream. Urho3D (UMDL) models and Turso3D native (TMDL) are supported, or models from within a GLTF container.
    bool Load(Stream& src) override;
    /// Save into TMDL single vertex/index buffer format. Models with multiple buffers will fail.
    bool Save(Stream& dest) override;

    void SetNumGeometries(size_t num);
    /// Set number of LOD levels for a geometry.
    void SetNumLodLevels(size_t index, size_t num);
    /// Assign a geometry at index and LOD level.
    void SetGeometry(size_t index, size_t lodIndex, Geometry* geometry);
    /// Set local space bounding box.
    void SetBounds(const BoundingBox& bounds);
    /// Set skeleton root node description that contains the whole bone hierarchy as children.
    void SetSkeleton(const NodeDesc& skeleton);
    /// Set the per-bone skinning data for skinned models.
    void SetSkinData(const std::vector<SkinBoneData>& skinData);
    /// Set the combined buffer that the geometries refer to, keeping it alive while the model exists.
    void SetCombinedBuffer(CombinedBuffer* buffer);

    size_t NumGeometries() const { return geometries.size(); }
    /// Return number of LOD levels of the first geometry.
    size_t NumLodLevels() const { return geometries.size() ? geometries[0].size() : 0; }
    /// Return all LOD levels of a geometry.
    const std::vector<RefPtr<Geometry> >& LodGeometries(size_t index) { return geometries[index]; }
    /// Return geometry by index and LOD level, or null if out of range.
    Geometry* GetGeometry(size_t index, size_t lodLevel);
    const BoundingBox& Bounds() const { return bounds; }
    /// Return skeleton root node description, which contains the whole bone hierarchy as children. Significant only for skinned models.
    const NodeDesc& Skeleton() const { return skeleton; }
    /// Return per-bone skinning data. Empty for non-skinned models.
    const std::vector<SkinBoneData>& SkinData() const { return skinData; }
    /// Return mapping of bone name hashes to skin matrix indices.
    const SkinIndexMap& SkinIndices() const { return skinIndices; }

    CombinedBuffer* GetCombinedBuffer() const { return combinedBuffer; }
    /// This should be used to record the allocations when adding the model's data to CombinedBuffer, so it can be saved properly.
    CombinedBufferRange& GetCombinedBufferRange() { return combinedBufferRange; }

private:
    BoundingBox bounds;
    std::vector<std::vector<RefPtr<Geometry> > > geometries;
    NodeDesc skeleton;
    std::vector<SkinBoneData> skinData;
    SkinIndexMap skinIndices;
    RefPtr<CombinedBuffer> combinedBuffer;
    CombinedBufferRange combinedBufferRange;
};
