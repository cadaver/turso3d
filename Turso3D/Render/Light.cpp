// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "Camera.h"
#include "DebugRenderer.h"
#include "Light.h"
#include "Octree.h"
#include "ShadowMap.h"
#include "../Base/Tasks.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Texture.h"
#include "../Math/AreaAllocator.h"
#include "../Math/Polyhedron.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>

static const LightType DEFAULT_LIGHTTYPE = LIGHT_POINT;
static const Color DEFAULT_COLOR = Color(1.0f, 1.0f, 1.0f, 0.5f);
static const float DEFAULT_RANGE = 10.0f;
static const float DEFAULT_SPOT_FOV = 30.0f;
static const float DEFAULT_FADE_START = 0.9f;
static const float DEFAULT_SHADOW_RESOLUTION = 0.25f;
static const float DEFAULT_SHADOW_SPLIT_DISTANCE = 20.0f;
static const float DEFAULT_SHADOW_MAX_DISTANCE = 250.0f;
static const float DEFAULT_SHADOW_MAX_STRENGTH = 0.0f;
static const float DEFAULT_SHADOW_QUANTIZE = 1.0f;
static const float DEFAULT_SHADOW_MIN_VIEW = 10.0f;
static const float DEFAULT_SHADOW_CULL_SIZE = 3.0f;
static const float DEFAULT_SHADOW_DEPTH_BIAS = 4.0f;
static const float DEFAULT_SHADOW_SLOPESCALE_BIAS = 1.5f;
static const float PERSPECTIVE_SHADOW_NEARCLIP = 0.02f;
static const float MIN_SHADOW_RESOLUTION = 0.05f;
// Margin in texels from the directional light cascade edges where the cascade is not sampled, to keep the shadow filter footprint inside the cascade.
static const float DIR_SHADOW_UV_MARGIN = 2.0f;
// Padding in texels added around the area a directional light cascade must cover. Accounts for the UV margin and texel snapping.
static const float DIR_SHADOW_PADDING = DIR_SHADOW_UV_MARGIN + 1.0f;
static const Vector4 EMPTY_UV_RECT(1.0f, 1.0f, 0.0f, 0.0f);
// Margin in world units, plus a ratio of the bounds size, by which visible geometry bounds are inflated before clipping a cascade's frustum with them.
// Prevents flat geometry (zero thickness bounds) from producing a degenerate or empty clipped volume due to floating point precision.
static const float DIR_SHADOW_RECEIVER_MARGIN = 0.01f;
static const float DIR_SHADOW_RECEIVER_MARGIN_RATIO = 0.001f;

static const Quaternion pointLightFaceRotations[] =
{
    Quaternion(0.0f, 90.0f, 0.0f),
    Quaternion(0.0f, -90.0f, 0.0f),
    Quaternion(-90.0f, 0.0f, 0.0f),
    Quaternion(90.0f, 0.0f, 0.0f),
    Quaternion(0.0f, 0.0f, 0.0f),
    Quaternion(0.0f, 180.0f, 0.0f)
};

static const char* lightTypeNames[] =
{
    "directional",
    "point",
    "spot",
    0
};

/// %Task for collecting draw calls from shadowcasting drawables.
struct CollectShadowBatchesTask : public Task
{
    void Run(uint32_t threadIndex) override;

    ShadowView* view;
    Octree* octree;
};

/// %Task for splitting up directional light shadowcaster processing.
struct ProcessDirLightCastersTask : public Task
{
    void Run(uint32_t threadIndex) override;

    ShadowView* view;
    Drawable** start;
    Drawable** end;
    BatchResult batchResult;
};

ShadowView::ShadowView() :
    light(nullptr),
    mainCamera(nullptr),
    lastNumDrawables(0),
    lastRenderFrame(0)
{
}

ShadowView::~ShadowView()
{
}

Light::Light() :
    lightType(DEFAULT_LIGHTTYPE),
    color(DEFAULT_COLOR),
    distance(0.0f),
    range(DEFAULT_RANGE),
    fov(DEFAULT_SPOT_FOV),
    fadeStart(DEFAULT_FADE_START),
    shadowResolution(DEFAULT_SHADOW_RESOLUTION),
    shadowFadeStart(DEFAULT_FADE_START),
    shadowSplitDistance(DEFAULT_SHADOW_SPLIT_DISTANCE),
    shadowMaxDistance(DEFAULT_SHADOW_MAX_DISTANCE),
    shadowMaxStrength(DEFAULT_SHADOW_MAX_STRENGTH),
    shadowQuantize(DEFAULT_SHADOW_QUANTIZE),
    shadowMinView(DEFAULT_SHADOW_MIN_VIEW),
    shadowCullSize(DEFAULT_SHADOW_CULL_SIZE),
    shadowDepthBias(DEFAULT_SHADOW_DEPTH_BIAS),
    shadowSlopeScaleBias(DEFAULT_SHADOW_SLOPESCALE_BIAS),
    shadowMap(nullptr),
    shadowTexture(nullptr)
{
}

void Light::Register()
{
    RegisterType<Light>();
    CopyBaseAttributes<Light, Drawable>();
    RegisterAttribute("lightType", &Light::LightTypeAttr, &Light::SetLightTypeAttr, (int)DEFAULT_LIGHTTYPE, lightTypeNames);
    RegisterRefAttribute("color", &Light::GetColor, &Light::SetColor, DEFAULT_COLOR);
    RegisterAttribute("range", &Light::Range, &Light::SetRange, DEFAULT_RANGE);
    RegisterAttribute("fov", &Light::Fov, &Light::SetFov, DEFAULT_SPOT_FOV)->SetRange(0.0f, 180.0f);
    RegisterAttribute("fadeStart", &Light::FadeStart, &Light::SetFadeStart, DEFAULT_FADE_START)->SetRange(0.0f, 1.0f);
    RegisterAttribute("shadowResolution", &Light::ShadowResolution, &Light::SetShadowResolution, DEFAULT_SHADOW_RESOLUTION)->SetRange(MIN_SHADOW_RESOLUTION, 1.0f);
    RegisterAttribute("shadowFadeStart", &Light::ShadowFadeStart, &Light::SetShadowFadeStart, DEFAULT_FADE_START)->SetRange(0.0f, 1.0f);
    RegisterAttribute("shadowSplitDistance", &Light::ShadowSplitDistance, &Light::SetShadowSplitDistance, DEFAULT_SHADOW_SPLIT_DISTANCE);
    RegisterAttribute("shadowMaxDistance", &Light::ShadowMaxDistance, &Light::SetShadowMaxDistance, DEFAULT_SHADOW_MAX_DISTANCE);
    RegisterAttribute("shadowMaxStrength", &Light::ShadowMaxStrength, &Light::SetShadowMaxStrength, DEFAULT_SHADOW_MAX_STRENGTH)->SetRange(0.0f, 1.0f);
    RegisterAttribute("shadowQuantize", &Light::ShadowQuantize, &Light::SetShadowQuantize, DEFAULT_SHADOW_QUANTIZE);
    RegisterAttribute("shadowMinView", &Light::ShadowMinView, &Light::SetShadowMinView, DEFAULT_SHADOW_MIN_VIEW);
    RegisterAttribute("shadowCullSize", &Light::ShadowCullSize, &Light::SetShadowCullSize, DEFAULT_SHADOW_CULL_SIZE);
    RegisterAttribute("shadowDepthBias", &Light::ShadowDepthBias, &Light::SetShadowDepthBias, DEFAULT_SHADOW_DEPTH_BIAS);
    RegisterAttribute("shadowSlopeScaleBias", &Light::ShadowSlopeScaleBias, &Light::SetShadowSlopeScaleBias, DEFAULT_SHADOW_SLOPESCALE_BIAS);
}

void Light::SetLightType(LightType type)
{
    if (type != lightType)
    {
        lightType = type;
        GetNode()->MarkDirty();
    }
}

void Light::SetColor(const Color& color_)
{
    color = color_;
}

void Light::SetRange(float range_)
{
    range_ = Max(range_, 0.0f);
    if (range_ != range)
    {
        range = range_;
        GetNode()->MarkDirty();
    }
}

void Light::SetFov(float fov_)
{
    fov_ = Clamp(fov_, 0.0f, 180.0f);
    if (fov_ != fov)
    {
        fov = fov_;
        GetNode()->MarkDirty();
    }
}

void Light::SetFadeStart(float start)
{
    fadeStart = Clamp(start, 0.0f, 1.0f - M_EPSILON);
}

void Light::SetShadowResolution(float resolution)
{
    float divisor = roundf(1.0f / Clamp(resolution, MIN_SHADOW_RESOLUTION, 1.0f));
    shadowResolution = 1.0f / divisor;
}

void Light::SetShadowFadeStart(float start)
{
    shadowFadeStart = Clamp(start, 0.0f, 1.0f - M_EPSILON);
}

void Light::SetShadowSplitDistance(float distance_)
{
    shadowSplitDistance = Max(distance_, 0.0f);
}

void Light::SetShadowMaxDistance(float distance_)
{
    shadowMaxDistance = Max(distance_, 0.0f);
}

void Light::SetShadowMaxStrength(float strength)
{
    shadowMaxStrength = Clamp(strength, 0.0f, 1.f);
}

void Light::SetShadowQuantize(float quantize)
{
    shadowQuantize = Max(quantize, M_EPSILON);
}

void Light::SetShadowMinView(float minView)
{
    shadowMinView = Max(minView, M_EPSILON);
}

void Light::SetShadowCullSize(float size)
{
    shadowCullSize = Max(size, 0.0f);
}

void Light::SetShadowDepthBias(float bias)
{
    shadowDepthBias = Max(bias, 0.0f);
}

void Light::SetShadowSlopeScaleBias(float bias)
{
    shadowSlopeScaleBias = Max(bias, 0.0f);
}

Color Light::EffectiveColor() const
{
    if (maxDistance > 0.0f)
    {
        float scaledDistance = distance / maxDistance;
        if (scaledDistance >= fadeStart)
            return color.Lerp(Color::BLACK, (scaledDistance - fadeStart) / (1.0f - fadeStart));
    }

    return color;
}

float Light::ShadowStrength() const
{
    if (!CastShadows())
        return 1.0f;

    if (lightType != LIGHT_DIRECTIONAL && shadowMaxDistance > 0.0f)
    {
        float scaledDistance = distance / shadowMaxDistance;
        if (scaledDistance >= shadowFadeStart)
            return Lerp(shadowMaxStrength, 1.0f, (scaledDistance - shadowFadeStart) / (1.0f - shadowFadeStart));
    }

    return shadowMaxStrength;
}

Vector2 Light::ShadowCascadeSplits() const
{
    return Vector2(shadowSplitDistance, shadowMaxDistance);
}

Vector4 Light::ShadowParameters() const
{
    if (!shadowTexture)
        return Vector4::ZERO;
    else
        return Vector4(0.5f / (float)shadowTexture->Width(), 0.5f / (float)shadowTexture->Height(), ShadowStrength(), 0.0f);
}

Vector3 Light::WorldPosition() const
{
    return GetNode()->WorldPosition();
}

Vector3 Light::WorldDirection() const
{
    return GetNode()->WorldDirection();
}

Frustum Light::WorldFrustum() const
{
    const Matrix3x4& transform = WorldTransform();
    Matrix3x4 frustumTransform(transform.Translation(), transform.Rotation(), 1.0f);
    Frustum ret;
    ret.Define(fov, 1.0f, 1.0f, 0.0f, range, frustumTransform);
    return ret;
}

Sphere Light::WorldSphere() const
{
    return Sphere(scene->worldTransforms[id].Translation(), range);
}

uint32_t Light::ShadowTextureIndex() const
{
    return lightType == LIGHT_DIRECTIONAL ? SM_CASCADE : SM_ATLAS;
}

uint32_t Light::NumActiveShadowViews() const
{
    uint32_t ret = 0;
    for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
    {
        if (it->render)
            ++ret;
    }
    return ret;
}

void Light::Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance_) const
{
    if (lightType == LIGHT_SPOT)
    {
        float hitDistance = ray.HitDistance(WorldFrustum());
        if (hitDistance <= maxDistance_)
        {
            RaycastResult res;
            res.position = ray.origin + hitDistance * ray.direction;
            res.normal = -ray.direction;
            res.distance = hitDistance;
            res.drawable = const_cast<Light*>(this);
            res.subObject = 0;
            dest.push_back(res);
        }
    }
    else if (lightType == LIGHT_POINT)
    {
        float hitDistance = ray.HitDistance(WorldSphere());
        if (hitDistance <= maxDistance_)
        {
            RaycastResult res;
            res.position = ray.origin + hitDistance * ray.direction;
            res.normal = -ray.direction;
            res.distance = hitDistance;
            res.drawable = const_cast<Light*>(this);
            res.subObject = 0;
            dest.push_back(res);
        }
    }
}

void Light::RenderDebug(DebugRenderer* debug) const
{
    if (lightType == LIGHT_SPOT)
        debug->AddFrustum(WorldFrustum(), color);
    else if (lightType == LIGHT_POINT)
        debug->AddSphere(WorldSphere(), color);
}

void Light::PostTransformUpdate(uint32_t threadIndex)
{
    BoundingBox& worldBounds = scene->worldBounds[id];

    switch (lightType)
    {
    case LIGHT_DIRECTIONAL:
        // Directional light always sets humongous bounding box not affected by transform
        worldBounds.Define(-M_MAX_FLOAT, M_MAX_FLOAT);
        break;

    case LIGHT_POINT:
    {
        const Vector3& center = scene->worldTransforms[id].Translation();
        Vector3 edge(range, range, range);
        worldBounds.Define(center - edge, center + edge);
    }
    break;

    case LIGHT_SPOT:
        worldBounds.Define(WorldFrustum());
        break;
    }

    // Reinsert if no longer fits the octant, otherwise update the octant content bounds
    // Note: directional light will be attempted to be reinserted each time its transform changes due to the huge bounds
    scene->GetOctree()->QueueUpdate(threadIndex, this);
}

void Light::PrepareRender(uint32_t /*threadIndex*/, MainBatchResult& result, Camera* camera)
{
    const Matrix3x4& worldTransform = WorldTransform();

    distance = (worldTransform.Translation() - camera->WorldPosition()).Length();
    if (maxDistance > 0.0f && distance > maxDistance)
        return;

    // If light was invisible the frame before, reset the cached shadow rect (may have been overwritten with something else)
    if (scene->lastVisible[id] != Gfx::PreviousFrame())
        shadowRect = IntRect::ZERO;

    result.lights.push_back(this);

    scene->lastVisible[id] = Gfx::CurrentFrame();

    // Shadowcasting light sets up tasks to query shadowcasters
    if (ShadowStrength() < 1.0f && result.shadowMap)
    {
        shadowMap = result.shadowMap;
        shadowTexture = result.shadowMap->textures[ShadowTextureIndex()];
        SetupShadowViews(camera, result.lastReceiverBoundsValid ? result.lastReceiverBounds : nullptr);
    }
    else
    {
        shadowMap = nullptr;
        shadowTexture = nullptr;
        shadowViews.clear();
    }
}

void Light::SetupShadowViews(Camera* mainCamera, const BoundingBox* lastReceiverBounds)
{
    size_t numViews = 1;
    if (lightType == LIGHT_DIRECTIONAL)
        numViews = 2;
    else if (lightType == LIGHT_POINT)
        numViews = MAX_CUBE_FACES;

    Frustum mainCameraFrustum = mainCamera->WorldFrustum();

    shadowViews.resize(numViews);

    for (size_t i = 0; i < numViews; ++i)
    {
        ShadowView& view = shadowViews[i];
        Node* node = GetNode();

        view.light = this;
        view.mainCamera = mainCamera;
        view.drawables.clear();
        view.batchResult.Clear();
        view.render = true;

        switch (lightType)
        {
        case LIGHT_DIRECTIONAL:
        {
            Vector2 cascadeSplits = ShadowCascadeSplits();

            view.splitMinZ = Max(mainCamera->NearClip(), i == 0 ? 0.0f : cascadeSplits.x);
            view.splitMaxZ = Min(mainCamera->FarClip(), i == 0 ? cascadeSplits.x : cascadeSplits.y);
            float extrusionDistance = mainCamera->FarClip();

            // Calculate initial position & rotation
            Quaternion shadowCameraRot = node->WorldRotation();
            view.shadowCamera.SetWorldTransform(mainCamera->WorldPosition() - extrusionDistance * node->WorldDirection(), shadowCameraRot);

            // Calculate the portion of the main camera's frustum covered by the cascade
            Frustum splitFrustum = mainCamera->WorldSplitFrustum(view.splitMinZ, view.splitMaxZ);
            BoundingBox shadowBox;
            shadowBox.Define(splitFrustum.Transformed(view.shadowCamera.ViewMatrix()));

            // Focus on the visible geometry within this cascade if possible
            if (lastReceiverBounds)
            {
                const BoundingBox& receiverBounds = lastReceiverBounds[i];

                // If there was no visible geometry in the cascade, skip rendering the view
                if (!receiverBounds.IsDefined())
                {
                    view.render = false;
                    continue;
                }

                float margin = DIR_SHADOW_RECEIVER_MARGIN + DIR_SHADOW_RECEIVER_MARGIN_RATIO * receiverBounds.Size().Length();
                Vector3 marginVec(margin, margin, margin);

                Polyhedron frustumVolume(splitFrustum);
                frustumVolume.Clip(BoundingBox(receiverBounds.min - marginVec, receiverBounds.max + marginVec));

                // If volume became empty, skip rendering the view
                if (frustumVolume.Empty())
                {
                    view.render = false;
                    continue;
                }
                else
                {
                    // Fit the clipped volume inside a bounding box
                    frustumVolume.Transform(view.shadowCamera.ViewMatrix());
                    shadowBox.Define(frustumVolume);
                }
            }

            // If shadow camera is far away from the frustum, can bring it closer for better depth precision
            /// \todo The minimum distance is somewhat arbitrary
            float minDistance = mainCamera->FarClip() * 0.25f;
            if (shadowBox.min.z > minDistance)
            {
                float move = shadowBox.min.z - minDistance;
                view.shadowCamera.Translate(shadowCameraRot * Vector3(0.0f, 0.f, move));
                shadowBox.min.z -= move,
                    shadowBox.max.z -= move;
            }

            view.shadowCamera.SetOrthographic(true);
            view.shadowCamera.SetFarClip(shadowBox.max.z);

            Vector3 center = shadowBox.Center();
            Vector3 boxSize = shadowBox.Size();
            // Final shadow map size is not known yet, estimate from the cascade texture size
            float texels = (float)shadowTexture->Height();
            float maxDimension = DirShadowViewSize(Max(boxSize.x, boxSize.y), texels);
            Vector2 size(maxDimension, maxDimension);

            view.shadowCamera.SetOrthoSize(size);
            view.shadowCamera.SetZoom(1.0f);

            // Center shadow camera to the view space bounding box
            Vector3 adjust(center.x, center.y, 0.0f);
            view.shadowCamera.Translate(shadowCameraRot * adjust);

            // Store the shadowcaster collection rect in light rotated space for focusing and cascade selection later
            Vector3 rotatedPos = shadowCameraRot.Inverse() * view.shadowCamera.WorldPosition();
            view.collectMin = Vector2(rotatedPos.x, rotatedPos.y) - 0.5f * size;
            view.collectMax = Vector2(rotatedPos.x, rotatedPos.y) + 0.5f * size;
        }
        break;

        case LIGHT_POINT:
            view.shadowCamera.SetWorldTransform(node->WorldPosition(), pointLightFaceRotations[i]);
            view.shadowCamera.SetFov(90.0f);
            view.shadowCamera.SetZoom(1.0f); // Will be corrected later to prevent edge artifacts
            view.shadowCamera.SetFarClip(Range());
            view.shadowCamera.SetNearClip(Range() * PERSPECTIVE_SHADOW_NEARCLIP);
            view.shadowCamera.SetOrthographic(false);
            view.shadowCamera.SetAspectRatio(1.0f);
            break;

        case LIGHT_SPOT:
            view.shadowCamera.SetWorldTransform(node->WorldPosition(), node->WorldRotation());
            view.shadowCamera.SetFov(fov);
            view.shadowCamera.SetZoom(1.0f);
            view.shadowCamera.SetFarClip(Range());
            view.shadowCamera.SetNearClip(Range() * PERSPECTIVE_SHADOW_NEARCLIP);
            view.shadowCamera.SetOrthographic(false);
            view.shadowCamera.SetAspectRatio(1.0f);
            break;
        }

        // Early check to make sure the shadow camera is within main frustum; otherwise can skip render
        // On the frame a light comes back into the view, all views must be rendered due to possible stale content
        if (shadowRect == IntRect::ZERO || mainCameraFrustum.IsInsideFast(view.shadowCamera.WorldFrustum()))
        {
            // Shadowcasters are sorted coarsely front-to-back from the light: along the light direction for directional light, otherwise by distance from the light.
            // For directional light, later translation of the shadow camera does not matter, as it's perpendicular to the direction or a constant offset
            if (lightType == LIGHT_DIRECTIONAL)
                view.batchResult.SetSortReference(view.shadowCamera.WorldPosition(), view.shadowCamera.WorldDirection(), true);
            else
                view.batchResult.SetSortReference(node->WorldPosition(), Vector3::FORWARD, false);
        }
        else
            view.render = false;
    }

    // Queue shadow batch collection tasks last, when all views have been prepared first
    size_t taskIdx = 0;

    for (size_t i = 0; i < numViews; ++i)
    {
        if (!shadowViews[i].render)
            continue;

        if (taskIdx >= shadowTasks.size())
            shadowTasks.push_back(new CollectShadowBatchesTask());

        // Use only 1 task for point light, which always operates on the first face's view, even if that face itself is not rendered. Otherwise task per split
        CollectShadowBatchesTask* task = GetFreeTask(shadowTasks, taskIdx++);
        task->view = &shadowViews[lightType == LIGHT_POINT ? 0 : i];
        task->octree = scene->GetOctree();
        Tasks::Queue(task);

        if (lightType == LIGHT_POINT)
            break;
    }
}

void Light::FinalizeShadowViews()
{
    IntRect oldShadowRect = shadowRect;

    AllocateShadowRect();

    // Check if render can be optimized away: shadow rect allocation stayed same, shadow matrix stayed same, and neither the light or shadowcasters updated themselves
    bool lightOrShadowCastersUpdated = false;

    for (size_t i = 0; i < shadowViews.size(); ++i)
    {
        ShadowView& view = shadowViews[i];
        // Directional light cascades are not sampled unless they are finalized below
        view.uvRect = EMPTY_UV_RECT;

        if (!shadowMap)
            view.render = false;

        if (!view.render)
            continue;

        Matrix4 oldShadowMatrix = view.shadowMatrix;
        int actualShadowMapSize = ActualShadowMapSize();

        switch (lightType)
        {
        case LIGHT_DIRECTIONAL:
            {
                // If there are no shadowcasters, the cascade does not need to be rendered or sampled.
                // Force re-render once shadowcasters appear again
                if (view.drawables.empty())
                {
                    view.render = false;
                    view.lastRenderFrame = 0;
                    view.lastNumDrawables = 0;
                    continue;
                }

                IntVector2 topLeft(shadowRect.left, shadowRect.top);
                if (i & 1)
                    topLeft.x += actualShadowMapSize;
                view.viewport = IntRect(topLeft.x, topLeft.y, topLeft.x + actualShadowMapSize, topLeft.y + actualShadowMapSize);

                Quaternion shadowCameraRot = view.shadowCamera.WorldRotation();
                Vector3 viewPos(shadowCameraRot.Inverse() * view.shadowCamera.WorldPosition());
                Vector2 size(view.shadowCamera.OrthoSize() * view.shadowCamera.AspectRatio(), view.shadowCamera.OrthoSize());

                // Focus on the shadowcasters: receivers outside their light space XY extents can not be in shadow
                Matrix3 lightRot = shadowCameraRot.Inverse().RotationMatrix();
                Vector2 casterMin(M_MAX_FLOAT, M_MAX_FLOAT);
                Vector2 casterMax(-M_MAX_FLOAT, -M_MAX_FLOAT);

                for (auto it = view.drawables.begin(); it != view.drawables.end(); ++it)
                {
                    const BoundingBox& box = scene->worldBounds[(*it)->Id()];
                    Vector3 center = lightRot * box.Center();
                    Vector3 halfExt = box.HalfSize();
                    float hx = Abs(lightRot.m00) * halfExt.x + Abs(lightRot.m01) * halfExt.y + Abs(lightRot.m02) * halfExt.z;
                    float hy = Abs(lightRot.m10) * halfExt.x + Abs(lightRot.m11) * halfExt.y + Abs(lightRot.m12) * halfExt.z;
                    casterMin.x = Min(casterMin.x, center.x - hx);
                    casterMin.y = Min(casterMin.y, center.y - hy);
                    casterMax.x = Max(casterMax.x, center.x + hx);
                    casterMax.y = Max(casterMax.y, center.y + hy);
                }

                Vector2 focusMin(Max(casterMin.x, view.collectMin.x), Max(casterMin.y, view.collectMin.y));
                Vector2 focusMax(Min(casterMax.x, view.collectMax.x), Min(casterMax.y, view.collectMax.y));

                // Shrink the view per axis only if the quantized size becomes smaller, to not lose resolution from padding & quantization
                float texels = (float)actualShadowMapSize;
                float focusSize = DirShadowViewSize(Max(Max(focusMax.x - focusMin.x, 0.0f), Max(focusMax.y - focusMin.y, 0.0f)), texels);
                if (focusSize < size.x)
                {
                    size.x = focusSize;
                    viewPos.x = 0.5f * (focusMin.x + focusMax.x);
                }
                if (focusSize < size.y)
                {
                    size.y = focusSize;
                    viewPos.y = 0.5f * (focusMin.y + focusMax.y);
                }

                // Snap to whole texels
                float invSize = 1.0f / actualShadowMapSize;
                Vector2 texelSize(size.x * invSize, size.y * invSize);
                viewPos.x -= fmodf(viewPos.x, texelSize.x);
                viewPos.y -= fmodf(viewPos.y, texelSize.y);

                view.shadowCamera.SetOrthoSize(size);
                view.shadowCamera.SetWorldTransform(shadowCameraRot * viewPos, shadowCameraRot);
            }
            break;

        case LIGHT_POINT:
            {
                IntVector2 topLeft(shadowRect.left, shadowRect.top);
                if (i & 1)
                    topLeft.y += actualShadowMapSize;
                topLeft.x += ((uint32_t)i >> 1) * actualShadowMapSize;
                view.viewport = IntRect(topLeft.x, topLeft.y, topLeft.x + actualShadowMapSize, topLeft.y + actualShadowMapSize);

                // Adjust zoom now when shadow map size known, to counteract virtual cube edge issues
                view.shadowCamera.SetZoom((float)(actualShadowMapSize - 4) / (float)actualShadowMapSize);

                // All faces share the same shadow parameters. Calculate for each, as the first face may not be rendered
                view.shadowMatrix = PointShadowMatrix();
            }
            break;

        case LIGHT_SPOT:
            {
                IntVector2 topLeft(shadowRect.left, shadowRect.top);
                view.viewport = IntRect(topLeft.x, topLeft.y, topLeft.x + actualShadowMapSize, topLeft.y + actualShadowMapSize);
            }
            break;
        }

        if (lightType != LIGHT_POINT)
        {
            float width = (float)shadowTexture->Width();
            float height = (float)shadowTexture->Height();
            Vector3 viewOffset((float)view.viewport.left / width, (height - (float)view.viewport.bottom) / height, 0.0f);
            Vector3 viewScale(0.5f * (float)view.viewport.Width() / width, 0.5f * (float)view.viewport.Height() / height, 1.0f);

            viewOffset.x += viewScale.x;
            viewOffset.y += viewScale.y;
            viewOffset.z = 0.5f;
            viewScale.z = 0.5f;

            Matrix4 texAdjust(Matrix4::IDENTITY);
            texAdjust.SetTranslation(viewOffset);
            texAdjust.SetScale(viewScale);

            view.shadowMatrix = texAdjust * view.shadowCamera.ProjectionMatrix() * view.shadowCamera.ViewMatrix();
        }

        lightOrShadowCastersUpdated = IsFrameNewer(scene->localTransforms[id].lastUpdateFrame, view.lastRenderFrame) || view.lastNumDrawables != (uint32_t)view.drawables.size();

        if (!lightOrShadowCastersUpdated)
        {
            for (auto it = view.drawables.begin(); it != view.drawables.end(); ++it)
            {
                if (IsFrameNewer(scene->localTransforms[(*it)->Id()].lastUpdateFrame, view.lastRenderFrame))
                {
                    lightOrShadowCastersUpdated = true;
                    break;
                }
            }
        }

        if (!lightOrShadowCastersUpdated && view.shadowMatrix.Equals(oldShadowMatrix, 0.0001f) && shadowRect == oldShadowRect)
        {
            // If not going to render, restore the old shadow matrix
            view.shadowMatrix = oldShadowMatrix;
            view.render = false;
        }

        // For directional light, calculate the UV rect where the cascade is valid for sampling: the intersection of the shadowcaster collection rect
        // and the cascade viewport, shrunk by a margin to keep the filter footprint inside the viewport
        if (lightType == LIGHT_DIRECTIONAL)
        {
            Quaternion shadowCameraRot = view.shadowCamera.WorldRotation();
            Vector4 p0 = view.shadowMatrix * Vector4(shadowCameraRot * Vector3(view.collectMin, 0.0f), 1.0f);
            Vector4 p1 = view.shadowMatrix * Vector4(shadowCameraRot * Vector3(view.collectMax, 0.0f), 1.0f);

            float width = (float)shadowTexture->Width();
            float height = (float)shadowTexture->Height();
            float marginX = DIR_SHADOW_UV_MARGIN / width;
            float marginY = DIR_SHADOW_UV_MARGIN / height;

            view.uvRect = Vector4(
                Max(Min(p0.x, p1.x), (float)view.viewport.left / width + marginX),
                Max(Min(p0.y, p1.y), (height - (float)view.viewport.bottom) / height + marginY),
                Min(Max(p0.x, p1.x), (float)view.viewport.right / width - marginX),
                Min(Max(p0.y, p1.y), (height - (float)view.viewport.top) / height - marginY)
            );
        }
    }
}

float Light::DirShadowViewSize(float size, float texels) const
{
    // Pad so that the original area stays inside the sampling margin after texel snapping
    size *= texels / Max(texels - 2.0f * DIR_SHADOW_PADDING, 1.0f);
    float sqrtQuantize = sqrtf(shadowQuantize);
    float sqrtSize = ceilf(sqrtf(size) / sqrtQuantize) * sqrtQuantize;
    return Max(sqrtSize * sqrtSize, shadowMinView);
}

void Light::FillData(LightData& data) const
{
    float cutoff = lightType == LIGHT_SPOT ? cosf(fov * 0.5f * M_DEGTORAD) : 0.0f;
    data.position = Vector4(WorldPosition(), 1.0f);
    data.direction = Vector4(-WorldDirection(), 0.0f);
    data.attenuation = Vector4(1.0f / Max(range, M_EPSILON), cutoff, 1.0f / (1.0f - cutoff), 1.0f);
    data.color = EffectiveColor();
    if (shadowMap)
    {
        data.shadowParameters = ShadowParameters();
        // Point light shadow parameters do not depend on any face being rendered this frame
        data.shadowMatrix = lightType == LIGHT_POINT ? PointShadowMatrix() : shadowViews[0].shadowMatrix;
    }
    else
        data.shadowParameters = Vector4::ONE; // No shadows
}

Matrix4 Light::PointShadowMatrix() const
{
    int actualShadowMapSize = ActualShadowMapSize();
    Vector2 textureSize((float)shadowTexture->Width(), (float)shadowTexture->Height());
    float nearClip = Range() * PERSPECTIVE_SHADOW_NEARCLIP;
    float farClip = Range();
    float q = farClip / (farClip - nearClip);
    float r = -q * nearClip;

    // Pack the atlas rect scale & offset, the face zoom and depth reconstruction parameters
    Matrix4 shadowMatrix(Matrix4::IDENTITY);
    shadowMatrix.m00 = actualShadowMapSize / textureSize.x;
    shadowMatrix.m01 = actualShadowMapSize / textureSize.y;
    shadowMatrix.m02 = (float)shadowRect.left / textureSize.x;
    shadowMatrix.m03 = (textureSize.y - (float)shadowRect.bottom) / textureSize.y;
    shadowMatrix.m10 = (float)(actualShadowMapSize - 4) / (float)actualShadowMapSize;
    shadowMatrix.m11 = q;
    shadowMatrix.m12 = r;
    return shadowMatrix;
}

int Light::ShadowMapSize() const
{
    if (!shadowMap)
        return 0;
    
    int textureSize = shadowMap->textures[ShadowTextureIndex()]->Height();
    if (lightType != LIGHT_DIRECTIONAL)
        textureSize = (int)(textureSize * shadowResolution);
    
    return textureSize;
}

void Light::AllocateShadowRect()
{
    if (!shadowMap)
        return;

    uint32_t index = ShadowTextureIndex();
    int size = ShadowMapSize();
    IntVector2 request(size, size);

    switch (lightType)
    {
    case LIGHT_DIRECTIONAL:
        request.x *= 2;
        break;
    case LIGHT_POINT:
        request.x *= 3;
        request.y *= 2;
        break;
    }

    AreaAllocator& allocator = shadowMap->allocators[index];

    // If light already has its preferred shadow rect from the previous frame, try to reallocate it for shadow map caching
    IntRect oldRect = shadowRect;
    if (request.x == oldRect.Width() && request.y == oldRect.Height())
    {
        if (allocator.AllocateSpecific(oldRect))
            return;
    }

    int retries = 3;

    while (retries--)
    {
        int x, y;
        if (allocator.Allocate(request.x, request.y, x, y))
        {
            shadowRect = IntRect(x, y, x + request.x, y + request.y);
            return;
        }

        request.x /= 2;
        request.y /= 2;
    }

    // If allocation failed, render unshadowed. But shadow batches still need to be processed due to e.g. skin matrices possibly being setup there and nowhere else
    // Also reset shadow views to "never rendered"
    shadowMap = nullptr;
    shadowTexture = nullptr;
    shadowRect = IntRect::ZERO;
    for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
         it->lastRenderFrame = 0;
}

void Light::SetLightTypeAttr(int type)
{
    if (type <= LIGHT_SPOT)
        SetLightType((LightType)type);
}

int Light::LightTypeAttr() const
{
    return (int)lightType;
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
static bool SetupShadowCasterSizeTest(ShadowCasterSizeTest& test, Light* light, ShadowView* view)
{
    float cullSize = light->ShadowCullSize();
    if (cullSize <= 0.0f)
        return false;

    float size = (float)light->ShadowMapSize();
    const Camera& shadowCamera = view->shadowCamera;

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

void CollectShadowBatchesTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("CollectShadowBatchesTask");

    Light* light = view->light;
    uint16_t viewMask = view->mainCamera->ViewMask();
    ShadowCasterSizeTest sizeTest;
    bool cullSmall = SetupShadowCasterSizeTest(sizeTest, light, view);

    switch (light->lightType)
    {
    case LIGHT_DIRECTIONAL:
        {
            std::vector<Drawable*>& drawables = view->drawables;
            if (cullSmall)
                octree->CollectShadowCasters(drawables, octree->Root(), view->shadowCamera.WorldFrustum(), sizeTest, viewMask);
            else
                octree->CollectShadowCasters(drawables, octree->Root(), view->shadowCamera.WorldFrustum(), viewMask);

            if (view == &light->shadowViews[1] && drawables.size())
            {
                // Process far cascade threaded as it can be assumed to be much larger than the near one
                size_t numDrawables = drawables.size();
                size_t drawablesPerTask = Max((size_t)16, numDrawables / Tasks::NumThreads());
                size_t taskIdx = 0;

                for (size_t start = 0; start < numDrawables; start += drawablesPerTask)
                {
                    size_t end = Min(start + drawablesPerTask, numDrawables);

                    ProcessDirLightCastersTask* task = GetFreeTask(light->dirLightCasterTasks, taskIdx++);
                    task->view = view;
                    task->start = drawables.data() + start;
                    task->end = drawables.data() + end;
                    task->batchResult.Clear();
                    task->batchResult.SetSortReference(view->batchResult.sortOrigin, view->batchResult.sortDirection, view->batchResult.sortOrthographic);
                }

                light->pendingDirLightTasks.store(taskIdx);
                Tasks::Queue(taskIdx, reinterpret_cast<Task**>(light->dirLightCasterTasks.data()));

                while (light->pendingDirLightTasks.load() > 0)
                    Tasks::CompleteOne();

                for (size_t i = 0; i < taskIdx; ++i)
                    view->batchResult.Merge(light->dirLightCasterTasks[i]->batchResult);
            }
            else
            {
                for (auto it = drawables.begin(); it != drawables.end(); ++it)
                    (*it)->PrepareShadowRender(threadIndex, view->batchResult, view->mainCamera, &view->shadowCamera);
            }
        }
        break;

    case LIGHT_POINT:
        {
            // For a point light, collect all faces in the same task. Use the first view (positive X) to collect the initial drawables via sphere query
            std::vector<Drawable*>& drawables = view->drawables;
            if (cullSmall)
                octree->CollectShadowCasters(drawables, octree->Root(), light->WorldSphere(), sizeTest, viewMask);
            else
                octree->CollectShadowCasters(drawables, octree->Root(), light->WorldSphere(), viewMask);

            Scene* scene = light->scene;
            Vector3 lightPos = light->WorldPosition();
            std::vector<ShadowView>& views = light->shadowViews;

            // Check which faces each drawable belongs to. Go through in reverse order and remove drawables that don't belong to the first view
            for (size_t i = drawables.size(); i-- > 0;)
            {
                Drawable* drawable = drawables[i];
                const BoundingBox& box = scene->worldBounds[drawable->Id()];

                Vector3 p = box.Center() - lightPos;
                Vector3 halfExt = box.HalfSize();

                uint32_t faceMask = PointLightFaceMask(p, halfExt);
                // Drawable may be too small on some faces only
                if (cullSmall)
                    faceMask = PointLightCullSmallFaces(faceMask, p, halfExt, sizeTest.minSize, sizeTest.nearClip);

                // Positive X
                if ((faceMask & 1) && views[0].render)
                    drawable->PrepareShadowRender(threadIndex, view->batchResult, view->mainCamera, &view->shadowCamera);
                else
                    drawables.erase(drawables.begin() + i);

                // Other faces
                for (uint32_t j = 1; j < MAX_CUBE_FACES; ++j)
                {
                    if (faceMask & (1 << j) && views[j].render)
                    {
                        views[j].drawables.push_back(drawable);
                        drawable->PrepareShadowRender(threadIndex, views[j].batchResult, view->mainCamera, &view->shadowCamera);
                    }
                }
            }
        }
        break;

    case LIGHT_SPOT:
        {
            std::vector<Drawable*>& drawables = view->drawables;
            if (cullSmall)
                octree->CollectShadowCasters(drawables, octree->Root(), view->shadowCamera.WorldFrustum(), sizeTest, viewMask);
            else
                octree->CollectShadowCasters(drawables, octree->Root(), view->shadowCamera.WorldFrustum(), viewMask);

            for (auto it = drawables.begin(); it != drawables.end(); ++it)
                (*it)->PrepareShadowRender(threadIndex, view->batchResult, view->mainCamera, &view->shadowCamera);
        }
        break;
    }
}


void ProcessDirLightCastersTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("ProcessDirLightCastersTask");

    Light* light = view->light;

    for (Drawable** ptr = start; ptr != end; ++ptr)
        (*ptr)->PrepareShadowRender(threadIndex, batchResult, view->mainCamera, &view->shadowCamera);

    light->pendingDirLightTasks.fetch_sub(1);
}
