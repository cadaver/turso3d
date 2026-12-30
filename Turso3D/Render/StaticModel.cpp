// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "Camera.h"
#include "Geometry.h"
#include "Material.h"
#include "Model.h"
#include "Octree.h"
#include "StaticModel.h"
#include "../Gfx/Gfx.h"
#include "../Resource/Cache.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>

static const float LOD_DISTANCE_THRESHOLD = 0.1f;

StaticModel::StaticModel() :
    lastLodDistance(0.0f)
{
    SetDrawableBit(DB_INSTANCED, true);
}

StaticModel::~StaticModel()
{
}

void StaticModel::Register()
{
    RegisterType<StaticModel>();
    CopyBaseAttributes<StaticModel, Drawable>();
    RegisterAttribute("instanced", &StaticModel::IsInstanced, &StaticModel::SetInstanced, true);
    // Occluder is defined in Drawable, but exclude e.g. AnimatedModel and BillboardSet as they do not work well as occluders. When for example terrain is implemented, occluder attribute can be registered for it
    RegisterAttribute<StaticModel, bool>("occluder", &StaticModel::IsOccluder, &StaticModel::SetOccluder, false);
    RegisterMixedRefAttribute("model", &StaticModel::ModelAttr, &StaticModel::SetModelAttr);
    RegisterMixedRefAttribute("materials", &StaticModel::MaterialsAttr, &StaticModel::SetMaterialsAttr);
    RegisterMixedRefAttribute("occluderModel", &StaticModel::OccluderModelAttr, &StaticModel::SetOccluderModelAttr);
}

void StaticModel::SetOccluderModel(Model* model_)
{
    occluderModel = model_;
}

Model* StaticModel::GetOccluderModel() const
{
    return occluderModel;
}

void StaticModel::SetInstanced(bool enable)
{
    SetDrawableBit(DB_INSTANCED, enable);
}

void StaticModel::SetModel(Model* model_)
{
    ZoneScoped;

    SetDrawableBit(DB_HASLODLEVELS, false);

    // Resize resets the batches, so store existing materials first to preserve them
    std::vector<RefPtr<Material> > oldMaterials(batches.Size());
    for (uint32_t i = 0; i < batches.Size(); ++i)
        oldMaterials[i] = batches[i].material;

    model = model_;
    batches.Resize(model ? (uint32_t)model->NumGeometries() : 0);

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        batches[i].geometry = model->GetGeometry(i, 0);
        batches[i].material = i < oldMaterials.size() && oldMaterials[i] ? oldMaterials[i].Get() : Material::DefaultMaterial();

        if (model->LodGeometries(i).size() > 1)
            SetDrawableBit(DB_HASLODLEVELS, true);
    }

    // Model starts at highest LOD when set
    lastLodDistance = 0.0f;

    // Trigger bounding box update
    GetNode()->MarkDirty();
}

void StaticModel::SetMaterial(Material* material)
{
    if (!material)
        material = Material::DefaultMaterial();

    for (uint32_t i = 0; i < batches.Size(); ++i)
        batches[i].material = material;
}

void StaticModel::SetMaterial(size_t index, Material* material)
{
    if (index < batches.Size())
        batches[index].material = material ? material : Material::DefaultMaterial();
}

Model* StaticModel::GetModel() const
{
    return model;
}

Material* StaticModel::GetMaterial(size_t index) const
{
    return index < batches.Size() ? batches[index].material.Get() : nullptr;
}

void StaticModel::PostTransformUpdate(uint32_t threadIndex)
{
    const Matrix3x4& worldTransform = scene->worldTransforms[id];
    BoundingBox& worldBounds = scene->worldBounds[id];

    if (model)
        worldBounds = model->Bounds().Transformed(worldTransform);
    else
        worldBounds.Define(worldTransform.Translation());

    // Reinsert if no longer fits the octant, otherwise update the octant content bounds
    scene->GetOctree()->QueueUpdate(threadIndex, this);
}

void StaticModel::PrepareRender(uint32_t /*threadIndex*/, MainBatchResult& result, Camera* camera)
{
    const Matrix3x4& worldTransform = scene->worldTransforms[id];
    const BoundingBox& worldBounds = scene->worldBounds[id];

    float distance = (worldBounds.Center() - camera->WorldPosition()).Length();
    if (maxDistance > 0.0f && distance > maxDistance)
        return;

    result.MergeReceiverBounds(worldBounds);

    if (drawableBits & DB_HASLODLEVELS)
        UpdateLod(camera->LodDistance(distance, worldTransform.ScaleFactor()));

    scene->lastVisible[id] = Gfx::CurrentFrame();

    // In case the model is a large unique piece of scenery, approximate the render far extent by adding half of the bounding box size.
    // This makes small and animating objects render in front more reliably to reduce overdraw
    if (!(drawableBits & DB_INSTANCED))
        distance += worldBounds.Size().Length() * 0.5f;

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        Material* material = batches[i].material;
        Pass* opaquePass = material->GetPass(PASS_OPAQUE);

        if (opaquePass)
        {
            if (drawableBits & DB_INSTANCED)
                result.AddStaticGroupBatch(result.FindStaticGroup(opaquePass, batches[i].geometry), &worldTransform, distance / camera->FarClip());
            else
            {
                Batch batch;
                batch.programBits = SP_STATIC;
                batch.pass = opaquePass;
                batch.geometry = batches[i].geometry;
                batch.transform = &worldTransform;
                batch.CalculateSortKey(material->SortGroup(), distance / camera->FarClip());
                result.AddOpaqueBatch(batch);
            }
        }
        else
        {
            Pass* alphaPass = material->GetPass(PASS_ALPHA);
            if (alphaPass)
            {
                Batch batch;
                batch.programBits = SP_STATIC;
                batch.pass = alphaPass;
                batch.geometry = batches[i].geometry;
                batch.transform = &worldTransform;
                batch.distance = distance;
                result.AddAlphaBatch(batch);
            }
        }
    }
}

void StaticModel::PrepareShadowRender(uint32_t /*threadIndex*/, BatchResult& result, Camera* camera, Camera* shadowCamera)
{
    const Matrix3x4& worldTransform = scene->worldTransforms[id];

    // Max. distance is not checked. Instead small caster culling is done separately by the light
    Vector3 center = scene->worldBounds[id].Center();

    // Note: camera passed in is the main view camera (also reflection views pass in the main camera instead of their own.)
    // Main view and shadow maps need to agree on the LOD level to prevent rendering artifacts
    if (drawableBits & DB_HASLODLEVELS)
        UpdateLod(camera->LodDistance((center - camera->WorldPosition()).Length(), worldTransform.ScaleFactor()));

    // Sort by distance to the light instead
    float sortDistance = result.SortDistance(center);

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        Material* material = batches[i].material;
        Pass* opaquePass = material->GetPass(PASS_SHADOW);
        if (!opaquePass)
            continue;

        if (drawableBits & DB_INSTANCED)
            result.AddStaticGroupBatch(result.FindStaticGroup(opaquePass, batches[i].geometry), &worldTransform, Min(sortDistance / shadowCamera->FarClip(), 1.0f));
        else
        {
            Batch batch;
            batch.programBits = SP_STATIC;
            batch.pass = opaquePass;
            batch.geometry = batches[i].geometry;
            batch.transform = &worldTransform;
            batch.CalculateSortKey(material->SortGroup(), sortDistance / shadowCamera->FarClip());
            result.AddOpaqueBatch(batch);
        }
    }
}

uint32_t StaticModel::AddOccluderBatches(std::vector<OccluderBatch>& dest) const
{
    if (!model)
        return 0;

    const Matrix3x4* transform = &scene->worldTransforms[id];
    uint32_t numTriangles = 0;

    // Use the dedicated occluder model if set: all its geometries, lowest LOD
    if (occluderModel)
    {
        for (size_t i = 0; i < occluderModel->NumGeometries(); ++i)
        {
            const std::vector<RefPtr<Geometry> >& lodGeometries = occluderModel->LodGeometries(i);
            const Geometry* geometry = lodGeometries.size() ? lodGeometries.back().Get() : nullptr;
            if (!geometry || !geometry->cpuPositionData)
                continue;

            OccluderBatch batch;
            batch.transform = transform;
            batch.geometry = geometry;
            batch.cullMode = CULL_BACK;
            dest.push_back(batch);
            numTriangles += (uint32_t)(geometry->drawCount / 3);
        }

        return numTriangles;
    }

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        // Only opaque geometry may occlude
        Material* material = batches[i].material;
        if (!material || !material->GetPass(PASS_OPAQUE))
            continue;

        // Use the lowest LOD level for speed
        const std::vector<RefPtr<Geometry> >& lodGeometries = model->LodGeometries(i);
        const Geometry* geometry = lodGeometries.size() ? lodGeometries.back().Get() : batches[i].geometry;
        if (!geometry || !geometry->cpuPositionData)
            continue;

        OccluderBatch batch;
        batch.transform = transform;
        batch.geometry = geometry;
        batch.cullMode = material->GetCullMode();
        dest.push_back(batch);
        numTriangles += (uint32_t)(geometry->drawCount / 3);
    }

    return numTriangles;
}

const BoundingBox& StaticModel::LocalBounds() const
{
    return model ? model->Bounds() : Drawable::LocalBounds();
}

void StaticModel::Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance_) const
{
    if (ray.HitDistance(scene->worldBounds[id]) < maxDistance_)
    {
        RaycastResult res;
        res.distance = M_MAX_FLOAT;

        // Perform model raycast in its local space
        const Matrix3x4& transform = WorldTransform();
        Ray localRay = ray.Transformed(transform.Inverse());

        for (uint32_t i = 0; i < batches.Size(); ++i)
        {
            Geometry* geom = batches[i].geometry;
            float localDistance = geom->HitDistance(localRay, &res.normal);

            if (localDistance < M_MAX_FLOAT)
            {
                // If has a hit, transform it back to world space
                Vector3 hitPosition = transform * (localRay.origin + localDistance * localRay.direction);
                float hitDistance = (hitPosition - ray.origin).Length();

                if (hitDistance < maxDistance_ && hitDistance < res.distance)
                {
                    res.position = hitPosition;
                    res.normal = (transform * Vector4(res.normal, 0.0f)).Normalized();
                    res.distance = hitDistance;
                    res.drawable = const_cast<StaticModel*>(this);
                    res.subObject = i;
                }
            }
        }

        if (res.distance < maxDistance_)
            dest.push_back(res);
    }
}

void StaticModel::UpdateLod(float lodDistance)
{
    if (Abs(lodDistance - lastLodDistance) < LOD_DISTANCE_THRESHOLD)
        return;

    lastLodDistance = lodDistance;

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        auto& lodGeometries = model->LodGeometries(i);

        if (lodGeometries.size() > 1)
        {
            size_t j;
            for (j = 1; j < lodGeometries.size(); ++j)
            {
                if (lodDistance <= lodGeometries[j]->lodDistance)
                    break;
            }
            if (batches[i].geometry != lodGeometries[j - 1])
            {
                batches[i].geometry = lodGeometries[j - 1];
                // If LOD changes, mark node changed for shadow map caching
                scene->localTransforms[id].lastUpdateFrame = Gfx::CurrentFrame();
            }
        }
    }
}

void StaticModel::SetModelAttr(const ResourceRef& value)
{
    SetModel(Cache::Load<Model>(value.name));
}

void StaticModel::SetMaterialsAttr(const ResourceRefList& value)
{
    for (size_t i = 0; i < value.names.size(); ++i)
        SetMaterial(i, Cache::Load<Material>(value.names[i]));
}

void StaticModel::SetOccluderModelAttr(const ResourceRef& value)
{
    SetOccluderModel(value.name.length() ? Cache::Load<Model>(value.name) : nullptr);
}

ResourceRef StaticModel::ModelAttr() const
{
    return ResourceRef(Model::TypeIdStatic(), ResourceName(model));
}

ResourceRef StaticModel::OccluderModelAttr() const
{
    return ResourceRef(Model::TypeIdStatic(), ResourceName(occluderModel));
}

ResourceRefList StaticModel::MaterialsAttr() const
{
    ResourceRefList ret(Material::TypeIdStatic());

    for (size_t i = 0; i < batches.Size(); ++i)
        ret.names.push_back(ResourceName(batches[i].material));

    return ret;
}
