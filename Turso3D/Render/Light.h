// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Batch.h"
#include "Camera.h"
#include "Drawable.h"
#include "../Base/Tasks.h"
#include "../Math/AreaAllocator.h"
#include "../Math/IntRect.h"

class FrameBuffer;
class Light;
class ShaderProgram;
class Texture;
struct CollectShadowBatchesTask;
struct ProcessDirLightCastersTask;

static const uint16_t DB_NONUNIFORM_FOCUS = 0x4;

enum LightType
{
    LIGHT_DIRECTIONAL = 0,
    LIGHT_POINT,
    LIGHT_SPOT
};

/// Stored light uniform data for lighting shaders.
struct LightData
{
    Vector4 position;
    Vector4 direction;
    Vector4 attenuation;
    Color color;
    Vector4 shadowParameters;
    Matrix4 shadowMatrix;
};

/// Collected data for shadow rendering.
struct ShadowView
{
    ShadowView();
    ~ShadowView();

    Light* light;
    Camera* mainCamera;
    IntRect viewport;
    Camera shadowCamera;
    Matrix4 shadowMatrix;
    /// Directional light only: rect in shadow texture UV coordinates (min xy, max xy) where the cascade can be sampled. Empty (min > max) if the cascade should not be sampled.
    Vector4 uvRect;
    float splitMinZ;
    float splitMaxZ;
    uint32_t lastNumDrawables;
    uint32_t lastRenderFrame;
    std::vector<Drawable*> drawables;
    BatchResult batchResult;
    bool render;
};

/// %Light drawable, can be a directional, point or spot light and optionally render shadows.
class Light : public Drawable
{
    OBJECT(TYPEID_LIGHT, Light);

    friend struct CollectShadowBatchesTask;
    friend struct ProcessDirLightCastersTask;

public:
    Light();

    static void Register();

    void SetLightType(LightType type);
    /// Set color.
    void SetColor(const Color& color);
    /// Set brightness multiplier. Zero makes the light early-out in view processing without calling PrepareRender().
    void SetBrightness(float brightness);
    /// Set range for point and spot lights.
    void SetRange(float range);
    /// Set spot light field of view in degrees.
    void SetFov(float fov);
    /// Set distance ratio of max distance where the light starts to fade away. Default 0.9.
    void SetFadeStart(float start);
    /// Set the shadow atlas allocation size as a ratio of the whole shadow atlas size. Default 0.25 (quarter size.) The allocation retries twice, halving each time, before falling back to unshadowed. Directional lights ignore this setting and always use the whole cascade texture.
    void SetShadowResolution(float resolution);
    /// Set start of shadow fade in terms of max shadow distance. Default 0.9.
    void SetShadowFadeStart(float start);
    /// Set directional light first cascade end distance.
    void SetShadowSplitDistance(float split);
    /// Set max distance from camera for rendering shadows. For directional lights, this is the far end of the cascades. 0 is unlimited for other light types.
    void SetShadowMaxDistance(float distance);
    /// Set how dark the shadows are. Default is 0 or fully dark.
    void SetShadowMaxStrength(float strength);
    /// Quantization step size in world units for directional light shadow map. Default 5 world units.
    void SetShadowQuantize(float quantize);
    /// Minimum view size for directional light shadow map to prevent overly sharp shadows. Default 10 world units.
    void SetShadowMinView(float minView);
    //// Set shadowcaster culling size in shadow map texels (based on the configured shadow map size.) Casters this size or smaller are not rendered. 0 disables.
    void SetShadowCullSize(float size);
    /// Set constant depth bias for shadow map rendering.
    void SetDepthBias(float bias);
    /// Set slope-scaled depth bias for shadow map rendering.
    void SetSlopeScaleBias(float bias);
    // Set nonuniform directional light shadow focus. Default is enabled; allows better shadow map use but causes more resolution jumps as focus changes.
    void SetNonuniformFocus(bool enabled);

    LightType GetLightType() const { return lightType; }
    const Color& GetColor() const { return color; }
    float Brightness() const { return brightness; }
    /// Return color multiplied by brightness and faded according to distance from camera. Only correct after PrepareRender().
    Color EffectiveColor() const;
    /// Only correct after PrepareRender() and when is in view.
    float Distance() const { return distance; }
    float Range() const { return range; }
    float Fov() const { return fov; }
    float FadeStart() const { return fadeStart; }
    float ShadowResolution() const { return shadowResolution; }
    /// Return directional light first cascade split and cascades' end distance from camera.
    Vector2 ShadowCascadeSplits() const;
    float ShadowFadeStart() const { return shadowFadeStart; }
    float ShadowSplitDistance() const { return shadowSplitDistance; }
    float ShadowMaxDistance() const { return shadowMaxDistance; }
    float ShadowMaxStrength() const { return shadowMaxStrength; }
    float ShadowQuantize() const { return shadowQuantize; }
    float ShadowMinView() const { return shadowMinView; }
    float ShadowCullSize() const { return shadowCullSize; }
    /// Return shadow strength after distance fade, where 1 is no shadow and 0 fully dark. Only correct after PrepareRender().
    float ShadowStrength() const;
    float DepthBias() const { return depthBias; }
    float SlopeScaleBias() const { return slopeScaleBias; }
    bool NonuniformFocus() const { return drawableBits & DB_NONUNIFORM_FOCUS; }
    /// Return the allocated rect in the shadow map texture. Zero if not allocated.
    IntRect ShadowRect() const { return shadowRect; }
    /// Return shadow parameters for shaders: half texel size (xy) and shadow strength (z).
    Vector4 ShadowParameters() const;
    std::vector<ShadowView>& ShadowViews() { return shadowViews; }
    Vector3 WorldPosition() const;
    Vector3 WorldDirection() const;
    /// Return spot light frustum in world space.
    Frustum WorldFrustum() const;
    /// Return point light range sphere in world space.
    Sphere WorldSphere() const;
    /// Return the preferred shadow map square dimension for one shadow view.
    int ShadowMapSize() const;
    /// Return which ShadowMap texture the light renders to.
    uint32_t ShadowTextureIndex() const;
    /// Return number of shadow views that are visible in main frustum and assumed to render. It will be corrected after FinalizeShadowViews().
    uint32_t NumActiveShadowViews() const;

    void PostTransformUpdate(uint32_t threadIndex) override;
    void PrepareRender(uint32_t threadIndex, MainBatchResult& result, Camera* camera) override;
    void Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance) const override;
    void RenderDebug(DebugRenderer* debug) const override;
    /// Set up shadow cameras for the main camera. Called by View.
    void SetupShadowViews(Camera* mainCamera, const BoundingBox* lastReceiverBounds);
    /// Allocate the shadow map rect, finalize shadow matrices and check whether shadow views need to be re-rendered. Called by View.
    void FinalizeShadowViews();
    /// Fill uniform data for lighting shaders. Position, direction and shadow matrix are transformed to view space, in which lighting is calculated.
    void FillData(LightData& data, const Matrix3x4& viewMatrix, const Matrix3x4& cameraWorldMatrix) const;

private:
    /// Return the size of one shadow view in the allocated shadow rect, which may be smaller than requested if the atlas was full.
    int ActualShadowMapSize() const { return lightType == LIGHT_POINT ? shadowRect.Height() / 2 : shadowRect.Height(); }
    void AllocateShadowRect();
    /// Return point light shadow parameters packed in a matrix for shaders. Requires an allocated shadow rect.
    Matrix4 PointShadowMatrix() const;
    /// Return directional light shadow view size along one axis from the size of the area to cover, including padding for texel snapping and filtering, and quantization.
    float DirShadowViewSize(float size, float texels) const;
    void SetLightTypeAttr(int type);
    int LightTypeAttr() const;

    LightType lightType;
    Color color;
    float brightness;
    float distance;
    float range;
    float fov;
    float fadeStart;
    float shadowResolution;
    float shadowFadeStart;
    float shadowSplitDistance;
    float shadowMaxDistance;
    float shadowMaxStrength;
    float shadowQuantize;
    float shadowMinView;
    float shadowCullSize;
    float depthBias;
    float slopeScaleBias;
    Vector4 shadowParameters;
    ShadowMap* shadowMap;
    Texture* shadowTexture;
    IntRect shadowRect;
    std::atomic<size_t> pendingDirLightTasks;

    std::vector<ShadowView> shadowViews;
    std::vector<AutoPtr<CollectShadowBatchesTask> > shadowTasks;
    std::vector<AutoPtr<ProcessDirLightCastersTask> > dirLightCasterTasks;
};
