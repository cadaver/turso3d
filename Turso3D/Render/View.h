// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Batch.h"
#include "../Math/Frustum.h"

#include <atomic>

class Camera;
class FrameBuffer;
class Light;
class OcclusionBuffer;
class Pass;
class Scene;
class UniformBuffer;
class VertexBuffer;
struct CopyDrawableDataTask;
struct CullLightsTask;
struct CullOctantsTask;
struct Geometry;
struct LightData;
struct Octant;
struct ProcessDrawablesTask;
struct ShadowMap;
struct ShadowView;
struct SortBatchesTask;

static const uint32_t NUM_CLUSTER_X = 16;
static const uint32_t NUM_CLUSTER_Y = 8;
static const uint32_t NUM_CLUSTER_Z = 8;
static const uint32_t MAX_LIGHTS = 255;
static const uint32_t MAX_LIGHTS_CLUSTER = 16;

static const uint32_t TU_SHADOWCASCADE = 8;
static const uint32_t TU_SHADOWATLAS = 9;
static const uint32_t TU_FACESELECTION1 = 10;
static const uint32_t TU_FACESELECTION2 = 11;
static const uint32_t TU_LIGHTCLUSTERDATA = 12;
/// Texture buffer of skin matrices for instanced skinning. Must match the number postfix of the sampler in Transform.glsl.
static const uint32_t TU_SKINMATRIXBUFFER = 13;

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

/// Forward+ light 3D grid element with frustum and number of lights / light distances collected so far.
struct ClusterCullData
{
    Frustum frustum;
    uint32_t numLights;
    float distances[16];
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

/// %Scene rendering view. Records draw calls from visible drawables from a camera viewpoint and renders them.
class View
{
    friend struct CopyDrawableDataTask;
    friend struct CullLightsTask;
    friend struct CullOctantsTask;
    friend struct ProcessDrawablesTask;
    friend struct SortBatchesTask;

public:
    View();
    ~View();

    /// Reset view for new scene to prevent incorrect directional light shadow focusing for 1 frame.
    void ResetLastBounds();
    /// Prepare an updated scene for rendering with the specified camera. Optionally supply a shadow map and a software occlusion buffer, and whether to collect bounding boxes rejected by occlusion. Updates the scene's octree first.
    void Update(Scene* scene, Camera* camera, ShadowMap* shadowMap = nullptr, OcclusionBuffer* occlusionBuffer = nullptr, bool collectOccluded = false);
    /// Upload per-object data and render shadowcasters. Shadow views that have stayed static from last frame are skipped. Re-bind your main framebuffer afterward.
    void RenderShadowMaps(float depthBiasMul = 1.0f, float slopeScaleBiasMul = 1.0f);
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
    void FinalizeBatches();
    void ResizePerObjectData();
    bool QueueCullOctantsTask(Octant* octant, uint8_t planeMask);
    void QueueCopyDrawableDataTask(size_t& taskIdx, const BatchResult& result);
    void QueueSortBatchesTask(size_t& taskIdx, std::vector<Batch>& batches, uint32_t instanceWritePos, bool byDistance = false, uint32_t billboardWritePos = M_MAX_UINT);
    void UpdatePerViewUniforms(Camera* camera, bool isMainView);
    void UpdatePerObjectBuffers();
    void UpdateLightBuffers();
    void BindLightBuffers();
    void RenderBatches(const std::vector<Batch>& batches, uint32_t& batchCount, uint32_t& triangleCount);
    void DefineClusterFrustums();
    void DefineFaceSelectionTextures();

    Scene* scene;
    Camera* camera;
    ShadowMap* shadowMap;
    OcclusionBuffer* occlusionBuffer;
    Frustum frustum;
    Matrix4 projectionMatrix;
    Matrix3x4 viewMatrix;
    uint16_t viewMask;
    Matrix4 lastClusterFrustumProj;
    bool clusterFrustumsDirty;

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

    AutoArrayPtr<LightData> lightData;
    AutoArrayPtr<ClusterCullData> clusterCullData;
    AutoArrayPtr<uint8_t> clusterData;

    std::vector<AutoPtr<CullOctantsTask> > cullOctantsTasks;
    std::vector<AutoPtr<ProcessDrawablesTask> > processDrawablesTasks;
    std::vector<AutoPtr<CopyDrawableDataTask> > copyDrawableDataTasks;
    std::vector<AutoPtr<SortBatchesTask> > sortBatchesTasks;
    std::vector<AutoPtr<CullLightsTask> > cullLightsTasks;
};
