// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "BillboardSet.h"
#include "Light.h"
#include "LightEnvironment.h"
#include "Material.h"
#include "Model.h"
#include "OcclusionBuffer.h"
#include "Octree.h"
#include "ShadowMap.h"
#include "View.h"
#include "../Base/Tasks.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/FrameBuffer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Gfx/TextureBuffer.h"
#include "../Gfx/UniformBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../IO/StringUtils.h"
#include "../Resource/Image.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>
#include <algorithm>
#include <cstring>

static const uint32_t MIN_COPYDRAWABLEDATA_TASK_SIZE = 16;
static const uint32_t MIN_SORTBATCHES_TASK_SIZE = 16;
// Target drawable count for one drawable processing task. Drawables from several octants are combined, and large octants split
static const uint32_t DRAWABLES_TASK_SIZE = 256;
// Octree depth down to which visible subtrees are culled in their own tasks. 2 = up to 8 + 64 tasks
static const uint32_t CULL_TASK_SPLIT_DEPTH = 2;
static const uint32_t MAX_CULL_TASKS = 8 + 64;
static const uint32_t INITIAL_DRAWABLES_TASKS = 64;

/// %Camera, fog and directional light uniforms global to a view.
struct PerViewUniforms
{
    Matrix3x4 viewMatrix;
    Matrix4 viewProjMatrix;
    Matrix3x4 cameraWorldMatrix;
    Vector4 depthParameters;
    Vector4 clusterScreenParams;
    Color ambientColor;
    Color fogColor;
    Vector4 fogParameters;
    Vector4 dirLightDirection;
    Color dirLightColor;
    Vector4 dirLightShadowFade;
    Vector4 dirLightShadowParameters;
    Vector4 dirLightShadowRects[2];
    Matrix4 dirLightShadowMatrices[2];
};

/// %Task for testing octants for visibility and queuing drawable work.
struct CullOctantsTask : public Task
{
    void Run(uint32_t threadIndex) override;

    View* view;
    Octant* octant;
    uint8_t planeMask;
};

/// %Task for visibility testing drawables and collecting their draw calls if visible.
struct ProcessDrawablesTask : public Task
{
    void Run(uint32_t threadIndex) override;

    View* view;
    DrawableBatch batch;
};

/// %Task for copying per-object data after draw calls have been collected.
struct CopyDrawableDataTask : public Task
{
    void Run(uint32_t threadIndex) override;

    const BatchResult* result;
};

/// %Task for sorting a collection of batches by either distance (back to front) or state + coarse front to back.
struct SortBatchesTask : public Task
{
    void Run(uint32_t threadIndex) override;

    std::vector<Batch>* batches;
    uint32_t instanceWritePos;
    uint32_t billboardWritePos;
    bool byDistance;
};

/// %Task for culling lights against the Forward+ 3D grid. Culls one quarter of the XY plane on one Z slice.
struct CullLightsTask : public Task
{
    void Run(uint32_t threadIndex) override;

    View* view;
    uint32_t x;
    uint32_t y;
    uint32_t z;
};

static std::vector<Matrix3x4> instanceMatrixData;
static std::vector<uint8_t> skinMatrixData;
static std::vector<Vector4> skinInstanceData;
static std::vector<BillboardVertex> billboardData;

static bool instanceMatrixDataDirty = false;
static bool skinMatrixDataDirty = false;
static bool skinInstanceDataDirty = false;
static bool billboardDataDirty = false;
static bool perObjectBuffersUploaded = false;

static AutoPtr<VertexBuffer> instanceVertexBuffer;
static AutoPtr<UniformBuffer> skinMatrixBuffer;
static RefPtr<TextureBuffer> skinMatrixTextureBuffer;
static AutoPtr<VertexBuffer> skinInstanceVertexBuffer;
static AutoPtr<UniformBuffer> perViewUniformBuffer;
static AutoPtr<UniformBuffer> lightDataBuffer;
static AutoPtr<Texture> clusterTexture;
static AutoPtr<Texture> faceSelectionTexture1;
static AutoPtr<Texture> faceSelectionTexture2;

std::string ViewStats::ToString() const
{
    return FormatString("Opaque Draws/Inst/Tris %u/%u/%u Alpha Draws/Inst/Tris %u/%u/%u Occluder Draws/Tris %u/%u Lights %u Shadow Views/Draws/Inst/Tris %u/%u/%u/%u",
        opaqueBatches,
        opaqueInstances,
        opaqueTriangles,
        alphaBatches,
        alphaInstances,
        alphaTriangles,
        occluders,
        occluderTriangles,
        lights,
        visibleShadowViews,
        shadowBatches,
        shadowInstances,
        shadowTriangles
    );
}

View::View() :
    clusterFrustumsDirty(true),
    occlusionActive(false),
    lastReceiverBoundsValid(false),
    receiverBoundsValid(false),
    lastDirLightSplits(Vector2::ZERO)
{
    clusterCullData = new ClusterCullData[NUM_CLUSTER_X * NUM_CLUSTER_Y * NUM_CLUSTER_Z];
    clusterData = new uint8_t[MAX_LIGHTS_CLUSTER * NUM_CLUSTER_X * NUM_CLUSTER_Y * NUM_CLUSTER_Z];
    lightData = new LightData[MAX_LIGHTS + 1];
    memset(lightData, 0, (MAX_LIGHTS + 1) * sizeof(LightData));
}

View::~View()
{
}

void View::ResetLastBounds()
{
    lastReceiverBoundsValid = false;
}

void View::Update(Scene* scene_, Camera* camera_, ShadowMap* shadowMap_, OcclusionBuffer* occlusionBuffer_, bool collectOccluded_)
{
    ZoneScoped;

    // Updates need to be started on the main thread, but they will queue threaded work
    assert(IsMainThread());

    // One-time init after number of worker threads is known
    if (!batchResults.size())
        InitTasks();

    // If any View has already uploaded per-object buffer data to GPU this frame or the previous, reset allocations to not append to them
    if (perObjectBuffersUploaded)
    { 
        BatchResult::ResetPerObjectAllocations();
        perObjectBuffersUploaded = false;
    }

    scene = scene_;
    camera = camera_;
    shadowMap = shadowMap_ && shadowMap_->IsInitialized() ? shadowMap_ : nullptr;
    occlusionBuffer = occlusionBuffer_;
    collectOccluded = collectOccluded_;

    // Calculate the directional light cascade clip bounds for this frame's visible geometry bounds. The directional light is not known yet, so use the last frame's cascade splits
    BoundingBox cascadeClipBounds[2];
    receiverBoundsValid = camera && lastDirLightSplits.y > 0.0f;
    if (receiverBoundsValid)
    {
        for (size_t i = 0; i < 2; ++i)
        {
            float minZ = Max(camera->NearClip(), i == 0 ? 0.0f : lastDirLightSplits.x);
            float maxZ = Min(camera->FarClip(), i == 0 ? lastDirLightSplits.x : lastDirLightSplits.y);
            // If the cascade is degenerate, leave the clip bounds undefined, so that no geometry is counted for it
            if (maxZ > minZ)
                cascadeClipBounds[i].Define(camera->WorldSplitFrustum(minZ, maxZ));
        }
    }

    for (auto it = batchResults.begin(); it != batchResults.end(); ++it)
    {
        it->Clear();
        it->shadowMap = shadowMap;
        it->cascadeClipBounds[0] = cascadeClipBounds[0];
        it->cascadeClipBounds[1] = cascadeClipBounds[1];
        it->lastReceiverBounds[0] = lastReceiverBounds[0];
        it->lastReceiverBounds[1] = lastReceiverBounds[1];
        it->lastReceiverBoundsValid = lastReceiverBoundsValid;
    }

    for (auto it = occludedBounds.begin(); it != occludedBounds.end(); ++it)
        it->clear();

    finalOpaqueBatches.clear();
    finalAlphaBatches.clear();
    sortedOccluders.clear();
    occlusionActive = false;
    lights.clear();
    shadowViews.clear();
    dirLight = nullptr;
    memset(&stats, 0, sizeof(ViewStats));

    if (!scene || !camera)
        return;

    frustum = camera->WorldFrustum();
    viewMatrix = camera->ViewMatrix();
    viewMask = camera->ViewMask();

    if (shadowMap)
        shadowMap->Reset();

    // If using occlusion, update octree as a background task
    Octree* octree = scene->GetOctree();
    octree->Update(occlusionBuffer ? true : false);

    // Rasterize occluders before culling, as both octants and drawables are tested against the occlusion buffer
    PrepareOcclusion();
    Tasks::Complete();

    // Drawable processing tasks are acquired from worker threads and can not be allocated during culling.
    // If last frame ran out (and processed the rest inline), allocate more now
    size_t drawableTasksNeeded = drawableTaskIdx.load();
    if (drawableTasksNeeded > processDrawablesTasks.size())
    {
        drawableTasksNeeded += drawableTasksNeeded / 4;
        while (processDrawablesTasks.size() < drawableTasksNeeded)
            processDrawablesTasks.push_back(new ProcessDrawablesTask());
    }

    // Start octant culling from the octree root. Visible subtrees near the root are split into further culling tasks,
    // and visible drawables are combined into batches for processing tasks
    Octant* root = octree->Root();
    rootLevel = root->level;
    cullTaskIdx.store(0);
    drawableTaskIdx.store(0);
    uint8_t rootPlaneMask = 0x3f;
    if (IsOctantVisible(0, root, rootPlaneMask))
        QueueCullOctantsTask(root, rootPlaneMask);

    DefineClusterFrustums();
    Tasks::Complete();

    FinalizeLights();
    FinalizeBatches();
    Tasks::Complete();

    stats.lights = (uint32_t)lights.size() + (dirLight ? 1 : 0);
}

void View::RenderShadowMaps(float depthBiasMul, float slopeScaleBiasMul)
{
    ZoneScoped;

    if (!shadowMap)
        return;

    assert(IsMainThread());

    UpdatePerObjectBuffers();

    for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
    {
        ShadowView* view = *it;
        if (!view->render)
            continue;
        ++stats.renderedShadowViews;

        // Record drawable count & render framenumber for caching
        view->lastNumDrawables = (uint32_t)view->drawables.size();
        view->lastRenderFrame = Gfx::CurrentFrame();

        Light* light = view->light;
        Gfx::SetFrameBuffer(&shadowMap->buffers[light->ShadowTextureIndex()]);
        Gfx::Clear(false, true, view->viewport);
        Gfx::SetViewport(view->viewport);
        Gfx::SetDepthBias(depthBiasMul * light->DepthBias(), slopeScaleBiasMul * light->SlopeScaleBias());

        UpdatePerViewUniforms(&view->shadowCamera, false);
        RenderBatches(view->batchResult.opaqueBatches, stats.shadowBatches, stats.shadowTriangles);
    }

    Gfx::SetDepthBias();
}

void View::Render()
{
    RenderOpaque();
    RenderAlpha();
}

void View::RenderOpaque()
{
    ZoneScoped;

    assert(IsMainThread());

    if (!scene)
        return;

    Gfx::Clear(true, true, Gfx::Viewport(), scene->GetLightEnvironment()->FogColor());
    DefineFaceSelectionTextures();
    UpdatePerObjectBuffers();
    UpdateLightBuffers();
    UpdatePerViewUniforms(camera, true);
    BindLightBuffers();
    RenderBatches(finalOpaqueBatches, stats.opaqueBatches, stats.opaqueTriangles);
}

void View::RenderAlpha()
{
    ZoneScoped;

    assert(IsMainThread());

    if (!scene)
        return;

    UpdatePerViewUniforms(camera, true);
    BindLightBuffers();
    RenderBatches(finalAlphaBatches, stats.alphaBatches, stats.alphaTriangles);
}

std::vector<const BoundingBox*> View::OccludedBounds() const
{
    std::vector<const BoundingBox*> ret;

    for (auto it = occludedBounds.begin(); it != occludedBounds.end(); ++it)
        ret.insert(ret.end(), it->begin(), it->end());

    return ret;
}

void View::InitTasks()
{
    batchResults.resize(Tasks::NumThreads());
    occludedBounds.resize(Tasks::NumThreads());

    // Culling tasks are acquired from worker threads, so preallocate them
    for (uint32_t i = 0; i < MAX_CULL_TASKS + 1; ++i)
        cullOctantsTasks.push_back(new CullOctantsTask());

    for (uint32_t i = 0; i < INITIAL_DRAWABLES_TASKS; ++i)
        processDrawablesTasks.push_back(new ProcessDrawablesTask());

    cullTaskIdx.store(0);
    drawableTaskIdx.store(0);
    rootLevel = 0;

    for (uint32_t z = 0; z < NUM_CLUSTER_Z; ++z)
    {
        for (uint32_t y = 0; y < NUM_CLUSTER_Y; y += NUM_CLUSTER_Y / 2)
        {
            for (uint32_t x = 0; x < NUM_CLUSTER_X; x += NUM_CLUSTER_X / 2)
            {
                CullLightsTask* task = new CullLightsTask();
                task->view = this;
                task->x = x;
                task->y = y;
                task->z = z;
                cullLightsTasks.push_back(task);
            }
        }
    }
}

void View::PrepareOcclusion()
{
    if (!occlusionBuffer || !occlusionBuffer->TriangleBudget())
        return;

    occlusionBuffer->SetView(camera);

    const std::set<Drawable*>& occluders = scene->GetOctree()->Occluders();
    uint32_t triangles = stats.occluderTriangles = occlusionBuffer->SelectOccluders(occluders, camera, frustum, viewMask, M_MAX_UINT);
    if (!triangles)
        return;

    occlusionBuffer->Rasterize();

    sortedOccluders = occlusionBuffer->SelectedOccluders();
    std::sort(sortedOccluders.begin(), sortedOccluders.end());
    stats.occluders = (uint32_t)sortedOccluders.size();
    occlusionActive = true;
}

bool View::IsOctantVisible(uint32_t threadIndex, Octant* octant, uint8_t& planeMask)
{
    if (planeMask)
    {
        planeMask = frustum.IsInsideMasked(octant->contentBounds, planeMask);
        // Terminate if octant completely outside frustum
        if (planeMask == 0xff)
            return false;
    }

    // An occluded octant skips its whole subtree. Bounds containing the camera are always visible.
    if (occlusionActive && !occlusionBuffer->IsVisible(octant->contentBounds))
    {
        if (collectOccluded)
            occludedBounds[threadIndex].push_back(&octant->contentBounds);
        return false;
    }

    return true;
}

void View::CullOctants(uint32_t threadIndex, Octant* octant, uint8_t planeMask)
{
    DrawableBatch batch;
    CullOctantsRecursive(threadIndex, batch, octant, planeMask);

    // Process the remainder, which is less than a full task, inline
    if (batch.numOctants)
        ProcessDrawables(threadIndex, batch);
}

void View::CullOctantsRecursive(uint32_t threadIndex, DrawableBatch& batch, Octant* octant, uint8_t planeMask)
{
    // The octant has already been tested visible
    if (octant->drawables.size())
        AddDrawables(threadIndex, batch, octant, planeMask);

    if (!octant->numChildren)
        return;

    // Near the root, cull visible child subtrees in their own tasks
    bool splitTasks = (uint32_t)(rootLevel - octant->level) < CULL_TASK_SPLIT_DEPTH;

    for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
    {
        Octant* child = octant->children[i];
        if (!child)
            continue;

        uint8_t childPlaneMask = planeMask;
        if (!IsOctantVisible(threadIndex, child, childPlaneMask))
            continue;

        // Leaf octants are not worth a culling task of their own
        if (splitTasks && child->numChildren && QueueCullOctantsTask(child, childPlaneMask))
            continue;

        CullOctantsRecursive(threadIndex, batch, child, childPlaneMask);
    }
}

void View::AddDrawables(uint32_t threadIndex, DrawableBatch& batch, Octant* octant, uint8_t planeMask)
{
    uint32_t numDrawables = (uint32_t)octant->drawables.size();

    std::pair<Octant*, uint8_t>& oct = batch.octants[batch.numOctants++];
    oct.first = octant;
    oct.second = planeMask;
    batch.numDrawables += numDrawables;

    if (batch.numDrawables >= DRAWABLES_TASK_SIZE || batch.numOctants >= MAX_DRAWABLE_BATCH_OCTANTS)
        FlushDrawableBatch(threadIndex, batch);
}

void View::FlushDrawableBatch(uint32_t threadIndex, DrawableBatch& batch)
{
    // Always increment the index so that the needed amount of tasks is known for the next frame
    size_t taskIdx = drawableTaskIdx.fetch_add(1);
    if (taskIdx < processDrawablesTasks.size())
    {
        ProcessDrawablesTask* task = processDrawablesTasks[taskIdx];
        task->view = this;
        task->batch.numOctants = batch.numOctants;
        task->batch.numDrawables = batch.numDrawables;
        for (uint32_t i = 0; i < batch.numOctants; ++i)
            task->batch.octants[i] = batch.octants[i];
        Tasks::Queue(task);
    }
    else
        ProcessDrawables(threadIndex, batch);

    batch.numOctants = 0;
    batch.numDrawables = 0;
}

void View::ProcessDrawables(uint32_t threadIndex, const DrawableBatch& batch)
{
    MainBatchResult& result = batchResults[threadIndex];

    for (uint32_t i = 0; i < batch.numOctants; ++i)
    {
        const std::pair<Octant*, uint8_t>& octant = batch.octants[i];
        const uint32_t* drawableIds = octant.first->drawables.data();
        uint32_t numDrawables = (uint32_t)octant.first->drawables.size();
        uint8_t planeMask = octant.second;

        for (uint32_t j = 0; j < numDrawables; ++j)
        {
            uint32_t id = drawableIds[j];
            const BoundingBox& drawableBounds = scene->worldBounds[id];
            if (planeMask && !frustum.IsInsideMaskedFast(drawableBounds, planeMask))
                continue;
            Drawable* drawable = static_cast<Drawable*>(scene->drawables[id].Get());
            if (!(drawable->ViewLayer() & viewMask))
                continue;
            // Finally test occlusion
            if (occlusionActive && !occlusionBuffer->IsVisible(drawableBounds))
            {
                if (collectOccluded)
                    occludedBounds[threadIndex].push_back(&drawableBounds);
                continue;
            }

            drawable->PrepareRender(threadIndex, result, camera);
        }
    }
}

void View::FinalizeLights()
{
    ZoneScoped;

    for (size_t i = 0; i < batchResults.size(); ++i)
    {
        MainBatchResult& result = batchResults[i];

        for (auto it = result.lights.begin(); it != result.lights.end(); ++it)
        {
            Light* light = *it;
            if (light->Brightness() < M_EPSILON)
                continue;

            if (light->GetLightType() == LIGHT_DIRECTIONAL)
            {
                if (!dirLight || light->GetColor().Average() > dirLight->GetColor().Average())
                    dirLight = light;
            }
            else
                lights.push_back(light);
        }
    }

    // Remember the cascade splits for calculating next frame's cascade clip bounds
    lastDirLightSplits = dirLight ? dirLight->ShadowCascadeSplits() : Vector2::ZERO;

    // Sort localized lights by increasing distance
    std::sort(lights.begin(), lights.end(), [](Light* lhs, Light* rhs) { return lhs->Distance() < rhs->Distance(); });

    // Clamp to maximum supported
    if (lights.size() > MAX_LIGHTS)
        lights.resize(MAX_LIGHTS);

    // Clear per-cluster light data from previous frame, update cluster frustums and bounding boxes if camera changed, then queue light culling tasks
    memset(clusterData, 0, MAX_LIGHTS_CLUSTER * NUM_CLUSTER_X * NUM_CLUSTER_Y * NUM_CLUSTER_Z);
    if (lights.size())
        Tasks::Queue(cullLightsTasks.size(), reinterpret_cast<Task**>(cullLightsTasks.data()));

    stats.visibleShadowViews = 0;

    // Allocate shadow maps and finalize light data; data indexing starts at 1 as 0 is "no light"
    // Also store shadow views for per-object data copying and rendering
    // Note: views must be processed regardless of whether shadow rendering happens, to ensure no per-object data copies (skin matrices) are missed
    if (dirLight)
    {
        // Get visible shadow view stats before finalization, which may drop them due to e.g. shadowcasters being static
        stats.visibleShadowViews += dirLight->NumActiveShadowViews();
        dirLight->FinalizeShadowViews();
        std::vector<ShadowView>& views = dirLight->ShadowViews();
        for (auto it = views.begin(); it != views.end(); ++it)
            shadowViews.push_back(&*it);
    }

    for (size_t i = 0; i < lights.size(); ++i)
    {
        Light* light = lights[i];
        stats.visibleShadowViews += light->NumActiveShadowViews();
        light->FinalizeShadowViews();
        light->FillData(lightData[i + 1], viewMatrix, camera->WorldTransform());
        std::vector<ShadowView>& views = light->ShadowViews();
        for (auto it = views.begin(); it != views.end(); ++it)
            shadowViews.push_back(&*it);
    }
}

void View::FinalizeBatches()
{
    ZoneScoped;

    uint32_t alphaInstanceMatrices = 0;
    uint32_t alphaInstanceWritePos = 0;

    // Combine bounds and alpha instance size from all per-thread results
    lastReceiverBounds[0].Undefine();
    lastReceiverBounds[1].Undefine();
    lastReceiverBoundsValid = receiverBoundsValid;
    for (size_t i = 0; i < batchResults.size(); ++i)
    {
        MainBatchResult& result = batchResults[i];
        alphaInstanceMatrices += result.alphaInstanceDataSize;
        lastReceiverBounds[0].Merge(result.receiverBounds[0]);
        lastReceiverBounds[1].Merge(result.receiverBounds[1]);
    }

    // Convert shadow map batch groups to instanced batches. Only needed for views that actually render
    for (size_t i = 0; i < shadowViews.size(); ++i)
    {
        if (shadowViews[i]->render)
            shadowViews[i]->batchResult.CreateGroupBatches();
    }

    stats.shadowInstances = BatchResult::InstanceMatrixCount() + BatchResult::SkinInstanceCount();

    // Convert main view batch groups to instanced batches
    MainBatchResult::CreateCombinedGroupBatches(finalOpaqueBatches, batchResults);

    stats.opaqueInstances = (BatchResult::InstanceMatrixCount() + BatchResult::SkinInstanceCount()) - stats.shadowInstances;

    // Reserve space for static alpha batches converted to instances
    alphaInstanceWritePos = BatchResult::AllocateInstanceMatrices(alphaInstanceMatrices);

    // Reserve skin instance data for skinned alpha batches, which are rendered as single instances to retain back-to-front order
    uint32_t alphaSkinInstances = 0;
    for (size_t i = 0; i < batchResults.size(); ++i)
        alphaSkinInstances += batchResults[i].alphaSkinInstances;
    uint32_t alphaSkinInstanceWritePos = BatchResult::AllocateSkinInstances(alphaSkinInstances);

    stats.alphaInstances = (BatchResult::InstanceMatrixCount() + BatchResult::SkinInstanceCount()) - stats.shadowInstances - stats.opaqueInstances;

    // Reserve billboard vertices for opaque and alpha batches. They are written in sort order to allow merging adjacent billboard batches
    uint32_t opaqueBillboardVertices = 0;
    uint32_t alphaBillboardVertices = 0;
    for (size_t i = 0; i < batchResults.size(); ++i)
    {
        opaqueBillboardVertices += batchResults[i].opaqueBillboardVertices;
        alphaBillboardVertices += batchResults[i].alphaBillboardVertices;
    }
    uint32_t opaqueBillboardWritePos = BatchResult::AllocateBillboards(opaqueBillboardVertices);
    uint32_t alphaBillboardWritePos = BatchResult::AllocateBillboards(alphaBillboardVertices);

    // Resize CPU buffers, setup tasks for copying data into place
    ResizePerObjectData();

    // Convert the skinned alpha batches now. Their skin matrix start index is replaced with the instance data offset
    if (alphaSkinInstances)
    {
        for (size_t i = 0; i < batchResults.size(); ++i)
        {
            std::vector<Batch>& alphaBatches = batchResults[i].alphaBatches;
            for (auto it = alphaBatches.begin(); it != alphaBatches.end(); ++it)
            {
                if (it->programBits != SP_SKINNED_INSTANCED)
                    continue;

                skinInstanceData[alphaSkinInstanceWritePos] = Vector4((float)it->skinMatrixStart, 0.0f, 0.0f, 0.0f);
                it->instanceStart = alphaSkinInstanceWritePos++;
                it->instanceCount = 1;
            }
        }
    }

    size_t copyDrawableDataTaskIdx = 0;
    size_t sortBatchesTaskIdx = 0;

    for (size_t i = 0; i < shadowViews.size(); ++i)
    {
        BatchResult& batchResult = shadowViews[i]->batchResult;
        bool render = shadowViews[i]->render;

        // Copy transforms task is needed for non-rendering shadow views if there are skin matrix / skin instance copy sources, which are view-global
        if (render || batchResult.skinMatrixSources.size() || batchResult.skinInstanceSources.size())
            QueueCopyDrawableDataTask(copyDrawableDataTaskIdx, batchResult);
        // Sort task is only needed for shadow views that actually render
        // In shadow views all instances are in opaque groups, so there are no instances to convert / copy during sort
        if (render)
            QueueSortBatchesTask(sortBatchesTaskIdx, batchResult.opaqueBatches, M_MAX_UINT); 
    }

    for (size_t i = 0; i < batchResults.size(); ++i)
        QueueCopyDrawableDataTask(copyDrawableDataTaskIdx, batchResults[i]);

    // Join non-grouped main view opaque & alpha batches into the final batch queues
    for (size_t i = 0; i < batchResults.size(); ++i)
        finalOpaqueBatches.insert(finalOpaqueBatches.end(), batchResults[i].opaqueBatches.begin(), batchResults[i].opaqueBatches.end());
    
    for (size_t i = 0; i < batchResults.size(); ++i)
        finalAlphaBatches.insert(finalAlphaBatches.end(), batchResults[i].alphaBatches.begin(), batchResults[i].alphaBatches.end());

    QueueSortBatchesTask(sortBatchesTaskIdx, finalOpaqueBatches, M_MAX_UINT, false, opaqueBillboardVertices ? opaqueBillboardWritePos : M_MAX_UINT);
    QueueSortBatchesTask(sortBatchesTaskIdx, finalAlphaBatches, alphaInstanceWritePos, true, alphaBillboardVertices ? alphaBillboardWritePos : M_MAX_UINT);
}

void View::ResizePerObjectData()
{
    ZoneScoped;

    instanceMatrixData.resize(BatchResult::InstanceMatrixCount());
    // Extra room in the skin matrix buffer to ensure WebGL2 does not fail draw call validation for the last model due to unbound range
    skinMatrixData.resize(BatchResult::SkinMatrixDataSize() + MAX_BONES * sizeof(Matrix3x4));
    skinInstanceData.resize(BatchResult::SkinInstanceCount());
    billboardData.resize(BatchResult::BillboardCount());

    // Assume the CPU buffers will be copied into
    instanceMatrixDataDirty = instanceMatrixData.size() > 0;
    skinMatrixDataDirty = BatchResult::SkinMatrixDataSize() > 0;
    skinInstanceDataDirty = skinInstanceData.size() > 0;
    billboardDataDirty = billboardData.size() > 0;
}

bool View::QueueCullOctantsTask(Octant* octant, uint8_t planeMask)
{
    // Tasks are preallocated. If ran out, the caller should cull inline
    size_t taskIdx = cullTaskIdx.fetch_add(1);
    if (taskIdx >= cullOctantsTasks.size())
        return false;

    CullOctantsTask* task = cullOctantsTasks[taskIdx];
    task->view = this;
    task->octant = octant;
    task->planeMask = planeMask;
    Tasks::Queue(task);
    return true;
}

void View::QueueCopyDrawableDataTask(size_t& taskIdx, const BatchResult& result)
{
    if (result.groupMatrixSources.empty() && result.skinMatrixSources.empty() && result.skinInstanceSources.empty())
        return;

    CopyDrawableDataTask* task = GetFreeTask(copyDrawableDataTasks, taskIdx++);
    task->result = &result;

    // If not much data to copy, execute directly here
    if ((result.totalGroupMatrices + result.skinMatrixSources.size() + result.totalSkinInstances) < MIN_COPYDRAWABLEDATA_TASK_SIZE)
        task->Run(Tasks::ThreadIndex());
    else
    {
        Tasks::Queue(task);
        ++taskIdx;
    }
}

void View::QueueSortBatchesTask(size_t& taskIdx, std::vector<Batch>& batches, uint32_t instanceWritePos, bool byDistance, uint32_t billboardWritePos)
{
    if (batches.empty())
        return;

    SortBatchesTask* task = GetFreeTask(sortBatchesTasks, taskIdx++);
    task->batches = &batches;
    task->instanceWritePos = instanceWritePos;
    task->billboardWritePos = billboardWritePos;
    task->byDistance = byDistance;

    // If not many batches to sort, execute directly here
    if (task->batches->size() < MIN_SORTBATCHES_TASK_SIZE)
        task->Run(Tasks::ThreadIndex());
    else
    {
        Tasks::Queue(task);
        ++taskIdx;
    }
}

void View::UpdatePerViewUniforms(Camera* camera_, bool isMainView)
{
    if (!perViewUniformBuffer)
    {
        perViewUniformBuffer = new UniformBuffer();
        perViewUniformBuffer->Define(USAGE_DEFAULT, sizeof(PerViewUniforms));
    }

    PerViewUniforms perViewData;

    float nearClip = camera_->NearClip();
    float farClip = camera_->FarClip();
    perViewData.viewMatrix = camera_->ViewMatrix();
    perViewData.viewProjMatrix = camera_->ProjectionMatrix() * perViewData.viewMatrix;
    perViewData.cameraWorldMatrix = camera_->WorldTransform();
    perViewData.depthParameters = Vector4(nearClip, farClip, camera_->IsOrthographic() ? 0.5f : 0.0f, camera_->IsOrthographic() ? 0.5f : 1.0f / farClip);

    size_t dataSize = sizeof(PerViewUniforms);

    // Set global lighting settings if is the main view
    if (isMainView)
    {
        // Light cluster X & Y are calculated from gl_FragCoord, which is in framebuffer coordinates with Y pointing up,
        // while the viewport uses top-left convention and cluster Y 0 is at the top of the viewport
        const IntRect& viewport = Gfx::Viewport();
        float invWidth = 1.0f / (float)Max(viewport.Width(), 1);
        float invHeight = 1.0f / (float)Max(viewport.Height(), 1);
        float viewportTop = (float)(Gfx::FrameBufferHeight() - viewport.top);
        perViewData.clusterScreenParams = Vector4(
            NUM_CLUSTER_X * invWidth,
            -(float)NUM_CLUSTER_Y * invHeight,
            -(float)viewport.left * NUM_CLUSTER_X * invWidth,
            viewportTop * NUM_CLUSTER_Y * invHeight
        );

        LightEnvironment* environment = scene->GetLightEnvironment();
        perViewData.ambientColor = environment->AmbientColor();
        perViewData.fogColor = environment->FogColor();
        float fogStart = environment->FogStart();
        float fogEnd = environment->FogEnd();
        float fogRange = Max(fogEnd - fogStart, M_EPSILON);
        perViewData.fogParameters = Vector4(fogEnd / farClip, farClip / fogRange, 0.0f, 0.0f);
    }

    if (!dirLight || !isMainView)
    {
        perViewData.dirLightDirection = Vector4::ZERO;
        perViewData.dirLightColor = Color::BLACK;
        perViewData.dirLightShadowParameters = Vector4::ONE;
        dataSize -= 2 * sizeof(Matrix4); // Leave out shadow matrices
    }
    else
    {
        // Lighting is calculated in view space
        perViewData.dirLightDirection = Vector4(perViewData.viewMatrix * Vector4(-dirLight->WorldDirection(), 0.0f), 0.0f);
        perViewData.dirLightColor = dirLight->EffectiveColor();

        if (dirLight->ShadowViews().size())
        {
            // Cascades are selected in the shader by UV rects, so only the shadow max distance and fade need to be passed in terms of depth
            float maxDepth = dirLight->ShadowCascadeSplits().y / farClip;
            float fadeStartDepth = dirLight->ShadowFadeStart() * maxDepth;
            std::vector<ShadowView>& views = dirLight->ShadowViews();

            perViewData.dirLightShadowFade = Vector4(maxDepth, fadeStartDepth, 1.0f / (maxDepth - fadeStartDepth), 0.0f);
            perViewData.dirLightShadowParameters = dirLight->ShadowParameters();
            perViewData.dirLightShadowRects[0] = views[0].uvRect;
            perViewData.dirLightShadowRects[1] = views[1].uvRect;
            // Shadow matrices transform from view space
            perViewData.dirLightShadowMatrices[0] = views[0].shadowMatrix * perViewData.cameraWorldMatrix;
            perViewData.dirLightShadowMatrices[1] = views[1].shadowMatrix * perViewData.cameraWorldMatrix;
        }
        else
        {
            perViewData.dirLightShadowParameters = Vector4::ONE;
            dataSize -= 2 * sizeof(Matrix4); // Leave out shadow matrices
        }
    }

    perViewUniformBuffer->SetData(0, dataSize, &perViewData);
    // Bind here, as shadow map rendering happens before main view rendering and must not rely on a binding left over from the previous frame
    Gfx::SetUniformBuffer(UB_PERVIEWDATA, perViewUniformBuffer);
}

void View::UpdatePerObjectBuffers()
{
    ZoneScoped;

    if (instanceMatrixDataDirty)
    {
        if (!instanceVertexBuffer)
            instanceVertexBuffer = new VertexBuffer();

        size_t numMatrices = instanceMatrixData.size();

        if (instanceVertexBuffer->NumVertices() < numMatrices)
        {
            std::vector<VertexElement> instanceVertexElements {
                VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 3),
                VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 4),
                VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 5)
            };
            instanceVertexBuffer->Define(USAGE_DYNAMIC, numMatrices, instanceVertexElements, instanceMatrixData.data());
        }
        else if (numMatrices)
            instanceVertexBuffer->SetData(0, numMatrices, instanceMatrixData.data(), true);

        instanceMatrixDataDirty = false;
    }

    if (skinMatrixDataDirty)
    {
        if (BatchResult::InstancedSkinning())
        {
            // Texture buffer for instanced skinning: no padding needed at the end, as there is no fixed-size range binding
            if (!skinMatrixTextureBuffer)
                skinMatrixTextureBuffer = new TextureBuffer();

            skinMatrixTextureBuffer->SetData(skinMatrixData.data(), BatchResult::SkinMatrixDataSize());
        }
        else
        {
            if (!skinMatrixBuffer)
                skinMatrixBuffer = new UniformBuffer();

            if (skinMatrixBuffer->Size() < skinMatrixData.size())
                skinMatrixBuffer->Define(USAGE_DYNAMIC, skinMatrixData.size(), skinMatrixData.data());
            else if (skinMatrixData.size())
                skinMatrixBuffer->SetData(0, skinMatrixData.size(), skinMatrixData.data(), true);
        }

        skinMatrixDataDirty = false;
    }

    if (skinInstanceDataDirty)
    {
        if (!skinInstanceVertexBuffer)
            skinInstanceVertexBuffer = new VertexBuffer();

        size_t numInstances = skinInstanceData.size();

        if (skinInstanceVertexBuffer->NumVertices() < numInstances)
        {
            std::vector<VertexElement> skinInstanceVertexElements {
                VertexElement(ELEM_VECTOR4, SEM_TEXCOORD, 3)
            };
            skinInstanceVertexBuffer->Define(USAGE_DYNAMIC, numInstances, skinInstanceVertexElements, skinInstanceData.data());
        }
        else if (numInstances)
            skinInstanceVertexBuffer->SetData(0, numInstances, skinInstanceData.data(), true);

        skinInstanceDataDirty = false;
    }

    if (billboardDataDirty)
    {
        VertexBuffer* billboardVertexBuffer = BillboardSet::GetVertexBuffer();
        IndexBuffer* billboardIndexBuffer = BillboardSet::GetIndexBuffer();

        // Resize both vertex and index buffers to required data size
        size_t numVertices = billboardData.size();
        size_t numBillboards = numVertices / 4;
        size_t numIndices = numBillboards * 6;

        if (billboardVertexBuffer->NumVertices() < numVertices)
        {
            std::vector<VertexElement> elements {
                VertexElement(ELEM_VECTOR3, SEM_POSITION),
                VertexElement(ELEM_UBYTE4, SEM_COLOR),
                VertexElement(ELEM_VECTOR2, SEM_TEXCOORD, 0),
                VertexElement(ELEM_VECTOR2, SEM_TEXCOORD, 1),
            };
            billboardVertexBuffer->Define(USAGE_DYNAMIC, numVertices, elements, billboardData.data());
        }
        else if (numVertices)
            billboardVertexBuffer->SetData(0, numVertices, billboardData.data());

        if (billboardIndexBuffer->NumIndices() < numIndices)
        {
            static std::vector<uint8_t> indexData;
            static size_t lastBillboards = 0;

            if (numVertices < 0x10000)
            {
                indexData.resize(numIndices * sizeof(uint16_t));

                uint16_t* dest = (uint16_t*)(indexData.data());
                for (size_t i = lastBillboards; i < numBillboards; ++i)
                {
                    uint16_t base = (uint16_t)(i * 4);
                    uint16_t* bbDest = &dest[i * 6];
                    bbDest[0] = base; bbDest[1] = base + 1; bbDest[2] = base + 2;
                    bbDest[3] = base; bbDest[4] = base + 2; bbDest[5] = base + 3;
                }
            }
            else
            {
                indexData.resize(numIndices * sizeof(uint32_t));
                // Start filling over if the buffer was previously 16-bit
                if (billboardIndexBuffer->IndexSize() != sizeof(uint32_t))
                    lastBillboards = 0;

                uint32_t* dest = (uint32_t*)(indexData.data());
                for (size_t i = lastBillboards; i < numBillboards; ++i)
                {
                    uint32_t base = (uint32_t)(i * 4);
                    uint32_t* bbDest = &dest[i * 6];
                    bbDest[0] = base; bbDest[1] = base + 1; bbDest[2] = base + 2;
                    bbDest[3] = base; bbDest[4] = base + 2; bbDest[5] = base + 3;
                }
            }

            billboardIndexBuffer->Define(USAGE_DEFAULT, numIndices, numVertices < 0x10000 ? sizeof(uint16_t) : sizeof(uint32_t), indexData.data());
        }

        billboardDataDirty = false;
    }

    perObjectBuffersUploaded = true;
}

void View::UpdateLightBuffers()
{
    ZoneScoped;

    if (!lightDataBuffer)
    {
        lightDataBuffer = new UniformBuffer();
        lightDataBuffer->Define(USAGE_DYNAMIC, (MAX_LIGHTS + 1) * sizeof(LightData));
    }

    lightDataBuffer->SetData(0, (MAX_LIGHTS + 1) * sizeof(LightData), lightData, true);

    if (!clusterTexture)
    {
        clusterTexture = Texture::Allocate();
        clusterTexture->Define(TEX_3D, IntVector3(NUM_CLUSTER_X * MAX_LIGHTS_CLUSTER, NUM_CLUSTER_Y, NUM_CLUSTER_Z), FMT_R8U, 1);
        clusterTexture->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
    }

    ImageLevel clusterLevel(IntVector3(NUM_CLUSTER_X * MAX_LIGHTS_CLUSTER, NUM_CLUSTER_Y, NUM_CLUSTER_Z), FMT_R8U, clusterData);
    clusterTexture->SetData(0, IntBox(0, 0, 0, NUM_CLUSTER_X * MAX_LIGHTS_CLUSTER, NUM_CLUSTER_Y, NUM_CLUSTER_Z), clusterLevel);
}

void View::BindLightBuffers()
{
    Gfx::SetUniformBuffer(UB_LIGHTDATA, lightDataBuffer);
    clusterTexture->Bind(TU_LIGHTCLUSTERDATA);
    if (shadowMap)
    {
        shadowMap->textures[0]->Bind(TU_SHADOWCASCADE);
        shadowMap->textures[1]->Bind(TU_SHADOWATLAS);
        faceSelectionTexture1->Bind(TU_FACESELECTION1);
        faceSelectionTexture2->Bind(TU_FACESELECTION2);
    }
}

void View::RenderBatches(const std::vector<Batch>& batches, uint32_t& batchCount, uint32_t& triangleCount)
{
    ZoneScoped;

    Pass* lastPass = nullptr;
    Material* lastMaterial = nullptr;
    uint32_t lastSkinMatrixStart = M_MAX_UINT;

    bool skinMatrixTextureBufferBound = false;

    for (auto it = batches.begin(); it != batches.end(); ++it)
    {
        Pass* pass = it->pass;
        Geometry* geometry = it->geometry;
        bool skinnedInstanced = it->programBits == SP_SKINNED_INSTANCED;
        bool instanced = it->programBits == SP_INSTANCED || skinnedInstanced;

        ShaderProgram* program = pass->GetShaderProgram(it->programBits);
        if (!program || !program->Bind())
            continue;

        // The skin matrix texture buffer is shared by all skinned instanced batches of all views in the frame, so bind once
        if (skinnedInstanced && !skinMatrixTextureBufferBound)
        {
            if (skinMatrixTextureBuffer)
                skinMatrixTextureBuffer->Bind(TU_SKINMATRIXBUFFER);
            skinMatrixTextureBufferBound = true;
        }

        Material* material = pass->Parent();
        if (pass != lastPass)
        {
            if (material != lastMaterial)
            {
                material->Bind();
                lastMaterial = material;
            }

            pass->Bind();
            lastPass = pass;
        }

        bool billboard = it->programBits == SP_BILLBOARD;

        // World matrix needed only for static batches
        if (it->programBits == SP_STATIC)
            Gfx::SetUniform(program, U_WORLDMATRIX, *it->transform);
        // Skin matrix uniform buffer range binding needed only for non-instanced skinned batches
        else if (it->programBits == SP_SKINNED && it->skinMatrixStart != lastSkinMatrixStart)
        {
            if (it->skinMatrixSize)
                Gfx::SetUniformBuffer(UB_OBJECTDATA, skinMatrixBuffer, it->skinMatrixStart, MAX_BONES * sizeof(Matrix3x4));
            lastSkinMatrixStart = it->skinMatrixStart;
        }

        VertexBuffer* instanceVB = skinnedInstanced ? skinInstanceVertexBuffer.Get() : instanceVertexBuffer.Get();
        // Billboard batches may be merged, so their draw range comes from the batch
        uint32_t drawStart = billboard ? it->drawStart : geometry->drawStart;
        uint32_t drawCount = billboard ? it->drawCount : geometry->drawCount;

        VertexBuffer* vb = geometry->vertexBuffer;
        if (!vb)
            continue; // CPU-only geometry, cannot render

        vb->Bind(program->Attributes());

        IndexBuffer* ib = geometry->indexBuffer;
        if (ib)
        {
            ib->Bind();

            if (instanced)
            {
                Gfx::DrawIndexedInstanced(PT_TRIANGLE_LIST, drawStart, drawCount, instanceVB, it->instanceStart, it->instanceCount);
                triangleCount += (drawCount / 3) * it->instanceCount;
            }
            else
            {
                Gfx::DrawIndexed(PT_TRIANGLE_LIST, drawStart, drawCount);
                triangleCount += drawCount / 3;
            }
        }
        else
        {
            if (instanced)
            {
                Gfx::DrawInstanced(PT_TRIANGLE_LIST, drawStart, drawCount, instanceVB, it->instanceStart, it->instanceCount);
                triangleCount += (drawCount / 3) * it->instanceCount;
            }
            else
            {
                Gfx::Draw(PT_TRIANGLE_LIST, drawStart, drawCount);
                triangleCount += drawCount / 3;
            }
        }

        ++batchCount;
    }
}

void View::DefineFaceSelectionTextures()
{
    // Face selection textures do not depend on shadow map size. No-op if already defined
    if (faceSelectionTexture1 && faceSelectionTexture2)
        return;

    faceSelectionTexture1 = Texture::Allocate();
    faceSelectionTexture2 = Texture::Allocate();

    static const float faceSelectionData1[] =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    };

    static const float faceSelectionData2[] =
    {
        -0.5f, -0.5f, 0.5f, 0.5f,
        0.5f, -0.5f, 0.5f, 1.5f,
        -0.5f, -0.5f, 1.5f, 0.5f,
        -0.5f, 0.5f, 1.5f, 1.5f,
        0.5f, -0.5f, 2.5f, 0.5f,
        -0.5f, -0.5f, 2.5f, 1.5f
    };

    std::vector<ImageLevel> faces1;
    std::vector<ImageLevel> faces2;

    for (uint32_t i = 0; i < MAX_CUBE_FACES; ++i)
    {
        faces1.push_back(ImageLevel(IntVector2(1, 1), FMT_RGBA32F, &faceSelectionData1[4 * i]));
        faces2.push_back(ImageLevel(IntVector2(1, 1), FMT_RGBA32F, &faceSelectionData2[4 * i]));
    }

    faceSelectionTexture1->Define(TEX_CUBE, IntVector3(1, 1, MAX_CUBE_FACES), FMT_RGBA32F, 1, 1, &faces1[0]);
    faceSelectionTexture1->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);

    faceSelectionTexture2->Define(TEX_CUBE, IntVector3(1, 1, MAX_CUBE_FACES), FMT_RGBA32F, 1, 1, &faces2[0]);
    faceSelectionTexture2->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
}

void View::DefineClusterFrustums()
{
    Matrix4 cameraProj = camera->ProjectionMatrix(false);
    if (lastClusterFrustumProj != cameraProj)
        clusterFrustumsDirty = true;

    if (!clusterFrustumsDirty)
        return;

    ZoneScoped;

    Matrix4 cameraProjInverse = cameraProj.Inverse();
    float cameraNearClip = camera->NearClip();
    float cameraFarClip = camera->FarClip();
    size_t idx = 0;

    float xStep = 2.0f / NUM_CLUSTER_X;
    float yStep = 2.0f / NUM_CLUSTER_Y;
    float zStep = 1.0f / NUM_CLUSTER_Z;

    for (uint32_t z = 0; z < NUM_CLUSTER_Z; ++z)
    {
        Vector4 nearVec = cameraProj * Vector4(0.0f, 0.0f, z > 0 ? powf(z * zStep, 2.0f) * cameraFarClip : cameraNearClip, 1.0f);
        Vector4 farVec = cameraProj * Vector4(0.0f, 0.0f, powf((z + 1) * zStep, 2.0f) * cameraFarClip, 1.0f);
        float near = nearVec.z / nearVec.w;
        float far = farVec.z / farVec.w;

        for (uint32_t y = 0; y < NUM_CLUSTER_Y; ++y)
        {
            for (uint32_t x = 0; x < NUM_CLUSTER_X; ++x)
            {
                Frustum& clusterFrustum = clusterCullData[idx].frustum;
                clusterFrustum.vertices[0] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * y, near);
                clusterFrustum.vertices[1] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * (y + 1), near);
                clusterFrustum.vertices[2] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * (y + 1), near);
                clusterFrustum.vertices[3] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * y, near);
                clusterFrustum.vertices[4] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * y, far);
                clusterFrustum.vertices[5] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * (y + 1), far);
                clusterFrustum.vertices[6] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * (y + 1), far);
                clusterFrustum.vertices[7] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * y, far);
                clusterFrustum.UpdatePlanes();
                ++idx;
            }
        }
    }

    lastClusterFrustumProj = cameraProj;
    clusterFrustumsDirty = false;
}

void CullOctantsTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("CullOctantsTask");

    view->CullOctants(threadIndex, octant, planeMask);
}

void ProcessDrawablesTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("ProcessDrawablesTask");

    view->ProcessDrawables(threadIndex, batch);
}

void CopyDrawableDataTask::Run(uint32_t /*threadIndex*/)
{
    ZoneScopedN("CopyDrawableDataTask");

    for (auto it = result->groupMatrixSources.begin(); it != result->groupMatrixSources.end(); ++it)
    {
        uint32_t pos = it->destOffset;
        for (size_t i = 0; i < it->count; ++i)
            instanceMatrixData[pos++] = *it->matrices[i];
    }

    for (auto it = result->skinMatrixSources.begin(); it != result->skinMatrixSources.end(); ++it)
        memcpy(skinMatrixData.data() + it->destOffset, it->matrices, it->byteSize);

    for (auto it = result->skinInstanceSources.begin(); it != result->skinInstanceSources.end(); ++it)
    {
        Vector4* dest = &skinInstanceData[it->destOffset];
        for (size_t i = 0; i < it->count; ++i)
            dest[i] = Vector4((float)it->skinStarts[i], 0.0f, 0.0f, 0.0f);
    }
}

void SortBatchesTask::Run(uint32_t /*threadIndex*/)
{
    ZoneScopedN("SortBatchesTask");

    Batch::Sort(*batches, byDistance, instanceMatrixData.data(), instanceWritePos, billboardData.data(), billboardWritePos);
}

template <class T> void CullLightToGrid(uint32_t x, uint32_t y, uint32_t z, ClusterCullData* cullData, uint8_t* clusterData, Light* light, uint8_t lightId, const T& lightVolume, const Matrix3x4& cameraView)
{
    BoundingBox lightBounds;
    lightBounds.Define(lightVolume);
    if (lightBounds.min.z > cullData[z * NUM_CLUSTER_X * NUM_CLUSTER_Y].frustum.vertices[4].z || lightBounds.max.z < cullData[z * NUM_CLUSTER_X * NUM_CLUSTER_Y].frustum.vertices[0].z)
        return;

    for (uint32_t yc = y; yc < y + NUM_CLUSTER_Y / 2; ++yc)
    {
        for (uint32_t xc = x; xc < x + NUM_CLUSTER_X / 2; ++xc)
        {
            uint32_t idx = xc + yc * NUM_CLUSTER_X + z * NUM_CLUSTER_X * NUM_CLUSTER_Y;
            uint32_t clusterIdx = idx * MAX_LIGHTS_CLUSTER;

            if (cullData[idx].frustum.IsInsideFast(lightVolume))
            {
                Vector3 cameraViewPos = cameraView * light->WorldPosition();
                float distance = cullData[idx].frustum.Distance(cameraViewPos);

                if (cullData[idx].numLights < MAX_LIGHTS_CLUSTER)
                {
                    cullData[idx].distances[cullData[idx].numLights] = distance;
                    clusterData[clusterIdx + cullData[idx].numLights++] = lightId;
                }
                else
                {
                    // If maximum lights exceeded, overwrite a light that is further away
                    for (size_t j = 0; j < MAX_LIGHTS_CLUSTER; ++j)
                    {
                        if (cullData[idx].distances[j] > distance)
                        {
                            cullData[idx].distances[j] = distance;
                            clusterData[clusterIdx + j] = lightId;
                            break;
                        }
                    }
                }
            }
        }
    }
}

void CullLightsTask::Run(uint32_t /*threadIndex*/)
{
    ZoneScopedN("CullLightsTask");

    // Cull lights against each cluster frustum on the given Z-level
    const Matrix3x4& cameraView = view->camera->ViewMatrix();
    std::vector<Light*>& lights = view->lights;

    // Clear old light data first
    for (uint32_t yc = y; yc < y + NUM_CLUSTER_Y / 2; ++yc)
    {
        for (uint32_t xc = x; xc < x + NUM_CLUSTER_X / 2; ++xc)
        {
            ClusterCullData* cullData = &view->clusterCullData[xc + yc * NUM_CLUSTER_X + z * NUM_CLUSTER_X * NUM_CLUSTER_Y];
            cullData->numLights = 0;
        }
    }

    // Go through lights and add to each affected cluster. Do culling checks both ways to reduce false positives
    for (size_t i = 0; i < lights.size(); ++i)
    {
        Light* light = lights[i];
        
        if (light->GetLightType() == LIGHT_POINT)
            CullLightToGrid(x, y, z, view->clusterCullData, view->clusterData, light, (uint8_t)i + 1, Sphere(cameraView * light->WorldPosition(), light->Range()), cameraView);
        else
            CullLightToGrid(x, y, z, view->clusterCullData, view->clusterData, light, (uint8_t)i + 1, light->WorldFrustum().Transformed(cameraView), cameraView);
    }
}
