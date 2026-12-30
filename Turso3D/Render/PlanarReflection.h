// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Camera.h"
#include "../Gfx/FrameBuffer.h"
#include "../Math/IntVector2.h"
#include "../Scene/Logic.h"

class FrameBuffer;
class Material;
class Texture;

static const uint32_t DEFAULT_REFLECTION_GEOMETRY = 0;
static const IntVector2 DEFAULT_REFLECTION_RENDER_SIZE(512, 512);
static const Vector3 DEFAULT_REFLECTION_AXIS(0.0f, 0.0f, 1.0f);

/// Planar reflection component. Modifies the drawable component in the same node to show a reflection view that is re-rendered each frame the drawable is visible.
class PlanarReflection : public Logic
{
    OBJECT(TYPEID_PLANARREFLECTION, PlanarReflection);

public:
    PlanarReflection();
    ~PlanarReflection() override;

    static void Register();

    /// Set the reflection material, which should use the Reflection.glsl shader or similar. The material will be cloned to refer to the render texture. Default is Reflection.json.
    void SetReflectionMaterial(Material* material);
    /// Set the destination geometry index. It will clone the original material and switch the diffuse texture to the rendered view. The drawable needs to exist and have valid geometries first.
    void SetGeometryIndex(size_t index);
    /// Set the reflection texture render resolution.
    void SetRenderSize(const IntVector2& size);
    /// Set the reflection local axis. Default forward.
    void SetReflectionAxis(const Vector3& axis);
    /// Set bitmask of view layers to render. Drawables are rendered if their view layer bits intersect the mask. Default is all layers.
    void SetViewMask(uint16_t mask) { viewMask = mask; }
    /// Set the far clip of the reflection camera for optimization. Default 0 uses the main camera's far clip.
    void SetFarClip(float farClip);
    /// Set whether the reflection view should use occlusion culling. Default false.
    void SetUseOcclusion(bool enable) { useOcclusion = enable; }

    Material* ReflectionMaterial() const;
    size_t GeometryIndex() const { return geometryIndex; }
    const IntVector2& RenderSize() const { return renderSize; }
    const Vector3& ReflectionAxis() const { return reflectionAxis; }
    uint16_t ViewMask() const { return viewMask; }
    float FarClip() const { return farClip; }
    bool UseOcclusion() const { return useOcclusion;
    }
    void Init() override;
    void PostViewUpdate(View* view) override;

protected:
    void FreeGPU();
    void SetReflectionMaterialAttr(const ResourceRef& value);
    void SetGeometryIndexAttr(uint32_t value);
    ResourceRef ReflectionMaterialAttr() const;
    uint32_t GeometryIndexAttr() const;

    size_t geometryIndex;
    IntVector2 renderSize;
    Vector3 reflectionAxis;
    float farClip;
    uint16_t viewMask;
    uint8_t invisibleFrames;
    bool useOcclusion;

    RefPtr<Material> reflectionMaterial;
    RefPtr<Material> originalMaterial;
    RefPtr<Texture> colorTexture;
    RefPtr<Texture> depthTexture;
    FrameBuffer viewFbo;
    Camera reflectionCamera;
};
