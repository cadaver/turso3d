// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Drawable.h"
#include "../Resource/ResourceRef.h"

class Material;
class Model;

static const uint16_t DB_HASLODLEVELS = 0x4;
static const uint16_t DB_INSTANCED = 0x8;

/// Renders a non-animating model with possible LOD transitions.
class StaticModel : public Drawable
{
    OBJECT(TYPEID_STATICMODEL, StaticModel);

public:
    StaticModel();
    ~StaticModel() override;

    static void Register();

    /// Set instancing enabled. On by default. Disable to use the non-instanced shader and skip group batch processing, which can increase performance when there are many unique models in view.
    void SetInstanced(bool enable);
    /// Set model. Existing materials are preserved for the geometries that remain.
    virtual void SetModel(Model* model);
    /// Set material for all geometries. Null uses the default material.
    void SetMaterial(Material* material);
    /// Set material for one geometry. Null uses the default material.
    void SetMaterial(size_t index, Material* material);
    /// Set a simplified model to rasterize as an occluder instead of the render model's lowest LOD. Should be closed, lie inside the render model, and use the same local space. Needs CPU-side geometry data.
    void SetOccluderModel(Model* model);

    bool IsInstanced() const { return drawableBits & DB_INSTANCED; }
    Model* GetModel() const;
    Material* GetMaterial(size_t index) const;
    Model* GetOccluderModel() const;

    void PostTransformUpdate(uint32_t threadIndex) override;
    void PrepareRender(uint32_t threadIndex, MainBatchResult& dest, Camera* camera) override;
    void PrepareShadowRender(uint32_t threadIndex, BatchResult& dest, Camera* camera, Camera* shadowCamera) override;
    uint32_t AddOccluderBatches(std::vector<OccluderBatch>& dest) const override;
    const BoundingBox& LocalBounds() const override;
    void Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance) const override;

protected:
    void UpdateLod(float lodDistance);
    void SetModelAttr(const ResourceRef& value);
    void SetMaterialsAttr(const ResourceRefList& value);
    void SetOccluderModelAttr(const ResourceRef& value);
    ResourceRef ModelAttr() const;
    ResourceRefList MaterialsAttr() const;
    ResourceRef OccluderModelAttr() const;

    RefPtr<Model> model;
    RefPtr<Model> occluderModel;
    float lastLodDistance;
};
