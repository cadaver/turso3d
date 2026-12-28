// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "Camera.h"
#include "DebugRenderer.h"
#include "Light.h"
#include "Octree.h"
#include "ShadowMap.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Texture.h"
#include "../Scene/Node.h"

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
static const Vector4 EMPTY_UV_RECT(1.0f, 1.0f, 0.0f, 0.0f);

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

Light::Light() :
    lightType(DEFAULT_LIGHTTYPE),
    color(DEFAULT_COLOR),
    brightness(1.0f),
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
    depthBias(DEFAULT_SHADOW_DEPTH_BIAS),
    slopeScaleBias(DEFAULT_SHADOW_SLOPESCALE_BIAS),
    shadowMap(nullptr),
    shadowTexture(nullptr),
    shadowViewsFinalized(false)
{
    SetDrawableBit(DB_NONUNIFORM_FOCUS, true);
}

void Light::Register()
{
    RegisterType<Light>();
    CopyBaseAttributes<Light, Drawable>();
    RegisterAttribute("lightType", &Light::LightTypeAttr, &Light::SetLightTypeAttr, (int)DEFAULT_LIGHTTYPE, lightTypeNames);
    RegisterRefAttribute("color", &Light::GetColor, &Light::SetColor, DEFAULT_COLOR);
    RegisterAttribute("brightness", &Light::Brightness, &Light::SetBrightness, 1.0f);
    RegisterAttribute("range", &Light::Range, &Light::SetRange, DEFAULT_RANGE);
    RegisterAttribute("fov", &Light::Fov, &Light::SetFov, DEFAULT_SPOT_FOV)->SetRange(0.0f, 180.0f);
    RegisterAttribute("fadeStart", &Light::FadeStart, &Light::SetFadeStart, DEFAULT_FADE_START)->SetRange(0.0f, 1.0f);
    RegisterAttribute("shadowResolution", &Light::ShadowResolution, &Light::SetShadowResolution, DEFAULT_SHADOW_RESOLUTION)->SetRange(MIN_SHADOW_RESOLUTION, 1.0f);
    RegisterAttribute("shadowFadeStart", &Light::ShadowFadeStart, &Light::SetShadowFadeStart, DEFAULT_FADE_START)->SetRange(0.0f, 1.0f);
    RegisterAttribute("shadowSplitDistance", &Light::ShadowSplitDistance, &Light::SetShadowSplitDistance, DEFAULT_SHADOW_SPLIT_DISTANCE);
    RegisterAttribute("shadowMaxDistance", &Light::ShadowMaxDistance, &Light::SetShadowMaxDistance, DEFAULT_SHADOW_MAX_DISTANCE);
    RegisterAttribute("shadowStrength", &Light::ShadowMaxStrength, &Light::SetShadowMaxStrength, DEFAULT_SHADOW_MAX_STRENGTH)->SetRange(0.0f, 1.0f);
    RegisterAttribute("shadowQuantize", &Light::ShadowQuantize, &Light::SetShadowQuantize, DEFAULT_SHADOW_QUANTIZE);
    RegisterAttribute("shadowMinView", &Light::ShadowMinView, &Light::SetShadowMinView, DEFAULT_SHADOW_MIN_VIEW);
    RegisterAttribute("shadowCullSize", &Light::ShadowCullSize, &Light::SetShadowCullSize, DEFAULT_SHADOW_CULL_SIZE);
    RegisterAttribute("depthBias", &Light::DepthBias, &Light::SetDepthBias, DEFAULT_SHADOW_DEPTH_BIAS);
    RegisterAttribute("slopeScaleBias", &Light::SlopeScaleBias, &Light::SetSlopeScaleBias, DEFAULT_SHADOW_SLOPESCALE_BIAS);
    RegisterAttribute("nonuniformFocus", &Light::NonuniformFocus, &Light::SetNonuniformFocus, true);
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

void Light::SetBrightness(float brightness_)
{
    brightness = Max(brightness_, 0.0f);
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

void Light::SetNonuniformFocus(bool enable)
{
    SetDrawableBit(DB_NONUNIFORM_FOCUS, enable);
}

void Light::SetDepthBias(float bias)
{
    depthBias = Max(bias, 0.0f);
}

void Light::SetSlopeScaleBias(float bias)
{
    slopeScaleBias = Max(bias, 0.0f);
}

Color Light::EffectiveColor() const
{
    if (lightType != LIGHT_DIRECTIONAL && maxDistance > 0.0f)
    {
        float scaledDistance = distance / maxDistance;
        if (scaledDistance >= fadeStart)
            return (color * brightness).Lerp(Color::BLACK, (scaledDistance - fadeStart) / (1.0f - fadeStart));
    }

    return color * brightness;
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
    // A zero brightness light does not contribute, so do not set up shadow views either
    if (brightness < M_EPSILON)
        return;

    const Matrix3x4& worldTransform = WorldTransform();

    distance = (worldTransform.Translation() - camera->WorldPosition()).Length();
    if (maxDistance > 0.0f && distance > maxDistance)
        return;

    result.lights.push_back(this);

    // If light has already been processed this frame, use the existing shadow view result
    if (scene->lastVisible[id] == Gfx::CurrentFrame())
        return;

    // If light was invisible the frame before, reset the cached shadow rect, as it may have been rendered over
    if (scene->lastVisible[id] != Gfx::PreviousFrame())
        shadowRect = IntRect::ZERO;

    scene->lastVisible[id] = Gfx::CurrentFrame();
    shadowViewsFinalized = false;

    // Shadowcasting light sets up tasks to query shadowcasters
    if (ShadowStrength() < 1.0f && result.shadowMap)
    {
        shadowMap = result.shadowMap;
        shadowTexture = result.shadowMap->textures[ShadowTextureIndex()];
        SetupShadowViews(camera, result.lastReceiverBounds);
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

    shadowViews.resize(numViews);

    Frustum mainCameraFrustum = mainCamera->WorldFrustum();
    Node* node = GetNode();
    float nearClip = range * PERSPECTIVE_SHADOW_NEARCLIP;

    for (size_t i = 0; i < numViews; ++i)
    {
        ShadowView& view = shadowViews[i];
        view.Reset(this, mainCamera);

        switch (lightType)
        {
        case LIGHT_DIRECTIONAL:
            if (!view.SetupDirectional((uint32_t)i, lastReceiverBounds ? &lastReceiverBounds[i] : nullptr, (float)shadowTexture->Height()))
            {
                view.Invalidate();
                continue;
            }
            break;

        case LIGHT_POINT:
            // Note: point light faces are not checked for being visible in the main frustum, because reflection rendering can require other, non-visible faces
            view.SetupPerspective(node->WorldPosition(), pointLightFaceRotations[i], 90.0f, range, nearClip);
            break;

        case LIGHT_SPOT:
            view.SetupPerspective(node->WorldPosition(), node->WorldRotation(), fov, range, nearClip);
            break;
        }
    }

    // Queue shadowcaster collection last, when all views have been prepared. A point light collects all faces in the first face's task
    for (size_t i = 0; i < numViews; ++i)
    {
        if (!shadowViews[i].render)
            continue;

        if (lightType == LIGHT_POINT)
        {
            shadowViews[0].QueueCollectShadowCasters();
            break;
        }

        shadowViews[i].QueueCollectShadowCasters();
    }
}

void Light::FinalizeShadowViews()
{
    shadowViewsFinalized = true;

    if (!shadowViews.size())
        return;

    IntRect oldShadowRect = shadowRect;
    AllocateShadowRect();
    int size = ActualShadowMapSize();

    for (size_t i = 0; i < shadowViews.size(); ++i)
    {
        ShadowView& view = shadowViews[i];
        // Directional light cascades are not sampled unless they are finalized below
        view.uvRect = EMPTY_UV_RECT;

        // Skip if non-rendering
        if (!view.render)
            continue;

        Matrix4 oldShadowMatrix = view.shadowMatrix;

        // Directional light cascades are side by side, point light faces in a 3x2 grid
        IntVector2 topLeft(shadowRect.left, shadowRect.top);
        if (lightType == LIGHT_DIRECTIONAL)
            topLeft.x += (int)i * size;
        else if (lightType == LIGHT_POINT)
        {
            topLeft.x += (int)(i >> 1) * size;
            topLeft.y += (int)(i & 1) * size;
        }
        view.SetViewport(IntRect(topLeft.x, topLeft.y, topLeft.x + size, topLeft.y + size), shadowTexture);

        if (lightType == LIGHT_POINT)
        {
            // Adjust zoom now when shadow map size known, to counteract virtual cube edge issues
            view.shadowCamera.SetZoom((float)(size - 4) / (float)size);
            // All faces share the same shadow parameters. Calculate for each, as the first face may not be rendered
            view.shadowMatrix = PointShadowMatrix();
        }

        view.CheckCached(oldShadowMatrix, shadowRect != oldShadowRect);
    }
}

void Light::DisableShadowViews()
{
    shadowViewsFinalized = true;

    for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
        it->render = false;
}

void Light::FillData(LightData& data, const Matrix3x4& viewMatrix, const Matrix3x4& cameraWorldMatrix) const
{
    float cutoff = lightType == LIGHT_SPOT ? cosf(fov * 0.5f * M_DEGTORAD) : 0.0f;
    data.position = Vector4(viewMatrix * WorldPosition(), 1.0f);
    data.direction = Vector4(viewMatrix * Vector4(-WorldDirection(), 0.0f), 0.0f);
    data.attenuation = Vector4(1.0f / Max(range, M_EPSILON), cutoff, 1.0f / (1.0f - cutoff), 1.0f);
    data.color = EffectiveColor();
    if (shadowMap)
    {
        data.shadowParameters = ShadowParameters();
        // Point light shadow parameters do not depend on any face being rendered this frame. The spot light shadow matrix
        // transforms from view space
        data.shadowMatrix = lightType == LIGHT_POINT ? PointShadowMatrix() : shadowViews[0].shadowMatrix * cameraWorldMatrix;
    }
    else
        data.shadowParameters = Vector4::ONE; // No shadows
}

void Light::AllocateShadowRect()
{
    if (!shadowMap)
        return;

    int size = ShadowMapSize();

    // Directional light does not need to allocate, just use the whole texture
    if (lightType == LIGHT_DIRECTIONAL)
    {
        shadowRect = IntRect(0, 0, size * 2, size);
        return;
    }

    IntVector2 request(size, size);
    // Point light: reserve the 6 views in a 3x2 grid
    if (lightType == LIGHT_POINT)
    {
        request.x *= 3;
        request.y *= 2;
    }

    // If light already has its preferred shadow rect from the previous frame, try to reallocate it for shadow map caching
    if (request.x == shadowRect.Width() && request.y == shadowRect.Height() && shadowMap->Reallocate(shadowRect))
        return;

    // Else try to allocate new. Render unshadowed if retried allocations fail
    if (!shadowMap->Allocate(shadowRect, request))
    {
        shadowMap = nullptr;
        shadowTexture = nullptr;
        shadowRect = IntRect::ZERO;
        for (auto it = shadowViews.begin(); it != shadowViews.end(); ++it)
            it->Invalidate();
    }
}

Matrix4 Light::PointShadowMatrix() const
{
    int actualShadowMapSize = ActualShadowMapSize();
    Vector2 textureSize((float)shadowTexture->Width(), (float)shadowTexture->Height());
    float nearClip = range * PERSPECTIVE_SHADOW_NEARCLIP;
    float farClip = range;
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

void Light::SetLightTypeAttr(int type)
{
    if (type <= LIGHT_SPOT)
        SetLightType((LightType)type);
}

int Light::LightTypeAttr() const
{
    return (int)lightType;
}
