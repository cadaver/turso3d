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
    viewMask(DEFAULT_VIEWMASK),
    invisibleFrames(0),
    useOcclusion(false)
{
}

PlanarReflection::~PlanarReflection()
{
}

void PlanarReflection::Register()
{
    RegisterType<PlanarReflection>();
    CopyBaseAttributes<PlanarReflection, Logic>();
    RegisterMixedRefAttribute("reflectionMaterial", &PlanarReflection::ReflectionMaterialAttr, &PlanarReflection::SetReflectionMaterialAttr);
    RegisterAttribute("geometryIndex", &PlanarReflection::GeometryIndexAttr, &PlanarReflection::SetGeometryIndexAttr, DEFAULT_REFLECTION_GEOMETRY);
    RegisterRefAttribute("renderSize", &PlanarReflection::RenderSize, &PlanarReflection::SetRenderSize, DEFAULT_REFLECTION_RENDER_SIZE);
    RegisterRefAttribute("reflectionaxis", &PlanarReflection::ReflectionAxis, &PlanarReflection::SetReflectionAxis, DEFAULT_REFLECTION_AXIS);
    RegisterAttribute("viewMask", &PlanarReflection::ViewMask, &PlanarReflection::SetViewMask, DEFAULT_VIEWMASK);
    RegisterAttribute("farClip", &PlanarReflection::FarClip, &PlanarReflection::SetFarClip, 0.0f);
    RegisterAttribute("useOcclusion", &PlanarReflection::UseOcclusion, &PlanarReflection::SetUseOcclusion, false);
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

    // Use the view camera's projection, as the mirror shader samples the reflection texture with the view's screen space coordinates.
    // The reflection reverses triangle winding, so invert the cull mode
    reflectionCamera.CopyFrom(viewCamera);
    reflectionCamera.SetWorldTransform(worldReflectionPlane.ReflectionMatrix() * viewCamera->WorldTransform());
    reflectionCamera.SetFlipCullMode(!viewCamera->FlipCullMode());
    reflectionCamera.SetFarClip(farClip != 0.0f ? farClip : viewCamera->FarClip());
    reflectionCamera.SetViewMask(viewMask);
    // Clip everything behind the mirror plane
    reflectionCamera.SetClipPlane(worldReflectionPlane);

    // Calculate scissor rect for the reflection render in case it does not fill the entire screen
    Vector4 projectedBounds = drawable->WorldBounds().Transformed(viewCamera->ViewMatrix()).Projected(viewCamera->ProjectionMatrix(false));
    projectedBounds.x = Clamp(projectedBounds.x, -1.0f, 1.0f);
    projectedBounds.y = Clamp(projectedBounds.y, -1.0f, 1.0f);
    projectedBounds.z = Clamp(projectedBounds.z, -1.0f, 1.0f);
    projectedBounds.w = Clamp(projectedBounds.w, -1.0f, 1.0f);
    IntRect scissorRect(projectedBounds, renderSize);

    // Calculate reduced frustum from the scissor rect for the reflection view
    Frustum scissorFrustum = reflectionCamera.WorldFrustum();
    Matrix4 inverseViewProj = (viewCamera->ProjectionMatrix(false) * reflectionCamera.ViewMatrix()).Inverse();
    Vector3 vertices[8];
    vertices[0] = inverseViewProj * Vector3(projectedBounds.z, projectedBounds.w, 0.0f);
    vertices[1] = inverseViewProj * Vector3(projectedBounds.z, projectedBounds.y, 0.0f);
    vertices[2] = inverseViewProj * Vector3(projectedBounds.x, projectedBounds.y, 0.0f);
    vertices[3] = inverseViewProj * Vector3(projectedBounds.x, projectedBounds.w, 0.0f);
    vertices[4] = inverseViewProj * Vector3(projectedBounds.z, projectedBounds.w, 1.0f);
    vertices[5] = inverseViewProj * Vector3(projectedBounds.z, projectedBounds.y, 1.0f);
    vertices[6] = inverseViewProj * Vector3(projectedBounds.x, projectedBounds.y, 1.0f);
    vertices[7] = inverseViewProj * Vector3(projectedBounds.x, projectedBounds.w, 1.0f);
    // Leave the near and far planes alone
    scissorFrustum.planes[PLANE_LEFT].Define(vertices[6], vertices[7], vertices[3]);
    scissorFrustum.planes[PLANE_RIGHT].Define(vertices[4], vertices[5], vertices[1]);
    scissorFrustum.planes[PLANE_UP].Define(vertices[7], vertices[4], vertices[0]);
    scissorFrustum.planes[PLANE_DOWN].Define(vertices[1], vertices[5], vertices[6]);

    // Add and update the reflection view
    view->AddLinkedView(&reflectionCamera, &viewFbo, useOcclusion, scissorRect, &scissorFrustum);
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
