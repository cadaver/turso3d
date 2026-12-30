// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Batch.h"
#include "LightClusters.h"
#include "../Math/Frustum.h"
#include "../Math/IntRect.h"

#include <atomic>

class Camera;
class Light;
class OcclusionBuffer;
class Scene;
struct CopyDrawableDataTask;
struct CullOctantsTask;
struct Octant;
struct ProcessDrawablesTask;
struct ShadowMap;
struct ShadowView;
struct SortBatchesTask;

static const uint32_t MAX_DRAWABLE_BATCH_OCTANTS = 16;

/// %Batch of drawables, possibly from several octants, to process in one task.
struct DrawableBatch
{
    DrawableBatch() :
        numOctants(0),
        numDrawables(0)
    {
    }

    std::pair<Octant*, uint8_t> octants[MAX_DRAWABLE_BATCH_OCTANTS];
    uint32_t numOctants;
    uint32_t numDrawables;
};

/// %Scene rendering stats.
struct ViewStats
{
    std::string ToString() const;

    uint32_t opaqueBatches;
    uint32_t alphaBatches;
    uint32_t shadowBatches;
    uint32_t opaqueInstances;
    uint32_t alphaInstances;
    uint32_t shadowInstances;
    uint32_t opaqueTriangles;
    uint32_t alphaTriangles;
    uint32_t shadowTriangles;
    uint32_t occluders;
    uint32_t occluderTriangles;
    uint32_t lights;
    uint32_t visibleShadowViews;
    uint32_t renderedShadowViews;
};

/// %Scene rendering view. Collects draw calls from visible drawables from a camera viewpoint and renders them.
class View
{
    friend struct CullOctantsTask;
    friend struct ProcessDrawablesTask;

public:
    View();
    ~View();

    /// Reset view for new scene to prevent incorrect directional light shadow focusing for 1 frame.
    void ResetLastBounds();
    /// Collect visible drawables and their draw calls from an updated scene with the specified camera. Optionally supply a shadow map and a software occlusion buffer, whether to collect bounding boxes rejected by occlusion, and whether to constrain the view by a scissor rect. Updates the scene's octree first.
    void Update(Scene* scene, Camera* camera, ShadowMap* shadowMap = nullptr, OcclusionBuffer* occlusionBuffer = nullptr, bool collectOccluded = false, const IntRect& scissor = IntRect::ZERO, const Frustum* customFrustum = nullptr);
    /// Upload per-object data and render shadowcasters. Shadow views that have stayed static from last frame are skipped. Re-bind your main framebuffer afterward.
    void RenderShadowMaps(float depthBiasMul = 1.0f, float slopeScaleBiasMul = 1.0f);
    /// Render linked temporary views. Shadowcasters should be rendered first. Re-bind your main framebuffer afterward.
    void RenderLinkedViews();
    /// Render both opaque and transparent batches sequentially to the same framebuffer.
    void Render();
    /// Upload per-object data (if not uploaded by shadow rendering) and light data, clear to fog color and render opaque batches. Must be rendered first before transparencies, as otherwise light data is not current.
    void RenderOpaque();
    /// Render transparent batches separately.
    void RenderAlpha();

    /// Return the render stats after rendering.
    const ViewStats& Stats() const { return stats; }
    Scene* GetScene() const { return scene; }
    Camera* GetCamera() const { return camera; }
    /// Whether occlusion was tested during the last Update().
    bool OcclusionActive() const { return occlusionActive; }
    /// Return occluded octant & drawable bounding boxes for debug drawing if collectOccluded was specified.
    std::vector<const BoundingBox*> OccludedBounds() const;
    /// Return linked views, which can be inspected for their own rendering stats.
    const std::vector<std::pair<View*, FrameBuffer*> >& LinkedViews() const { return linkedViews; }
    /// Return combined stats string of this view and linked views, with each on their own row.
    std::string CombinedStatsString() const;

    /// Reserve a temporary view linked to this view and update it immediately. It will use the same shadow map, optionally use the same occlusion buffer, and will be rendered to the specified framebuffer during RenderLinkedViews(). Used for reflections.
    View* AddLinkedView(Camera* viewCamera, FrameBuffer* dest, bool useOcclusion = false, const IntRect& scissor = IntRect::ZERO, const Frustum* customFrustum = nullptr);
    /// Reserve a non-linked temporary view for rendering.
    static View* GetTemporaryView();
    /// Reset temporary views for the next frame. Called by Gfx::Present().
    static void ResetTemporaryViews();
    /// Free all temporary views.
    static void FreeTemporaryViews();

private:
    void InitTasks();
    void PrepareOcclusion();
    bool IsOctantVisible(uint32_t threadIndex, Octant* octant, uint8_t& planeMask);
    void CullOctants(uint32_t threadIndex, Octant* octant, uint8_t planeMask);
    void CullOctantsRecursive(uint32_t threadIndex, DrawableBatch& batch, Octant* octant, uint8_t planeMask);
    void AddDrawables(uint32_t threadIndex, DrawableBatch& batch, Octant* octant, uint8_t planeMask);
    void FlushDrawableBatch(uint32_t threadIndex, DrawableBatch& batch);
    void ProcessDrawables(uint32_t threadIndex, const DrawableBatch& batch);
    void FinalizeLights();
    void AddShadowViews(Light* light, bool used);
    void FinalizeBatches();
    bool QueueCullOctantsTask(Octant* octant, uint8_t planeMask);
    void QueueCopyDrawableDataTask(size_t& taskIdx, const BatchResult& result);
    void QueueSortBatchesTask(size_t& taskIdx, std::vector<Batch>& batches, bool byDistance, uint32_t instanceWritePos = M_MAX_UINT, uint32_t billboardWritePos = M_MAX_UINT);
    void UpdatePerViewUniforms(Camera* camera, bool isMainView);
    void BindLightBuffers();
    void RenderBatches(const std::vector<Batch>& batches, uint32_t& batchCount, uint32_t& triangleCount);

    Scene* scene;
    Camera* camera;
    Camera* lodCamera;
    ShadowMap* shadowMap;
    OcclusionBuffer* occlusionBuffer;
    Frustum frustum;
    IntRect scissorRect;
    uint16_t viewMask;
    bool isLinked;

    /// Selected occluders sorted by pointer, to skip testing them against their own (possibly lower LOD) geometry
    std::vector<Drawable*> sortedOccluders;
    std::vector<std::vector<const BoundingBox*> > occludedBounds;
    bool occlusionActive;
    bool collectOccluded;

    std::atomic<size_t> cullTaskIdx;
    std::atomic<size_t> drawableTaskIdx;
    uint8_t rootLevel;

    /// Visible geometry bounds clipped per directional light cascade, from the last frame.
    BoundingBox lastReceiverBounds[2];
    /// Whether the last frame's receiver bounds were calculated with valid cascade clip bounds.
    bool lastReceiverBoundsValid;
    /// Whether this frame's receiver bounds are being calculated with valid cascade clip bounds.
    bool receiverBoundsValid;
    /// Directional light cascade split distances from the last frame, used to calculate the cascade clip bounds. Zero if no directional light.
    Vector2 lastDirLightSplits;
    std::vector<MainBatchResult> batchResults;
    std::vector<Batch> finalOpaqueBatches;
    std::vector<Batch> finalAlphaBatches;
    ViewStats stats;

    Light* dirLight;
    std::vector<Light*> lights;
    std::vector<ShadowView*> shadowViews;
    LightClusters lightClusters;

    std::vector<std::pair<View*, FrameBuffer*> > linkedViews;

    std::vector<AutoPtr<CullOctantsTask> > cullOctantsTasks;
    std::vector<AutoPtr<ProcessDrawablesTask> > processDrawablesTasks;
    std::vector<AutoPtr<CopyDrawableDataTask> > copyDrawableDataTasks;
    std::vector<AutoPtr<SortBatchesTask> > sortBatchesTasks;
};
