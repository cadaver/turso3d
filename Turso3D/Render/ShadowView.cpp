// For conditions of distribution and use, see copyright notice in License.txt

#include "Light.h"
#include "Octree.h"
#include "ShadowView.h"
#include "../Base/Tasks.h"
#include "../Gfx/Texture.h"
#include "../Math/Polyhedron.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>

// Margin in texels from the directional light cascade edges where the cascade is not sampled, to keep the shadow filter footprint inside the cascade.
static const float DIR_SHADOW_UV_MARGIN = 2.0f;
// Padding in texels added around the area a directional light cascade must cover. Accounts for the UV margin and texel snapping.
static const float DIR_SHADOW_PADDING = DIR_SHADOW_UV_MARGIN + 1.0f;
// Margin in world units, plus a ratio of the bounds size, by which visible geometry bounds are inflated before clipping a cascade's frustum with them.
// Prevents flat geometry (zero thickness bounds) from producing a degenerate or empty clipped volume due to floating point precision.
static const float DIR_SHADOW_RECEIVER_MARGIN = 0.01f;
static const float DIR_SHADOW_RECEIVER_MARGIN_RATIO = 0.001f;
// Minimum number of shadowcasters per task when processing the far directional light cascade in several tasks.
static const size_t MIN_SHADOWCASTERS_TASK_SIZE = 16;

void CollectShadowCastersTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("CollectShadowCastersTask");
    view->CollectShadowCasters(threadIndex);
}

void ProcessShadowCastersTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("ProcessShadowCastersTask");

    for (Drawable** ptr = start; ptr != end; ++ptr)
        (*ptr)->PrepareShadowRender(threadIndex, batchResult, view->mainCamera, &view->shadowCamera);

    pending->fetch_sub(1);
}

/// Return bitmask of the point light cube faces that a bounding box intersects. Position is relative to the light
static uint32_t PointLightFaceMask(const Vector3& p, const Vector3& halfExt)
{
    // Distances to the 6 diagonal planes (unnormalized) and the box's projected radius on each.
    float dXY0 = p.x - p.y, dXY1 = p.x + p.y, rXY = halfExt.x + halfExt.y;
    float dXZ0 = p.x - p.z, dXZ1 = p.x + p.z, rXZ = halfExt.x + halfExt.z;
    float dYZ0 = p.y - p.z, dYZ1 = p.y + p.z, rYZ = halfExt.y + halfExt.z;

    // "pos" = some part of the box is on the positive side of the plane, "neg" = some part is on the negative side.
    bool pXY0 = dXY0 > -rXY, nXY0 = dXY0 < rXY, pXY1 = dXY1 > -rXY, nXY1 = dXY1 < rXY;
    bool pXZ0 = dXZ0 > -rXZ, nXZ0 = dXZ0 < rXZ, pXZ1 = dXZ1 > -rXZ, nXZ1 = dXZ1 < rXZ;
    bool pYZ0 = dYZ0 > -rYZ, nYZ0 = dYZ0 < rYZ, pYZ1 = dYZ1 > -rYZ, nYZ1 = dYZ1 < rYZ;

    // Axis planes through the light. These are optional but cheap, and they cull
    // large boxes behind the light that straddle the diagonal planes.
    bool pX = p.x > -halfExt.x, nX = p.x < halfExt.x;
    bool pY = p.y > -halfExt.y, nY = p.y < halfExt.y;
    bool pZ = p.z > -halfExt.z, nZ = p.z < halfExt.z;

    uint32_t mask = 0;
    if (pX && pXY0 && pXY1 && pXZ0 && pXZ1) mask |= 1;  // Positive X
    if (nX && nXY0 && nXY1 && nXZ0 && nXZ1) mask |= 2;  // Negative X
    if (pY && nXY0 && pXY1 && pYZ0 && pYZ1) mask |= 4;  // Positive Y
    if (nY && pXY0 && nXY1 && nYZ0 && nYZ1) mask |= 8;  // Negative Y
    if (pZ && nXZ0 && pXZ1 && nYZ0 && pYZ1) mask |= 16; // Positive Z
    if (nZ && pXZ0 && nXZ1 && pYZ0 && nYZ1) mask |= 32; // Negative Z
    return mask;
}

/// Return the larger dimension of a light view space box's projection on a perspective shadow camera's image plane, in tangent units (before division by tan(fov/2)), or infinity if the box is not fully in front of the near plane.
static float PerspectiveProjectedSize(float zMin, float zMax, float xMin, float xMax, float yMin, float yMax, float nearClip)
{
    if (zMin <= nearClip)
        return M_MAX_FLOAT;

    // The extremes of x/z over a box are found in its corners
    float invZMin = 1.0f / zMin;
    float invZMax = 1.0f / zMax;
    float width = (xMax >= 0.0f ? xMax * invZMin : xMax * invZMax) - (xMin >= 0.0f ? xMin * invZMax : xMin * invZMin);
    float height = (yMax >= 0.0f ? yMax * invZMin : yMax * invZMax) - (yMin >= 0.0f ? yMin * invZMax : yMin * invZMin);
    return Max(width, height);
}

/// Remove point light cube faces from the mask where a bounding box is too small. Position is relative to the light.
static uint32_t PointLightCullSmallFaces(uint32_t mask, const Vector3& p, const Vector3& halfExt, float minSize, float nearClip)
{
    Vector3 lo = p - halfExt;
    Vector3 hi = p + halfExt;

    if ((mask & 1) && PerspectiveProjectedSize(lo.x, hi.x, lo.y, hi.y, lo.z, hi.z, nearClip) <= minSize)
        mask &= ~1;
    if ((mask & 2) && PerspectiveProjectedSize(-hi.x, -lo.x, lo.y, hi.y, lo.z, hi.z, nearClip) <= minSize)
        mask &= ~2;
    if ((mask & 4) && PerspectiveProjectedSize(lo.y, hi.y, lo.x, hi.x, lo.z, hi.z, nearClip) <= minSize)
        mask &= ~4;
    if ((mask & 8) && PerspectiveProjectedSize(-hi.y, -lo.y, lo.x, hi.x, lo.z, hi.z, nearClip) <= minSize)
        mask &= ~8;
    if ((mask & 16) && PerspectiveProjectedSize(lo.z, hi.z, lo.x, hi.x, lo.y, hi.y, nearClip) <= minSize)
        mask &= ~16;
    if ((mask & 32) && PerspectiveProjectedSize(-hi.z, -lo.z, lo.x, hi.x, lo.y, hi.y, nearClip) <= minSize)
        mask &= ~32;

    return mask;
}

enum ShadowCullMode
{
    SHADOWCULL_ORTHO = 0,
    SHADOWCULL_PERSPECTIVE,
    SHADOWCULL_CUBE
};

/// Size test for culling small shadowcasters and octants. Returns true if the box is large enough to render.
struct ShadowCasterSizeTest
{
    bool operator () (const BoundingBox& box) const
    {
        Vector3 center = box.Center();
        Vector3 halfExt = box.HalfSize();

        if (mode == SHADOWCULL_CUBE)
        {
            Vector3 p = center - lightPosition;
            return PointLightCullSmallFaces(PointLightFaceMask(p, halfExt), p, halfExt, minSize, nearClip) != 0;
        }

        // Light view space half extents of the box
        const Matrix3x4& m = lightView;
        float hx = Abs(m.m00) * halfExt.x + Abs(m.m01) * halfExt.y + Abs(m.m02) * halfExt.z;
        float hy = Abs(m.m10) * halfExt.x + Abs(m.m11) * halfExt.y + Abs(m.m12) * halfExt.z;

        if (mode == SHADOWCULL_ORTHO)
            return 2.0f * Max(hx, hy) > minSize;

        float hz = Abs(m.m20) * halfExt.x + Abs(m.m21) * halfExt.y + Abs(m.m22) * halfExt.z;
        Vector3 c = m * center;
        return PerspectiveProjectedSize(c.z - hz, c.z + hz, c.x - hx, c.x + hx, c.y - hy, c.y + hy, nearClip) > minSize;
    }

    ShadowCullMode mode;
    Matrix3x4 lightView;
    Vector3 lightPosition;
    // Minimum size in view space units (ortho) or in tangent space units (perspective)
    float minSize;
    float nearClip;
};

/// Set up shadowcaster size test for a shadow view. Use the light's configured shadow map size, as final allocation is not known yet. Return false if culling is disabled
static bool SetupShadowCasterSizeTest(ShadowCasterSizeTest& test, Light* light, const Camera& shadowCamera)
{
    float cullSize = light->ShadowCullSize();
    if (cullSize <= 0.0f)
        return false;

    float size = (float)light->ShadowMapSize();

    switch (light->GetLightType())
    {
    case LIGHT_DIRECTIONAL:
        test.mode = SHADOWCULL_ORTHO;
        test.lightView = shadowCamera.ViewMatrix();
        test.minSize = cullSize * shadowCamera.OrthoSize() / (size * shadowCamera.Zoom());
        test.nearClip = 0.0f;
        break;

    case LIGHT_POINT:
        test.mode = SHADOWCULL_CUBE;
        test.lightPosition = light->WorldPosition();
        // Faces use 90 degree FOV and are zoomed out slightly later to counteract cube edge issues
        test.minSize = cullSize * 2.0f / Max(size - 4.0f, 1.0f);
        test.nearClip = shadowCamera.NearClip();
        break;

    case LIGHT_SPOT:
        test.mode = SHADOWCULL_PERSPECTIVE;
        test.lightView = shadowCamera.ViewMatrix();
        test.minSize = cullSize * 2.0f * tanf(shadowCamera.Fov() * M_DEGTORAD * 0.5f) / (size * shadowCamera.Zoom());
        test.nearClip = shadowCamera.NearClip();
        break;
    }

    return true;
}

/// Return directional light shadow view size along one axis from the size of the area to cover, including padding for texel snapping and filtering, and quantization.
static float DirShadowViewSize(const Light* light, float size, float texels)
{
    // Pad so that the original area stays inside the sampling margin after texel snapping
    size *= texels / Max(texels - 2.0f * DIR_SHADOW_PADDING, 1.0f);
    float sqrtQuantize = sqrtf(light->ShadowQuantize());
    float sqrtSize = ceilf(sqrtf(size) / sqrtQuantize) * sqrtQuantize;
    return Max(sqrtSize * sqrtSize, light->ShadowMinView());
}

ShadowView::ShadowView() :
    light(nullptr),
    mainCamera(nullptr),
    lastNumDrawables(0),
    lastRenderFrame(0),
    render(false)
{
}

ShadowView::~ShadowView()
{
}

void ShadowView::Reset(Light* light_, Camera* mainCamera_)
{
    light = light_;
    mainCamera = mainCamera_;
    drawables.clear();
    batchResult.Clear();
    render = true;
}

bool ShadowView::SetupDirectional(uint32_t cascade, const BoundingBox* receiverBounds, float texels)
{
    Vector2 cascadeSplits = light->ShadowCascadeSplits();
    float splitMinZ = Max(mainCamera->NearClip(), cascade == 0 ? 0.0f : cascadeSplits.x);
    float splitMaxZ = Min(mainCamera->FarClip(), cascade == 0 ? cascadeSplits.x : cascadeSplits.y);
    float extrusionDistance = mainCamera->FarClip();

    // Calculate initial position & rotation
    Quaternion shadowCameraRot = light->GetNode()->WorldRotation();
    shadowCamera.SetWorldTransform(mainCamera->WorldPosition() - extrusionDistance * light->WorldDirection(), shadowCameraRot);

    // Calculate the portion of the main camera's frustum covered by the cascade
    Frustum splitFrustum = mainCamera->WorldSplitFrustum(splitMinZ, splitMaxZ);
    BoundingBox shadowBox;

    // Focus on the visible geometry within this cascade if possible
    if (receiverBounds)
    {
        // If there was no visible geometry in the cascade, skip rendering the view
        if (!receiverBounds->IsDefined())
            return false;

        float margin = DIR_SHADOW_RECEIVER_MARGIN + DIR_SHADOW_RECEIVER_MARGIN_RATIO * receiverBounds->Size().Length();
        Vector3 marginVec(margin, margin, margin);

        Polyhedron frustumVolume(splitFrustum);
        frustumVolume.Clip(BoundingBox(receiverBounds->min - marginVec, receiverBounds->max + marginVec));

        // If volume became empty, skip rendering the view
        if (frustumVolume.Empty())
            return false;

        // Fit the clipped volume inside a bounding box
        frustumVolume.Transform(shadowCamera.ViewMatrix());
        shadowBox.Define(frustumVolume);
    }
    else
        shadowBox.Define(splitFrustum.Transformed(shadowCamera.ViewMatrix()));

    // If shadow camera is far away from the frustum, can bring it closer for better depth precision
    /// \todo The minimum distance is somewhat arbitrary
    float minDistance = mainCamera->FarClip() * 0.25f;
    if (shadowBox.min.z > minDistance)
    {
        float move = shadowBox.min.z - minDistance;
        shadowCamera.Translate(shadowCameraRot * Vector3(0.0f, 0.f, move));
        shadowBox.min.z -= move;
        shadowBox.max.z -= move;
    }

    shadowCamera.SetOrthographic(true);
    shadowCamera.SetFarClip(shadowBox.max.z);

    Vector3 center = shadowBox.Center();
    Vector3 boxSize = shadowBox.Size();
    Vector2 size;
    if (light->NonuniformFocus())
        size = Vector2(DirShadowViewSize(light, boxSize.x, texels), DirShadowViewSize(light, boxSize.y, texels));
    else
        size.x = size.y = DirShadowViewSize(light, Max(boxSize.x, boxSize.y), texels);

    shadowCamera.SetOrthoSize(size);
    shadowCamera.SetZoom(1.0f);

    // Center shadow camera to the view space bounding box
    Vector3 adjust(center.x, center.y, 0.0f);
    shadowCamera.Translate(shadowCameraRot * adjust);

    // Snap to whole texels
    float invSize = 1.0f / texels;
    Vector3 viewPos(shadowCameraRot.Inverse() * shadowCamera.WorldPosition());
    Vector2 texelSize(size.x * invSize, size.y * invSize);
    viewPos.x -= fmodf(viewPos.x, texelSize.x);
    viewPos.y -= fmodf(viewPos.y, texelSize.y);
    shadowCamera.SetWorldTransform(shadowCameraRot * viewPos, shadowCameraRot);

    // Shadowcasters are sorted coarsely front-to-back along the light direction. Later translation of the shadow camera
    // does not matter, as it's perpendicular to the direction or a constant offset
    batchResult.SetSortReference(shadowCamera.WorldPosition(), shadowCamera.WorldDirection(), true);
    return true;
}

void ShadowView::SetupPerspective(const Vector3& position, const Quaternion& rotation, float fov, float farClip, float nearClip)
{
    shadowCamera.SetWorldTransform(position, rotation);
    shadowCamera.SetFov(fov);
    shadowCamera.SetZoom(1.0f);
    shadowCamera.SetFarClip(farClip);
    shadowCamera.SetNearClip(nearClip);
    shadowCamera.SetOrthographic(false);
    shadowCamera.SetAspectRatio(1.0f);

    // Shadowcasters are sorted coarsely front-to-back by distance from the light
    batchResult.SetSortReference(position, Vector3::FORWARD, false);
}

void ShadowView::QueueCollectShadowCasters()
{
    if (!collectTask)
        collectTask = new CollectShadowCastersTask();

    collectTask->view = this;
    Tasks::Queue(collectTask.Get());
}

void ShadowView::CollectShadowCasters(uint32_t threadIndex)
{
    Octree* octree = light->GetScene()->GetOctree();
    uint16_t viewMask = mainCamera->ViewMask();
    ShadowCasterSizeTest sizeTest;
    bool cullSmall = SetupShadowCasterSizeTest(sizeTest, light, shadowCamera);

    if (light->GetLightType() != LIGHT_POINT)
    {
        Frustum shadowFrustum = shadowCamera.WorldFrustum();
        if (cullSmall)
            octree->CollectShadowCasters(drawables, octree->Root(), shadowFrustum, sizeTest, viewMask);
        else
            octree->CollectShadowCasters(drawables, octree->Root(), shadowFrustum, viewMask);

        // Process the far directional light cascade threaded, as it can be assumed to be much larger than the near one
        if (light->GetLightType() == LIGHT_DIRECTIONAL && this == &light->ShadowViews()[1] && drawables.size() >= 2 * MIN_SHADOWCASTERS_TASK_SIZE)
            ProcessShadowCastersThreaded();
        else
        {
            for (auto it = drawables.begin(); it != drawables.end(); ++it)
                (*it)->PrepareShadowRender(threadIndex, batchResult, mainCamera, &shadowCamera);
        }
        return;
    }

    // For a point light, collect all faces in this task, which is the first face's. Collect the initial drawables via a sphere query
    if (cullSmall)
        octree->CollectShadowCasters(drawables, octree->Root(), light->WorldSphere(), sizeTest, viewMask);
    else
        octree->CollectShadowCasters(drawables, octree->Root(), light->WorldSphere(), viewMask);

    const std::vector<BoundingBox>& worldBounds = light->GetScene()->worldBounds;
    Vector3 lightPos = light->WorldPosition();
    std::vector<ShadowView>& views = light->ShadowViews();

    // Check which faces each drawable belongs to. Keep in this view's drawable list only the ones that belong to the first face
    size_t keep = 0;
    for (size_t i = 0; i < drawables.size(); ++i)
    {
        Drawable* drawable = drawables[i];
        const BoundingBox& box = worldBounds[drawable->Id()];

        Vector3 p = box.Center() - lightPos;
        Vector3 halfExt = box.HalfSize();

        uint32_t faceMask = PointLightFaceMask(p, halfExt);
        // Drawable may be too small on some faces only
        if (cullSmall)
            faceMask = PointLightCullSmallFaces(faceMask, p, halfExt, sizeTest.minSize, sizeTest.nearClip);

        if ((faceMask & 1) && render)
        {
            drawable->PrepareShadowRender(threadIndex, batchResult, mainCamera, &shadowCamera);
            drawables[keep++] = drawable;
        }

        for (uint32_t j = 1; j < MAX_CUBE_FACES; ++j)
        {
            if ((faceMask & (1 << j)) && views[j].render)
            {
                views[j].drawables.push_back(drawable);
                drawable->PrepareShadowRender(threadIndex, views[j].batchResult, mainCamera, &shadowCamera);
            }
        }
    }

    drawables.resize(keep);
}

void ShadowView::ProcessShadowCastersThreaded()
{
    size_t numDrawables = drawables.size();
    size_t drawablesPerTask = Max(MIN_SHADOWCASTERS_TASK_SIZE, numDrawables / Tasks::NumThreads());
    size_t numTasks = 0;
    std::atomic<size_t> pending(0);

    for (size_t start = 0; start < numDrawables; start += drawablesPerTask)
    {
        ProcessShadowCastersTask* task = GetFreeTask(processTasks, numTasks++);
        task->view = this;
        task->start = drawables.data() + start;
        task->end = drawables.data() + Min(start + drawablesPerTask, numDrawables);
        task->pending = &pending;
        task->batchResult.Clear();
        task->batchResult.SetSortReference(batchResult.sortOrigin, batchResult.sortDirection, batchResult.sortOrthographic);
    }

    pending.store(numTasks);
    Tasks::Queue(numTasks, reinterpret_cast<Task**>(processTasks.data()));

    // Help completing the tasks while waiting
    while (pending.load() > 0)
        Tasks::CompleteOne();

    for (size_t i = 0; i < numTasks; ++i)
        batchResult.Merge(processTasks[i]->batchResult);
}

void ShadowView::SetViewport(const IntRect& viewport_, Texture* shadowTexture)
{
    viewport = viewport_;

    LightType lightType = light->GetLightType();
    if (lightType == LIGHT_POINT)
        return;

    float width = (float)shadowTexture->Width();
    float height = (float)shadowTexture->Height();

    if (lightType == LIGHT_DIRECTIONAL)
    {
        // Calculate the UV rect where the cascade is valid for sampling, shrunk by a margin to keep the filter footprint inside the viewport
        float marginX = DIR_SHADOW_UV_MARGIN / width;
        float marginY = DIR_SHADOW_UV_MARGIN / height;

        uvRect = Vector4(
            (float)viewport.left / width + marginX,
            (height - (float)viewport.bottom) / height + marginY,
            (float)viewport.right / width - marginX,
            (height - (float)viewport.top) / height - marginY
        );
    }

    Vector3 viewScale(0.5f * (float)viewport.Width() / width, 0.5f * (float)viewport.Height() / height, 0.5f);
    Vector3 viewOffset((float)viewport.left / width + viewScale.x, (height - (float)viewport.bottom) / height + viewScale.y, 0.5f);

    Matrix4 texAdjust(Matrix4::IDENTITY);
    texAdjust.SetTranslation(viewOffset);
    texAdjust.SetScale(viewScale);

    shadowMatrix = texAdjust * shadowCamera.ProjectionMatrix() * shadowCamera.ViewMatrix();
}

void ShadowView::CheckCached(const Matrix4& oldShadowMatrix, bool shadowRectChanged)
{
    if (shadowRectChanged || !shadowMatrix.Equals(oldShadowMatrix, 0.0001f) || lastNumDrawables != (uint32_t)drawables.size())
        return;

    const std::vector<LocalTransform>& localTransforms = light->GetScene()->localTransforms;
    if (IsFrameNewer(localTransforms[light->Id()].lastUpdateFrame, lastRenderFrame))
        return;

    for (auto it = drawables.begin(); it != drawables.end(); ++it)
    {
        if (IsFrameNewer(localTransforms[(*it)->Id()].lastUpdateFrame, lastRenderFrame))
            return;
    }

    // Not going to render, so restore the old shadow matrix
    shadowMatrix = oldShadowMatrix;
    render = false;
}

void ShadowView::Invalidate()
{
    render = false;
    lastRenderFrame = 0;
    lastNumDrawables = 0;
}
