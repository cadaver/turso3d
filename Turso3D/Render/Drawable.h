// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/SmallArray.h"
#include "../Gfx/GfxDefs.h"
#include "../Scene/Component.h"
#include "../Scene/Scene.h"

class Camera;
class DebugRenderer;
class IndexBuffer;
class Pass;
class VertexBuffer;
class Material;
class Octree;
struct BatchResult;
struct Ray;
struct RaycastResult;
struct MainBatchResult;
struct Octant;

/// Description of indexed or non-indexed geometry with a draw range and optional CPU-side data for raycasting and use in occlusion or physics collision meshes.
struct Geometry : public RefCounted
{
    Geometry();
    ~Geometry();

    /// Return ray hit distance in local space using the CPU-side data, or M_MAX_FLOAT if no hit or no CPU-side data.
    float HitDistance(const Ray& ray, Vector3* outNormal = nullptr) const;

    RefPtr<VertexBuffer> vertexBuffer;
    /// Index buffer, or null for non-indexed geometry.
    RefPtr<IndexBuffer> indexBuffer;
    /// First index, or first vertex for non-indexed geometry, in the GPU buffers. May be offset into a combined buffer shared by several models.
    uint32_t drawStart;
    /// Number of indices, or vertices for non-indexed geometry.
    uint32_t drawCount;
    /// Distance from which this LOD level is used.
    float lodDistance;
    /// CPU-side vertex positions, or null if not retained.
    RefArrayPtr<Vector3> cpuPositionData;
    /// CPU-side index data, or null if not retained or non-indexed.
    RefArrayPtr<uint8_t> cpuIndexData;
    /// CPU-side index size in bytes.
    uint32_t cpuIndexSize;
    /// First index or vertex in the CPU-side data.
    uint32_t cpuDrawStart;
};

/// A drawable's source per-subgeometry (drawcall) data; includes geometry and material.
struct SourceBatch
{
    SourceBatch();
    ~SourceBatch();

    Geometry* geometry;
    RefPtr<Material> material;
};

/// Stored subgeometry and transform data for occlusion. Assumed to be rendered fully opaque.
struct OccluderBatch
{
    const Matrix3x4* transform;
    const Geometry* geometry;
    CullMode cullMode;
};

static const uint16_t DEFAULT_VIEWLAYER = 0x1;
static const uint16_t DEFAULT_VIEWMASK = 0xffff;

// Drawable flag bits. Subclasses may define more.
static const uint16_t DB_CASTSHADOWS = 0x1;
static const uint16_t DB_OCCLUDER = 0x2;

/// Base class for components that insert into an Octree for rendering. They don't animate autonomously, except for LOD changes and billboard sorting when the camera moves.
class Drawable : public Component
{
    OBJECT(TYPEID_DRAWABLE, Drawable);

    friend class Octree;

public:
    Drawable();
    ~Drawable() override;

    static void Register();

    /// Set max distance from camera at which is rendered. 0 is unlimited.
    void SetMaxDistance(float distance) { maxDistance = distance; }
    /// Set view layer bits, which are tested against the camera's view mask. Set zero to make invisible in all cameras.
    void SetViewLayer(uint16_t layer) { viewLayer = layer; }
    void SetCastShadows(bool enable) { SetDrawableBit(DB_CASTSHADOWS, enable); }
    /// Set whether to rasterize into the occlusion buffer to hide other drawables.
    void SetOccluder(bool enable);

    const Matrix3x4& WorldTransform() const { return scene->worldTransforms[id]; }
    const BoundingBox& WorldBounds() const { return scene->worldBounds[id]; }
    Octant* GetOctant() const { return octant; }
    const SmallArray<SourceBatch, 1>& Batches() const { return batches; }
    float MaxDistance() const { return maxDistance; }
    uint16_t ViewLayer() const { return viewLayer; }
    bool CastShadows() const { return drawableBits & DB_CASTSHADOWS; }
    bool IsOccluder() const { return drawableBits & DB_OCCLUDER; }
    /// Return whether was visible in any camera on the current or previous frame.
    bool IsVisible() const;

    /// Move to another octant. Called by Octree.
    void SetOctant(Octant* newOctant);
    /// Clear the octant without removing from its drawable list. Called by Octree on destruction.
    void ResetOctant();

    void SetDrawableBit(uint16_t bit, bool set)
    {
        if (set)
            drawableBits |= bit;
        else
            drawableBits &= ~bit;
    }

    void SetScene(Scene* scene, uint32_t id, uint32_t oldId = 0) override;
    /// Recalculate the bounding box and check if it's outside current octant. If so, queue reinsertion. Must be implemented.
    virtual void PostTransformUpdate(uint32_t threadIndex) = 0;
    /// Record main view batches. Must be implemented.
    virtual void PrepareRender(uint32_t threadIndex, MainBatchResult& result, Camera* camera) = 0;
    /// Record shadow map batches. Default is no shadow rendering.
    virtual void PrepareShadowRender(uint32_t threadIndex, BatchResult& result, Camera* camera);
    /// Add geometry for occlusion buffer rasterization and return number of triangles. Default is no occlusion rendering.
    virtual uint32_t AddOccluderBatches(std::vector<OccluderBatch>& dest) const;
    /// Test ray against self and record possible hit. Default tests the world bounding box.
    virtual void Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance) const;
    /// Add debug geometry to be rendered. By default adds the bounding box.
    virtual void RenderDebug(DebugRenderer* debug) const;

protected:
    Octant* octant;
    SmallArray<SourceBatch, 1> batches;
    float maxDistance;
    uint16_t viewLayer;
    uint16_t drawableBits;
};
