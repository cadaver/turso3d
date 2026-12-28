// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/SmallArray.h"
#include "../Gfx/GfxDefs.h"
#include "../Scene/Component.h"
#include "../Scene/Scene.h"

class Camera;
class DebugRenderer;
class Pass;
class Material;
class Octree;
class View;
struct BatchResult;
struct Geometry;
struct Ray;
struct RaycastResult;
struct MainBatchResult;
struct Octant;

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

// Drawable flag bits. Subclasses may define more and bit meanings may overlap.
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
    SmallArray<SourceBatch, 1>& Batches() { return batches; }
    float MaxDistance() const { return maxDistance; }
    uint16_t ViewLayer() const { return viewLayer; }
    bool CastShadows() const { return drawableBits & DB_CASTSHADOWS; }
    bool IsOccluder() const { return drawableBits & DB_OCCLUDER; }
    /// Return whether was visible in any camera on the current or previous frame.
    bool IsVisible() const;
    /// Return whether was visible in any camera on the current frame. Valid only after view update.
    bool IsVisibleThisFrame() const;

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
    virtual void PrepareShadowRender(uint32_t threadIndex, BatchResult& result, Camera* camera, Camera* shadowCamera);
    /// Add geometry for occlusion buffer rasterization and return number of triangles. Default is no occlusion rendering.
    virtual uint32_t AddOccluderBatches(std::vector<OccluderBatch>& dest) const;
    /// Return local space bounding box if applicable.
    virtual const BoundingBox& LocalBounds() const;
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
