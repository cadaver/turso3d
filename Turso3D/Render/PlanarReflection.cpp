// For conditions of distribution and use, see copyright notice in License.txt

#include "Material.h"
#include "Model.h"
#include "PlanarReflection.h"
#include "StaticModel.h"
#include "View.h"
#include "../Gfx/FrameBuffer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Texture.h"
#include "../Resource/Cache.h"
#include "../Scene/Node.h"

static const uint32_t MAX_INVISIBLE_FRAMES = 16;

PlanarReflection::PlanarReflection() :
    reflectionMaterial(Cache::Load<Material>("Reflection.json")),
    geometryIndex(DEFAULT_REFLECTION_GEOMETRY),
    renderSize(DEFAULT_REFLECTION_RENDER_SIZE),
    farClip(0.0f), // Use main camera far clip by default
    invisibleFrames(0)
{
}

PlanarReflection::~PlanarReflection()
{
}

void PlanarReflection::Register()
{
    RegisterType<PlanarReflection>();
    RegisterMixedRefAttribute("reflectionMaterial", &PlanarReflection::ReflectionMaterialAttr, &PlanarReflection::SetReflectionMaterialAttr);
    RegisterAttribute("geometryIndex", &PlanarReflection::GeometryIndexAttr, &PlanarReflection::SetGeometryIndexAttr, DEFAULT_REFLECTION_GEOMETRY);
    RegisterRefAttribute("renderSize", &PlanarReflection::RenderSize, &PlanarReflection::SetRenderSize, DEFAULT_REFLECTION_RENDER_SIZE);
    RegisterRefAttribute("reflectionaxis", &PlanarReflection::ReflectionAxis, &PlanarReflection::SetReflectionAxis, DEFAULT_REFLECTION_AXIS);
    RegisterAttribute("viewMask", &PlanarReflection::ViewMask, &PlanarReflection::SetViewMask, DEFAULT_VIEWMASK);
    RegisterAttribute("farClip", &PlanarReflection::FarClip, &PlanarReflection::SetFarClip, 0.0f);
}

void PlanarReflection::SetReflectionMaterial(Material* material)
{
    if (material)
    {
        reflectionMaterial = material;
        // Reassign same geometry index to reapply the material
        SetGeometryIndex(geometryIndex);
    }
}

void PlanarReflection::SetGeometryIndex(size_t index)
{
    Drawable* drawable = GetNode()->GetComponent<Drawable>();
    if (!drawable || !reflectionMaterial)
        return;

    SmallArray<SourceBatch, 1>& batches = drawable->Batches();
    if (index >= batches.Size())
        return;

    if (geometryIndex < batches.Size())
        batches[geometryIndex].material = originalMaterial;

    geometryIndex = index;
    SourceBatch& targetBatch = batches[index];

    originalMaterial = targetBatch.material;
    targetBatch.material = reflectionMaterial->Clone();
    if (originalMaterial)
        targetBatch.material->SetName(originalMaterial->Name()); // Use same name for correct serialization; the reflection clone material will be reapplied on load
    targetBatch.material->SetTexture(0, colorTexture);
}

void PlanarReflection::SetRenderSize(const IntVector2& size)
{
    if (size.x >= 0 && size.y >= 0)
        renderSize = size;
}

void PlanarReflection::SetReflectionAxis(const Vector3& axis)
{
    reflectionAxis = axis.Normalized();
}

void PlanarReflection::SetFarClip(float farClip_)
{
    farClip = Max(farClip_, 0.0f);
}

Material* PlanarReflection::ReflectionMaterial() const
{
    return reflectionMaterial;
}

void PlanarReflection::Init()
{
    colorTexture = Texture::Allocate();
    depthTexture = Texture::Allocate();

    SetUpdateMode(UPDATE_VIEW_POST);
    // Apply material (by reassigning the geometry index again), on scene load the drawable should already exist
    SetGeometryIndex(geometryIndex);
}

void PlanarReflection::PostViewUpdate(View* view)
{
    Drawable* drawable = GetNode()->GetComponent<Drawable>();
    if (!drawable)
        return;

    // Only render the reflection when the node's drawable was found visible in the main view. Free textures / framebuffer when not visible
    if (!drawable->IsVisibleThisFrame())
    {
        if (invisibleFrames < MAX_INVISIBLE_FRAMES)
        {
            ++invisibleFrames;
            if (invisibleFrames == MAX_INVISIBLE_FRAMES)
                FreeGPU();
        }
        return;
    }

    invisibleFrames = 0;

    // Resize textures as needed
    if (colorTexture->Size2D() != renderSize)
    {
        colorTexture->Define(TEX_2D, renderSize, FMT_RGBA8);
        colorTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
        depthTexture->Define(TEX_2D, renderSize, FMT_D32);
        depthTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
        viewFbo.Define(colorTexture, depthTexture);
    }

    const Matrix3x4& worldTransform = drawable->WorldTransform();
    Camera* viewCamera = view->GetCamera();

    // Place the reflection plane on the drawable's surface along the reflection axis instead of the node origin, so that
    // for example a thin scaled box reflects from its face.
    const BoundingBox& localBounds = drawable->LocalBounds();
    float localDistance = localBounds.IsDefined() ? reflectionAxis.DotProduct(localBounds.Center()) + reflectionAxis.AbsDotProduct(localBounds.HalfSize()) : 0.0f;
    
    Vector3 worldPoint = worldTransform * (reflectionAxis * localDistance);
    Vector3 worldNormal = (worldTransform * Vector4(reflectionAxis, 0.0f)).Normalized();
    Plane worldReflectionPlane(worldNormal, worldPoint);

    // If the view camera is behind the mirror plane, the reflective side is not visible
    if (worldReflectionPlane.Distance(viewCamera->WorldPosition()) <= 0.0f)
        return;

    reflectionCamera.SetWorldTransform(worldReflectionPlane.ReflectionMatrix() * viewCamera->WorldTransform());
    // Use the view camera's projection, as the mirror shader samples the reflection texture with the view's screen space coordinates.
    // The reflection reverses triangle winding, so invert the cull mode
    reflectionCamera.SetFlipVertical(viewCamera->FlipVertical());
    reflectionCamera.SetFlipCullMode(!viewCamera->FlipCullMode());
    reflectionCamera.SetOrthographic(viewCamera->IsOrthographic());
    reflectionCamera.SetNearClip(viewCamera->NearClip());
    reflectionCamera.SetFarClip(farClip != 0.0f ? farClip : viewCamera->FarClip());
    reflectionCamera.SetFov(viewCamera->Fov());
    reflectionCamera.SetOrthoSize(viewCamera->OrthoSize());
    reflectionCamera.SetAspectRatio(viewCamera->AspectRatio());
    reflectionCamera.SetZoom(viewCamera->Zoom());
    reflectionCamera.SetLodBias(viewCamera->LodBias());
    reflectionCamera.SetViewMask(viewCamera->ViewMask());
    // Clip everything behind the mirror plane
    reflectionCamera.SetClipPlane(worldReflectionPlane);
    reflectionCamera.SetUseClipPlane(true);

    // Add and update the reflection view
    view->AddLinkedView(&reflectionCamera, &viewFbo);
}

void PlanarReflection::FreeGPU()
{
    colorTexture->FreeGPU();
    depthTexture->FreeGPU();
    viewFbo.FreeGPU();
}

void PlanarReflection::SetReflectionMaterialAttr(const ResourceRef& value)
{
    SetReflectionMaterial(Cache::Load<Material>(value.name));
}

ResourceRef PlanarReflection::ReflectionMaterialAttr() const
{
    return ResourceRef(Material::TypeIdStatic(), ResourceName(ReflectionMaterial()));
}

void PlanarReflection::SetGeometryIndexAttr(uint32_t value)
{
    SetGeometryIndex(value);
}

uint32_t PlanarReflection::GeometryIndexAttr() const
{
    return (uint32_t)geometryIndex;
}
