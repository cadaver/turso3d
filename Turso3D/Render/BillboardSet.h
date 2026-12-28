// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Drawable.h"
#include "Geometry.h"
#include "../Math/Color.h"
#include "../Math/Vector2.h"
#include "../Math/Vector4.h"
#include "../Resource/ResourceRef.h"

class IndexBuffer;
class VertexBuffer;
class Material;
struct Geometry;

static const uint16_t DB_WORLDSPACE = 0x4;
static const uint16_t DB_SORTDISTANCE = 0x8;
static const uint16_t DB_BILLBOARDSTEMPORARY = 0x10;
static const uint16_t DB_HASNEWDATA = 0x20;

/// Definition of one billboard.
struct Billboard
{
    Billboard() :
        position(Vector3::ZERO),
        size(Vector2::ONE),
        uv(0.0f, 0.0f, 1.0f, 1.0f),
        color(Color::WHITE),
        rotation(0.0f),
        enabled(false)
    {
    }

    Vector3 position;
    Vector2 size;
    /// Texture coordinates as left, top, right, bottom.
    Vector4 uv;
    Color color;
    /// Rotation in degrees around the view axis.
    float rotation;
    bool enabled;
};

/// %Billboard data in vertex buffer format.
struct BillboardVertex
{
    Vector3 position;
    uint32_t color;
    Vector2 texCoord;
    Vector2 corner;
};

/// Collection of camera-facing billboards in either local or world space. Does not render shadows.
class BillboardSet : public Drawable
{
    OBJECT(TYPEID_BILLBOARDSET, BillboardSet);

public:
    BillboardSet();

    static void Register();

    /// Set number of billboards. New billboards are disabled by default. Call Update() after modifying billboards.
    void SetNumBillboards(uint32_t num);
    void SetMaterial(Material* material);
    /// Set whether billboard positions are in world space instead of the node's local space. Does not convert existing positions.
    void SetWorldSpace(bool enable);
    /// Set whether to sort billboards back to front by distance from camera, for correct alpha blending.
    void SetSortDistance(bool enable) { SetDrawableBit(DB_SORTDISTANCE, enable); }
    /// If set, billboards will not be serialized to save scene size. Used by ParticleEmitter, which always recreates the billboards
    void SetBillboardsTemporary(bool enable) { SetDrawableBit(DB_BILLBOARDSTEMPORARY, enable); }
    /// Rebuild the CPU-side vertex data and local bounds from the billboards, and mark the scene node dirty for a bounding box update. Safe to call from worker threads, provided that only one call is made per one BillboardSet.
    void Update();

    uint32_t NumBillboards() const { return (uint32_t)billboards.size(); }
    std::vector<Billboard>& Billboards() { return billboards; }
    Billboard* GetBillboard(size_t index) { return index < billboards.size() ? &billboards[index] : nullptr; }
    Material* GetMaterial() const;
    bool IsWorldSpace() const { return drawableBits & DB_WORLDSPACE; }
    bool SortDistance() const { return drawableBits & DB_SORTDISTANCE; }
    bool BillboardsTemporary() const { return drawableBits & DB_BILLBOARDSTEMPORARY; }

    void PostTransformUpdate(uint32_t threadIndex) override;
    void PrepareRender(uint32_t threadIndex, MainBatchResult& result, Camera* camera) override;

    /// Write the vertices of the enabled billboards with positions in world space and return the vertex count. Called during batch sorting.
    uint32_t WriteVertices(BillboardVertex* dest) const;

    /// Return the vertex buffer shared by all billboard sets, filled each frame.
    static VertexBuffer* GetVertexBuffer();
    /// Return the index buffer shared by all billboard sets.
    static IndexBuffer* GetIndexBuffer();
    /// Upload the frame's billboard vertices of all billboard sets to the shared vertex buffer, and grow the index buffer if necessary. Called by PerObjectData.
    static void UploadVertices(const BillboardVertex* vertices, size_t numVertices);

private:
    void UpdateInternal(bool fromPrepare);
    void SetMaterialAttr(const ResourceRef& value);
    ResourceRef MaterialAttr() const;
    void SetBillboardsAttr(const JSONValue& value);
    JSONValue BillboardsAttr() const;
    void SetLastCameraOffset(const Vector3& value) { lastCameraOffset = value; }
    const Vector3& LastCameraOffset() const { return lastCameraOffset; }

    std::vector<Billboard> billboards;
    std::vector<BillboardVertex> vertexData;
    uint32_t numVertices;
    BoundingBox bounds;
    Geometry geometry;
    std::vector<uint32_t> sortOrder;
    Vector3 lastCameraOffset;
};
