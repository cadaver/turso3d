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

static const uint32_t SM_CASCADE = 0;
static const uint32_t SM_ATLAS = 1;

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
    /// Directional light only: XY rect in light rotated space (no translation) used for shadowcaster collection.
    Vector2 collectMin;
    Vector2 collectMax;
    float splitMinZ;
    float splitMaxZ;
    uint32_t lastNumDrawables;
    uint32_t lastRenderFrame;
    std::vector<Drawable*> drawables;
    BatchResult batchResult;
    bool render;
};

/// Shadow texture collection (one for directional light, another for the rest). Supply to View::Update() to enable shadow rendering.
class ShadowMap
{
public:
    ShadowMap();
    ~ShadowMap();

    /// Initialize with directional cascade size and atlas size for the rest of the shadowed lights. Format should be a depth format.
    void Init(int cascadeSize, int atlasSize, TextureFormat format);
    /// Clear the atlas allocations. Called by View each frame before shadow allocation.
    void Reset();
    /// Render a debug view of the shadow textures to a viewport in the current framebuffer. The viewport's width should be 3x the height (2 cascades, 1 atlas.)
    void RenderDebug(const IntRect& viewport);

    bool IsInitialized() const;

    AutoPtr<FrameBuffer> buffers[2];
    AutoPtr<Texture> textures[2];
    AreaAllocator allocators[2];
    RefPtr<ShaderProgram> debugProgram;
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
    /// Set color. Values above 1 can be used for higher intensity.
    void SetColor(const Color& color);
    /// Set range for point and spot lights.
    void SetRange(float range);
    /// Set spot light field of view in degrees.
    void SetFov(float fov);
    /// Set distance ratio of max distance where the light starts to fade away. Default 0.9.
    void SetFadeStart(float start);
    /// Set the initial shadow map size to try to allocate. If the atlas is full, two halved allocations are attempted before falling back to unshadowed.
    void SetShadowMapSize(int size);
    /// Set start of shadow fade in terms of max shadow distance. Default 0.9.
    void SetShadowFadeStart(float start);
    /// Set directional light cascade split ratio in terms of max shadow distance.
    void SetShadowCascadeSplit(float split);
    /// Set max distance from camera for rendering shadows. For directional lights, this is the far end of the cascades. 0 is unlimited for other light types.
    void SetShadowMaxDistance(float distance);
    /// Set how dark the shadows are. Default is 0 or fully dark.
    void SetShadowMaxStrength(float strength);
    /// Quantization step size for directional light shadow map.
    void SetShadowQuantize(float quantize);
    /// Minimum view size for directional light shadow map to prevent overly sharp shadows. Default 10 world units.
    void SetShadowMinView(float minView);
    /// Set shadowcaster culling size in shadow map texels (based on the configured shadow map size.) Casters this size or smaller are not rendered. 0 disables.
    void SetShadowCullSize(float size);
    /// Set constant depth bias for shadow map rendering.
    void SetDepthBias(float bias);
    /// Set slope-scaled depth bias for shadow map rendering.
    void SetSlopeScaleBias(float bias);

    LightType GetLightType() const { return lightType; }
    const Color& GetColor() const { return color; }
    /// Return color faded according to distance from camera. Only correct after PrepareRender().
    Color EffectiveColor() const;
    /// Only correct after PrepareRender() and when is in view.
    float Distance() const { return distance; }
    float Range() const { return range; }
    float Fov() const { return fov; }
    float FadeStart() const { return fadeStart; }
    int ShadowMapSize() const { return shadowMapSize; }
    /// Return directional light cascade split distances from camera.
    Vector2 ShadowCascadeSplits() const;
    float ShadowFadeStart() const { return shadowFadeStart; }
    float ShadowCascadeSplit() const { return shadowCascadeSplit; }
    float ShadowMaxDistance() const { return shadowMaxDistance; }
    float ShadowMaxStrength() const { return shadowMaxStrength; }
    float ShadowQuantize() const { return shadowQuantize; }
    float ShadowMinView() const { return shadowMinView; }
    float ShadowCullSize() const { return shadowCullSize; }
    /// Return shadow strength after distance fade, where 1 is no shadow and 0 fully dark. Only correct after PrepareRender().
    float ShadowStrength() const;
    float DepthBias() const { return depthBias; }
    float SlopeScaleBias() const { return slopeScaleBias; }
    /// Return the shadow map area to request, including all cascades or cube faces.
    IntVector2 TotalShadowMapSize() const;
    /// Return the size of one shadow view in the allocated shadow rect, which may be smaller than requested if the atlas was full.
    int ActualShadowMapSize() const { return lightType == LIGHT_POINT ? shadowRect.Height() / 2 : shadowRect.Height(); }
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
    /// Return which ShadowMap texture the light renders to.
    uint32_t ShadowTextureIndex() const { return lightType == LIGHT_DIRECTIONAL ? SM_CASCADE : SM_ATLAS; }

    void PostTransformUpdate(uint32_t threadIndex) override;
    void PrepareRender(uint32_t threadIndex, MainBatchResult& result, Camera* camera) override;
    void Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance) const override;
    void RenderDebug(DebugRenderer* debug) const override;
    /// Set up shadow cameras for the main camera. Called by View.
    void SetupShadowViews(Camera* mainCamera, const BoundingBox& lastCombinedBounds);
    /// Allocate the shadow map rect, finalize shadow matrices and check whether shadow views need to be re-rendered. Called by View.
    void FinalizeShadowViews();
    /// Fill uniform data for lighting shaders.
    void FillData(LightData& data) const;

private:
    void AllocateShadowRect();
    /// Return point light shadow parameters packed in a matrix for shaders. Requires an allocated shadow rect.
    Matrix4 PointShadowMatrix() const;
    /// Return directional light shadow view size along one axis from the size of the area to cover, including padding for texel snapping and filtering, and quantization.
    float DirShadowViewSize(float size, float texels) const;
    void SetLightTypeAttr(int type);
    int LightTypeAttr() const;

    LightType lightType;
    Color color;
    float distance;
    float range;
    float fov;
    float fadeStart;
    int shadowMapSize;
    float shadowFadeStart;
    float shadowCascadeSplit;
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
