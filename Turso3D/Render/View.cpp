// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "Geometry.h"
#include "Light.h"
#include "LightEnvironment.h"
#include "Material.h"
#include "Model.h"
#include "OcclusionBuffer.h"
#include "Octree.h"
#include "PerObjectData.h"
#include "ShadowMap.h"
#include "View.h"
#include "../Base/Tasks.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/TextureBuffer.h"
#include "../Gfx/UniformBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../IO/StringUtils.h"
#include "../Scene/Logic.h"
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
    void Run(uint32_t threadIndex) override
    {
        ZoneScopedN("CullOctantsTask");
        view->CullOctants(threadIndex, octant, planeMask);
    }

    View* view;
    Octant* octant;
    uint8_t planeMask;
};

/// %Task for visibility testing drawables and collecting their draw calls if visible.
struct ProcessDrawablesTask : public Task
{
    void Run(uint32_t threadIndex) override
    {
        ZoneScopedN("ProcessDrawablesTask");
        view->ProcessDrawables(threadIndex, batch);
    }

    View* view;
    DrawableBatch batch;
};

/// %Task for copying per-object data after draw calls have been collected.
struct CopyDrawableDataTask : public Task
{
    void Run(uint32_t /*threadIndex*/) override
    {
        ZoneScopedN("CopyDrawableDataTask");
        PerObjectData::Copy(*result);
    }

    const BatchResult* result;
};

/// %Task for sorting a collection of batches by either distance (back to front) or state + coarse front to back.
struct SortBatchesTask : public Task
{
    void Run(uint32_t /*threadIndex*/) override
    {
        ZoneScopedN("SortBatchesTask");
        Batch::Sort(*batches, byDistance, instanceWritePos, billboardWritePos);
    }

    std::vector<Batch>* batches;
    uint32_t instanceWritePos;
    uint32_t billboardWritePos;
    bool byDistance;
};

static AutoPtr<UniformBuffer> perViewUniformBuffer;

static std::vector<AutoPtr<View> > temporaryViews;
static size_t usedTemporaryViews = 0;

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
    scene(nullptr),
    camera(nullptr),
    lodCamera(nullptr),
    shadowMap(nullptr),
    occlusionBuffer(nullptr),
    isLinked(false),
    occlusionActive(false),
    collectOccluded(false),

    lastReceiverBoundsValid(false),
    receiverBoundsValid(false),
    lastDirLightSplits(Vector2::ZERO),
    dirLight(nullptr)
{
    memset(&stats, 0, sizeof(ViewStats));
}

View::~View()
{
}

void View::ResetLastBounds()
{
    lastReceiverBoundsValid = false;
}

void View::Update(Scene* scene_, Camera* camera_, ShadowMap* shadowMap_, OcclusionBuffer* occlusionBuffer_, bool collectOccluded_, const IntRect& scissorRect_, const Frustum* customFrustum)
{
    ZoneScoped;

    // Updates need to be started on the main thread, but they will queue threaded work
    assert(IsMainThread());

    // One-time init after number of worker threads is known
    if (!batchResults.size())
        InitTasks();

    // If any View has already uploaded per-object data to GPU this frame or the previous, reset allocations to not append to them
    PerObjectData::BeginUpdate();

    scene = scene_;
    camera = camera_;
    if (!isLinked)
        lodCamera = camera_;
    shadowMap = shadowMap_ && shadowMap_->IsInitialized() ? shadowMap_ : nullptr;
    occlusionBuffer = occlusionBuffer_;
    collectOccluded = collectOccluded_;
    scissorRect = scissorRect_;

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
        it->lastReceiverBounds = lastReceiverBoundsValid ? lastReceiverBounds : nullptr;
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
    linkedViews.clear();
    memset(&stats, 0, sizeof(ViewStats));

    if (!scene || !camera)
        return;

    frustum = customFrustum ? *customFrustum : camera->WorldFrustum();
    viewMask = camera->ViewMask();

    // Linked views should not reset the shadowmap, but rather add to it.
    if (shadowMap && !isLinked)
        shadowMap->Reset();

    Octree* octree = scene->GetOctree();

    // If using occlusion, update octree as a background task
    if (occlusionBuffer)
    {
        octree->Update(true);
        // Rasterize occluders before culling, as both octants and drawables are tested against the occlusion buffer
        PrepareOcclusion();
        Tasks::Complete();
    }
    else
        octree->Update(false);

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

    // Update the light cluster frustums while culling, if the camera projection changed
    lightClusters.DefineFrustums(camera);
    Tasks::Complete();

    // Finalize light data including shadow views, sort batches and copy per-object data into place
    FinalizeLights();
    FinalizeBatches();
    Tasks::Complete();

    stats.lights = (uint32_t)lights.size() + (dirLight ? 1 : 0);

    // Process logic components that have subscribed to view update completion. Skip for linked views to prevent possible infinite recursion
    if (!isLinked)
    {
        for (auto it = scene->logicPostViewUpdates.begin(); it != scene->logicPostViewUpdates.end(); ++it)
            (*it)->PostViewUpdate(this);
    }
}

void View::RenderShadowMaps(float depthBiasMul, float slopeScaleBiasMul)
{
    ZoneScoped;

    if (!shadowMap)
        return;

    assert(IsMainThread());

    PerObjectData::Upload();

    for (auto it = shadowMap->shadowViews.begin(); it != shadowMap->shadowViews.end(); ++it)
    {
        ShadowView* view = *it;
        if (!view->render)
            continue;
        ++stats.renderedShadowViews;

        // Record drawable count & render framenumber for caching
        view->lastNumDrawables = (uint32_t)view->drawables.size();
        view->lastRenderFrame = Gfx::CurrentFrame();

        Light* light = view->light;
        Gfx::SetFrameBuffer(&shadowMap->fbos[light->ShadowTextureIndex()]);
        Gfx::Clear(false, true, view->viewport);
        Gfx::SetViewport(view->viewport);
        Gfx::SetDepthBias(depthBiasMul * light->DepthBias(), slopeScaleBiasMul * light->SlopeScaleBias());

        UpdatePerViewUniforms(&view->shadowCamera, false);
        RenderBatches(view->batchResult.opaqueBatches, stats.shadowBatches, stats.shadowTriangles);
    }

    Gfx::SetDepthBias();
}

void View::RenderLinkedViews()
{
    ZoneScoped;

    for (auto it = linkedViews.begin(); it != linkedViews.end(); ++it)
    {
        View* view = it->first;
        FrameBuffer* destFbo = it->second;

        destFbo->Bind();
        Gfx::SetViewport(IntRect(0, 0, destFbo->Width(), destFbo->Height()));
        view->Render();
    }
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

    bool useScissor = scissorRect != IntRect::ZERO;
    Gfx::Clear(true, true, useScissor ? scissorRect : Gfx::Viewport(), scene ? scene->GetLightEnvironment()->FogColor() : DEFAULT_FOG_COLOR);
    
    PerObjectData::Upload();
    lightClusters.Upload();
    UpdatePerViewUniforms(camera, true);
    BindLightBuffers();

    if (useScissor)
    {
        Gfx::SetScissor(scissorRect);
        RenderBatches(finalOpaqueBatches, stats.opaqueBatches, stats.opaqueTriangles);
        Gfx::SetScissor(IntRect::ZERO);
    }
    else
        RenderBatches(finalOpaqueBatches, stats.opaqueBatches, stats.opaqueTriangles);
}

void View::RenderAlpha()
{
    ZoneScoped;

    assert(IsMainThread());

    bool useScissor = scissorRect != IntRect::ZERO;
    
    UpdatePerViewUniforms(camera, true);
    BindLightBuffers();

    if (useScissor)
    {
        Gfx::SetScissor(scissorRect);
        RenderBatches(finalAlphaBatches, stats.alphaBatches, stats.alphaTriangles);
        Gfx::SetScissor(IntRect::ZERO);
    }
    else
        RenderBatches(finalAlphaBatches, stats.alphaBatches, stats.alphaTriangles);
}

std::vector<const BoundingBox*> View::OccludedBounds() const
{
    std::vector<const BoundingBox*> ret;

    for (auto it = occludedBounds.begin(); it != occludedBounds.end(); ++it)
        ret.insert(ret.end(), it->begin(), it->end());

    return ret;
}

std::string View::CombinedStatsString() const
{
    std::string ret = stats.ToString();

    for (auto it = linkedViews.begin(); it != linkedViews.end(); ++it)
    {
        ret += "\n";
        ret += it->first->stats.ToString();
    }
    
    return ret;
}

View* View::AddLinkedView(Camera* viewCamera, FrameBuffer* dest, bool useOcclusion, const IntRect& scissorRect_, const Frustum* customFrustum)
{
    View* view = GetTemporaryView();
 
    // Use the this view's camera so that drawables agree on LOD during linked view preparation
    view->lodCamera = camera;
    view->isLinked = true;
    linkedViews.push_back({view, dest});
    view->Update(scene, viewCamera, shadowMap, useOcclusion ? occlusionBuffer : nullptr, false, scissorRect_, customFrustum);

    return view;
}

View* View::GetTemporaryView()
{
    if (usedTemporaryViews >= temporaryViews.size())
        temporaryViews.push_back(new View());
    
    View* view = temporaryViews[usedTemporaryViews++].Get();
    view->isLinked = false;

    return view;
}

void View::ResetTemporaryViews()
{
    usedTemporaryViews = 0;
}

void View::FreeTemporaryViews()
{
    temporaryViews.clear();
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

            drawable->PrepareRender(threadIndex, result, lodCamera);
        }
    }
}

void View::FinalizeLights()
{
    ZoneScoped;

    // Lights that are not used for lighting, but whose shadow views have been set up already
    std::vector<Light*> unusedLights;

    for (size_t i = 0; i < batchResults.size(); ++i)
    {
        std::vector<Light*>& resultLights = batchResults[i].lights;

        for (auto it = resultLights.begin(); it != resultLights.end(); ++it)
        {
            Light* light = *it;

            if (light->GetLightType() == LIGHT_DIRECTIONAL)
            {
                // Use only the brightest directional light
                if (!dirLight || light->GetColor().Average() > dirLight->GetColor().Average())
                {
                    if (dirLight)
                        unusedLights.push_back(dirLight);
                    dirLight = light;
                }
                else
                    unusedLights.push_back(light);
            }
            else
                lights.push_back(light);
        }
    }

    // Remember the cascade splits for calculating next frame's cascade clip bounds
    lastDirLightSplits = dirLight ? dirLight->ShadowCascadeSplits() : Vector2::ZERO;

    // Sort localized lights by increasing distance and clamp to maximum supported
    std::sort(lights.begin(), lights.end(), [](Light* lhs, Light* rhs) { return lhs->Distance() < rhs->Distance(); });
    if (lights.size() > MAX_LIGHTS)
    {
        unusedLights.insert(unusedLights.end(), lights.begin() + MAX_LIGHTS, lights.end());
        lights.resize(MAX_LIGHTS);
    }

    lightClusters.QueueCulling(lights, camera);

    // Allocate shadow maps while the light culling tasks run, and store shadow views for per-object data copying and rendering.
    // Shadow views must be processed regardless of whether they will be rendered this frame, to ensure no per-object data copies (skin matrices) are missed
    if (dirLight)
        AddShadowViews(dirLight, true);
    for (auto it = lights.begin(); it != lights.end(); ++it)
        AddShadowViews(*it, true);
    for (auto it = unusedLights.begin(); it != unusedLights.end(); ++it)
        AddShadowViews(*it, false);

    lightClusters.FillLightData(lights, camera);
}

void View::AddShadowViews(Light* light, bool used)
{
    // Check if already finalized & added by the main view
    if (light->ShadowViewsFinalized())
        return;

    if (used)
    {
        // Get visible shadow view stats before finalization, which may drop them due to e.g. shadowcasters being static
        stats.visibleShadowViews += light->NumActiveShadowViews();
        light->FinalizeShadowViews();
    }
    else
        light->DisableShadowViews();

    std::vector<ShadowView>& views = light->ShadowViews();
    for (auto it = views.begin(); it != views.end(); ++it)
        shadowViews.push_back(&*it);
}

void View::FinalizeBatches()
{
    ZoneScoped;

    // Combine receiver bounds and the alpha and billboard data sizes from all per-thread results
    uint32_t alphaStaticBatches = 0;
    uint32_t alphaSkinInstances = 0;
    uint32_t opaqueBillboardVertices = 0;
    uint32_t alphaBillboardVertices = 0;

    lastReceiverBounds[0].Undefine();
    lastReceiverBounds[1].Undefine();
    lastReceiverBoundsValid = receiverBoundsValid;

    for (auto it = batchResults.begin(); it != batchResults.end(); ++it)
    {
        alphaStaticBatches += it->alphaInstanceDataSize;
        alphaSkinInstances += it->alphaSkinInstances;
        opaqueBillboardVertices += it->opaqueBillboardVertices;
        alphaBillboardVertices += it->alphaBillboardVertices;
        lastReceiverBounds[0].Merge(it->receiverBounds[0]);
        lastReceiverBounds[1].Merge(it->receiverBounds[1]);
    }

    // Another View may have allocated instances before this one in the same frame
    uint32_t instanceCount = PerObjectData::InstanceMatrixCount() + PerObjectData::SkinInstanceCount();

    // Convert shadow map batch groups to instanced batches. Only needed for views that actually render
    for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
    {
        if ((*it)->render)
            (*it)->batchResult.CreateGroupBatches();
    }

    uint32_t newInstanceCount = PerObjectData::InstanceMatrixCount() + PerObjectData::SkinInstanceCount();
    stats.shadowInstances = newInstanceCount - instanceCount;
    instanceCount = newInstanceCount;

    // Convert main view batch groups to instanced batches
    MainBatchResult::CreateCombinedGroupBatches(finalOpaqueBatches, batchResults);

    newInstanceCount = PerObjectData::InstanceMatrixCount() + PerObjectData::SkinInstanceCount();
    stats.opaqueInstances = newInstanceCount - instanceCount;

    // Reserve space for static alpha batches converted to instances, and skin instances for skinned alpha batches, which are rendered as single instances to retain back-to-front order
    uint32_t alphaInstanceWritePos = PerObjectData::AllocateInstanceMatrices(alphaStaticBatches);
    uint32_t alphaSkinInstanceWritePos = PerObjectData::AllocateSkinInstances(alphaSkinInstances);
    stats.alphaInstances = alphaStaticBatches + alphaSkinInstances;

    // Reserve billboard vertices for opaque and alpha batches. They are written in sort order to allow merging adjacent billboard batches
    uint32_t opaqueBillboardWritePos = PerObjectData::AllocateBillboards(opaqueBillboardVertices);
    uint32_t alphaBillboardWritePos = PerObjectData::AllocateBillboards(alphaBillboardVertices);

    // Resize CPU data before copying into it
    PerObjectData::Resize();

    size_t copyDrawableDataTaskIdx = 0;
    size_t sortBatchesTaskIdx = 0;

    for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
    {
        // Copying is needed for non-rendering shadow views if there are skin matrix copy sources, which are view-global.
        // Sorting is only needed for shadow views that actually render. In shadow views all instances are in opaque groups, so there are no instances to convert / copy during sort
        QueueCopyDrawableDataTask(copyDrawableDataTaskIdx, (*it)->batchResult);
        if ((*it)->render)
            QueueSortBatchesTask(sortBatchesTaskIdx, (*it)->batchResult.opaqueBatches, false);
    }

    for (auto it = batchResults.begin(); it != batchResults.end(); ++it)
        QueueCopyDrawableDataTask(copyDrawableDataTaskIdx, *it);

    // Join non-grouped main view opaque & alpha batches into the final batch queues while the copy tasks run.
    // Convert the skinned alpha batches into single instances: replace the skin matrix start index with the skin instance data offset
    for (auto it = batchResults.begin(); it != batchResults.end(); ++it)
    {
        finalOpaqueBatches.insert(finalOpaqueBatches.end(), it->opaqueBatches.begin(), it->opaqueBatches.end());

        size_t alphaStart = finalAlphaBatches.size();
        finalAlphaBatches.insert(finalAlphaBatches.end(), it->alphaBatches.begin(), it->alphaBatches.end());
        if (!it->alphaSkinInstances)
            continue;

        for (auto bIt = finalAlphaBatches.begin() + alphaStart; bIt != finalAlphaBatches.end(); ++bIt)
        {
            if (bIt->programBits != SP_SKINNED_INSTANCED)
                continue;

            PerObjectData::SetSkinInstance(alphaSkinInstanceWritePos, bIt->skinMatrixStart);
            bIt->instanceStart = alphaSkinInstanceWritePos++;
            bIt->instanceCount = 1;
        }
    }

    QueueSortBatchesTask(sortBatchesTaskIdx, finalOpaqueBatches, false, M_MAX_UINT, opaqueBillboardWritePos);
    QueueSortBatchesTask(sortBatchesTaskIdx, finalAlphaBatches, true, alphaInstanceWritePos, alphaBillboardWritePos);

    // Insert the view's collected shadow views into ShadowMap for the final rendering
    if (shadowMap)
        shadowMap->shadowViews.insert(shadowMap->shadowViews.end(), shadowViews.begin(), shadowViews.end());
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

    // If not much data to copy, execute directly here
    if ((result.totalGroupMatrices + result.skinMatrixSources.size() + result.totalSkinInstances) < MIN_COPYDRAWABLEDATA_TASK_SIZE)
    {
        PerObjectData::Copy(result);
        return;
    }

    CopyDrawableDataTask* task = GetFreeTask(copyDrawableDataTasks, taskIdx++);
    task->result = &result;
    Tasks::Queue(task);
}

void View::QueueSortBatchesTask(size_t& taskIdx, std::vector<Batch>& batches, bool byDistance, uint32_t instanceWritePos, uint32_t billboardWritePos)
{
    if (batches.empty())
        return;

    // If not many batches to sort, execute directly here
    if (batches.size() < MIN_SORTBATCHES_TASK_SIZE)
    {
        Batch::Sort(batches, byDistance, instanceWritePos, billboardWritePos);
        return;
    }

    SortBatchesTask* task = GetFreeTask(sortBatchesTasks, taskIdx++);
    task->batches = &batches;
    task->instanceWritePos = instanceWritePos;
    task->billboardWritePos = billboardWritePos;
    task->byDistance = byDistance;
    Tasks::Queue(task);
}

void View::UpdatePerViewUniforms(Camera* camera_, bool isMainView)
{
    // If no camera, there also will be no batches to render and no uniforms are needed, so early-out
    if (!camera_)
        return;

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

        if (dirLight->ShadowViews().size() && !isLinked)
        {
            // Cascades are selected in the shader by UV rects, so only the shadow max distance and fade need to be passed in terms of depth
            // Linked views disable directional light shadows for now due to need to re-render from a different viewpoint instead of reusing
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

void View::BindLightBuffers()
{
    lightClusters.Bind();
    if (shadowMap)
        shadowMap->BindTextures();
}

void View::RenderBatches(const std::vector<Batch>& batches, uint32_t& batchCount, uint32_t& triangleCount)
{
    ZoneScoped;

    Pass* lastPass = nullptr;
    Material* lastMaterial = nullptr;
    uint32_t lastSkinMatrixStart = M_MAX_UINT;
    bool skinMatrixTextureBufferBound = false;

    VertexBuffer* instanceVertexBuffer = PerObjectData::InstanceVertexBuffer();
    VertexBuffer* skinInstanceVertexBuffer = PerObjectData::SkinInstanceVertexBuffer();
    UniformBuffer* skinMatrixBuffer = PerObjectData::SkinMatrixBuffer();

    for (auto it = batches.begin(); it != batches.end(); ++it)
    {
        Pass* pass = it->pass;
        Geometry* geometry = it->geometry;

        VertexBuffer* vb = geometry->vertexBuffer;
        if (!vb)
            continue; // CPU-only geometry, cannot render

        ShaderProgram* program = pass->GetShaderProgram(it->programBits);
        if (!program || !program->Bind())
            continue;

        Material* material = pass->Parent();
        if (pass != lastPass)
        {
            if (material != lastMaterial)
            {
                material->Bind();
                lastMaterial = material;
            }

            pass->Bind(camera->FlipCullMode());
            lastPass = pass;
        }

        VertexBuffer* instanceVB = nullptr;
        bool instanced = false;
        // Billboard batches may be merged, so their draw range comes from the batch
        uint32_t drawStart = geometry->drawStart;
        uint32_t drawCount = geometry->drawCount;

        switch (it->programBits)
        {
        case SP_STATIC:
            // World matrix needed only for static batches
            Gfx::SetUniform(program, U_WORLDMATRIX, *it->transform);
            break;

        case SP_SKINNED:
            // Skin matrix uniform buffer range binding needed only for non-instanced skinned batches
            if (it->skinMatrixStart != lastSkinMatrixStart)
            {
                if (it->skinMatrixSize)
                    Gfx::SetUniformBuffer(UB_OBJECTDATA, skinMatrixBuffer, it->skinMatrixStart, MAX_BONES * sizeof(Matrix3x4));
                lastSkinMatrixStart = it->skinMatrixStart;
            }
            break;

        case SP_INSTANCED:
            instanceVB = instanceVertexBuffer;
            instanced = true;
            break;

        case SP_SKINNED_INSTANCED:
            // The skin matrix texture buffer is shared by all skinned instanced batches of all views in the frame, so bind once
            if (!skinMatrixTextureBufferBound)
            {
                TextureBuffer* skinMatrixTextureBuffer = PerObjectData::SkinMatrixTextureBuffer();
                if (skinMatrixTextureBuffer)
                    skinMatrixTextureBuffer->Bind(TU_SKINMATRIXBUFFER);
                skinMatrixTextureBufferBound = true;
            }
            instanceVB = skinInstanceVertexBuffer;
            instanced = true;
            break;

        case SP_BILLBOARD:
            drawStart = it->drawStart;
            drawCount = it->drawCount;
            break;
        }

        vb->Bind(program->Attributes());

        IndexBuffer* ib = geometry->indexBuffer;
        if (ib)
        {
            ib->Bind();
            if (instanced)
                Gfx::DrawIndexedInstanced(PT_TRIANGLE_LIST, drawStart, drawCount, instanceVB, it->instanceStart, it->instanceCount);
            else
                Gfx::DrawIndexed(PT_TRIANGLE_LIST, drawStart, drawCount);
        }
        else
        {
            if (instanced)
                Gfx::DrawInstanced(PT_TRIANGLE_LIST, drawStart, drawCount, instanceVB, it->instanceStart, it->instanceCount);
            else
                Gfx::Draw(PT_TRIANGLE_LIST, drawStart, drawCount);
        }

        triangleCount += (drawCount / 3) * (instanced ? it->instanceCount : 1);
        ++batchCount;
    }
}
