// For conditions of distribution and use, see copyright notice in License.txt

#include "Batch.h"
#include "BillboardSet.h"
#include "Camera.h"
#include "Geometry.h"
#include "Material.h"
#include "Octree.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../Resource/Cache.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>
#include <algorithm>
#include <cstring>

static RefPtr<VertexBuffer> vertexBuffer;
static RefPtr<IndexBuffer> indexBuffer;

BillboardSet::BillboardSet() :
    numVertices(0),
    lastCameraOffset(Vector3::ZERO)
{
    batches.Resize(1);
    batches[0].geometry = &geometry;
    batches[0].material = Material::DefaultMaterial();

    geometry.vertexBuffer = GetVertexBuffer();
    geometry.indexBuffer = GetIndexBuffer();
}

void BillboardSet::Register()
{
    RegisterType<BillboardSet>();
    CopyBaseAttributes<BillboardSet, Drawable>();
    RegisterMixedRefAttribute("material", &BillboardSet::MaterialAttr, &BillboardSet::SetMaterialAttr);
    RegisterAttribute("worldSpace", &BillboardSet::IsWorldSpace, &BillboardSet::SetWorldSpace, false);
    RegisterAttribute("sortDistance", &BillboardSet::SortDistance, &BillboardSet::SetSortDistance, false);
    RegisterAttribute("billboardsTemporary", &BillboardSet::BillboardsTemporary, &BillboardSet::SetBillboardsTemporary, false);
    RegisterMixedRefAttribute("billboards", &BillboardSet::BillboardsAttr, &BillboardSet::SetBillboardsAttr);
    RegisterRefAttribute("lastCameraOffset", &BillboardSet::LastCameraOffset, &BillboardSet::SetLastCameraOffset, Vector3::ZERO)->SetHidden(true);
}

void BillboardSet::SetNumBillboards(uint32_t num)
{
    ZoneScoped;

    if (num == (uint32_t)billboards.size())
        return;

    billboards.resize(num);
    vertexData.resize(num * 4);

    numVertices = 0;
    geometry.drawStart = 0;
    geometry.drawCount = 0;
    bounds.Undefine();

    Update();
}

void BillboardSet::SetMaterial(Material* material)
{
    batches[0].material = material ? material : Material::DefaultMaterial();
}

void BillboardSet::SetWorldSpace(bool enable)
{
    if (IsWorldSpace() == enable)
        return;

    SetDrawableBit(DB_WORLDSPACE, enable);
    // Positions are in a different space now, so bounds need recalculation. Note: does not rebuild vertex data, the user is expected to set new billboard positions and call Update().
    if (scene)
        GetNode()->MarkDirty();
}

Material* BillboardSet::GetMaterial() const
{
    return batches[0].material;
}

void BillboardSet::Update()
{
    ZoneScoped;

    UpdateInternal(false);
}

void BillboardSet::UpdateInternal(bool fromPrepare)
{
    size_t enabledBillboards = 0;
    for (size_t i = 0; i < billboards.size(); ++i)
    {
        if (billboards[i].enabled)
            ++enabledBillboards;
    }

    // Check if the current sort order includes an illegal or disabled billboard, in that case rewrite the order
    bool sortOrderIllegal = sortOrder.size() != enabledBillboards;
    if (!sortOrderIllegal)
    {
        for (auto it = sortOrder.begin(); it != sortOrder.end(); ++it)
        {
            if (*it >= billboards.size() || !billboards[*it].enabled)
            {
                sortOrderIllegal = true;
                break;
            }
        }
    }

    if (sortOrderIllegal)
    {
        sortOrder.resize(enabledBillboards);
        uint32_t destIdx = 0;

        for (size_t i = 0; i < billboards.size(); ++i)
        {
            if (billboards[i].enabled)
                sortOrder[destIdx++] = (uint32_t)i;
        }
    }

    if (drawableBits & DB_SORTDISTANCE)
    {
        // Check if sort would change nothing and early-out
        if (fromPrepare && !sortOrderIllegal)
        {
            if (std::is_sorted(sortOrder.begin(), sortOrder.end(), [&](uint32_t a, uint32_t b)
                {
                    float distA = (billboards[a].position - lastCameraOffset).LengthSquared();
                    float distB = (billboards[b].position - lastCameraOffset).LengthSquared();
                    return distA > distB;
                }
            ))
                return;
        }

        std::sort(sortOrder.begin(), sortOrder.end(), [&](uint32_t a, uint32_t b)
            {
                float distA = (billboards[a].position - lastCameraOffset).LengthSquared();
                float distB = (billboards[b].position - lastCameraOffset).LengthSquared();
                return distA > distB;
            }
        );
    }
   
    bounds.Undefine();
    uint32_t count = 0;

    for (auto it = sortOrder.begin(); it != sortOrder.end(); ++it)
    {
        const Billboard& bb = billboards[*it];
        BillboardVertex* dest = vertexData.data() + count * 4;

        float halfX = bb.size.x * 0.5f;
        float halfY = bb.size.y * 0.5f;

        // Rotate the corner offsets about the view Z axis
        float s = 0.0f;
        float c = 1.0f;
        if (bb.rotation != 0.0f)
        {
            s = Sin(bb.rotation);
            c = Cos(bb.rotation);
        }

        // Rotated half-extents of the top-right and bottom-right corners; the others are their negations
        Vector2 tr(c * halfX - s * halfY, s * halfX + c * halfY);
        Vector2 br(c * halfX + s * halfY, s * halfX - c * halfY);

        uint32_t color = bb.color.ToUInt();

        dest[0].position = bb.position;
        dest[0].color = color;
        dest[0].texCoord = Vector2(bb.uv.x, bb.uv.y);
        dest[0].corner = -br;

        dest[1].position = bb.position;
        dest[1].color = color;
        dest[1].texCoord = Vector2(bb.uv.z, bb.uv.y);
        dest[1].corner = tr;

        dest[2].position = bb.position;
        dest[2].color = color;
        dest[2].texCoord = Vector2(bb.uv.z, bb.uv.w);
        dest[2].corner = br;

        dest[3].position = bb.position;
        dest[3].color = color;
        dest[3].texCoord = Vector2(bb.uv.x, bb.uv.w);
        dest[3].corner = -tr;

        // The billboard can face any direction, so expand bounds by the radius of its bounding circle
        float radius = sqrtf(halfX * halfX + halfY * halfY);
        Vector3 extent(radius, radius, radius);
        bounds.Merge(BoundingBox(bb.position - extent, bb.position + extent));

        dest += 4;
        ++count;
    }

    numVertices = count * 4;
    SetDrawableBit(DB_HASNEWDATA, true);

    // Trigger bounding box update on next scene update
    if (scene)
        GetNode()->MarkDirty();
}

void BillboardSet::PostTransformUpdate(uint32_t threadIndex)
{
    BoundingBox& worldBounds = scene->worldBounds[id];
    const Matrix3x4& worldTransform = scene->worldTransforms[id];

    if (!bounds.IsDefined())
        worldBounds.Define(IsWorldSpace() ? Vector3::ZERO : worldTransform.Translation());
    else if (IsWorldSpace())
        worldBounds = bounds;
    else
        worldBounds = bounds.Transformed(worldTransform);

    // Reinsert if no longer fits the octant, otherwise update the octant content bounds
    scene->GetOctree()->QueueUpdate(threadIndex, this);
}

void BillboardSet::PrepareRender(uint32_t /*threadIndex*/, MainBatchResult& result, Camera* camera)
{
    const BoundingBox& worldBounds = scene->worldBounds[id];

    float distance = (worldBounds.Center() - camera->WorldPosition()).Length();
    if (maxDistance > 0.0f && distance > maxDistance)
        return;

    if (drawableBits & DB_SORTDISTANCE)
    {
        Vector3 newCameraOffset = IsWorldSpace() ? camera->WorldPosition() : WorldTransform().Inverse() * camera->WorldPosition();
        if (!(drawableBits & DB_HASNEWDATA) && !newCameraOffset.Equals(lastCameraOffset))
        {
            UpdateInternal(true);
            lastCameraOffset = newCameraOffset;
        }
        else if (drawableBits & DB_HASNEWDATA)
            lastCameraOffset = newCameraOffset;
    }

    SetDrawableBit(DB_HASNEWDATA, false);

    result.MergeReceiverBounds(worldBounds);

    // Mark visible (as a point) even if zero vertices, so that ParticleEmitter can make the initial update when its UpdateInvisible() is false
    scene->lastVisible[id] = Gfx::CurrentFrame();

    if (!numVertices)
        return;

    Batch batch;
    batch.programBits = SP_BILLBOARD;
    batch.geometry = &geometry;
    // The vertices are written in world space during sorting, which also decides the draw range. Adjacent batches with the same material get merged
    batch.billboardSet = this;

    Material* material = batches[0].material;
    Pass* opaquePass = material->GetPass(PASS_OPAQUE);
    if (opaquePass)
    {
        batch.pass = opaquePass;
        batch.CalculateSortKey(material->SortGroup(), distance / camera->FarClip());
        result.AddOpaqueBatch(batch);
        result.opaqueBillboardVertices += numVertices;
    }
    else
    {
        Pass* alphaPass = material->GetPass(PASS_ALPHA);
        if (alphaPass)
        {
            batch.pass = alphaPass;
            batch.distance = distance;
            result.AddAlphaBatch(batch);
            result.alphaBillboardVertices += numVertices;
        }
    }
}

uint32_t BillboardSet::WriteVertices(BillboardVertex* dest) const
{
    if (IsWorldSpace())
        memcpy((void*)dest, vertexData.data(), numVertices * sizeof(BillboardVertex));
    else
    {
        // The billboard size and rotation are applied in view space by the shader, so only the position is transformed, same as when the world transform was applied by the shader
        const Matrix3x4& worldTransform = scene->worldTransforms[id];
        const BillboardVertex* src = vertexData.data();

        for (uint32_t i = 0; i < numVertices; i += 4)
        {
            Vector3 worldPosition = worldTransform * src[i].position;
            for (uint32_t j = 0; j < 4; ++j)
            {
                dest[i + j] = src[i + j];
                dest[i + j].position = worldPosition;
            }
        }
    }

    return numVertices;
}

VertexBuffer* BillboardSet::GetVertexBuffer()
{
    return vertexBuffer ? vertexBuffer : vertexBuffer = new VertexBuffer();
}

IndexBuffer* BillboardSet::GetIndexBuffer()
{
    return indexBuffer ? indexBuffer : indexBuffer = new IndexBuffer();
}

/// Fill quad indices (2 triangles per billboard) for a number of billboards.
template <class T> static void FillBillboardIndices(std::vector<uint8_t>& dest, size_t numBillboards)
{
    dest.resize(numBillboards * 6 * sizeof(T));
    T* indices = (T*)dest.data();

    for (size_t i = 0; i < numBillboards; ++i)
    {
        T base = (T)(i * 4);
        T* bbIndices = &indices[i * 6];
        bbIndices[0] = base; bbIndices[1] = base + 1; bbIndices[2] = base + 2;
        bbIndices[3] = base; bbIndices[4] = base + 2; bbIndices[5] = base + 3;
    }
}

void BillboardSet::UploadVertices(const BillboardVertex* vertices, size_t numVertices)
{
    if (!numVertices)
        return;

    VertexBuffer* vb = GetVertexBuffer();
    IndexBuffer* ib = GetIndexBuffer();

    if (vb->NumVertices() < numVertices)
    {
        static const std::vector<VertexElement> elements {
            VertexElement(ELEM_VECTOR3, SEM_POSITION),
            VertexElement(ELEM_UBYTE4, SEM_COLOR),
            VertexElement(ELEM_VECTOR2, SEM_TEXCOORD, 0),
            VertexElement(ELEM_VECTOR2, SEM_TEXCOORD, 1),
        };
        vb->Define(USAGE_DYNAMIC, numVertices, elements, vertices);
    }
    else
        vb->SetData(0, numVertices, vertices);

    // The indices only depend on the billboard count. Grow to the next power of two to not regenerate them often when the count grows slowly
    size_t numBillboards = numVertices / 4;
    if (ib->NumIndices() < numBillboards * 6)
    {
        std::vector<uint8_t> indexData;

        size_t capacity = NextPowerOfTwo((uint32_t)Max(numBillboards, (size_t)256));
        bool largeIndices = capacity * 4 > 0x10000;
        if (largeIndices)
            FillBillboardIndices<uint32_t>(indexData, capacity);
        else
            FillBillboardIndices<uint16_t>(indexData, capacity);

        ib->Define(USAGE_DEFAULT, capacity * 6, largeIndices ? sizeof(uint32_t) : sizeof(uint16_t), indexData.data());
    }
}

void BillboardSet::SetMaterialAttr(const ResourceRef& value)
{
    SetMaterial(Cache::Load<Material>(value.name));
}

ResourceRef BillboardSet::MaterialAttr() const
{
    return ResourceRef(Material::TypeIdStatic(), ResourceName(GetMaterial()));
}

void BillboardSet::SetBillboardsAttr(const JSONValue& value)
{
    SetNumBillboards((uint32_t)value.Size());

    for (size_t i = 0; i < value.Size(); ++i)
    {
        const JSONValue& src = value[i];
        if (src.Size() < 15)
            continue;

        Billboard& bb = billboards[i];
        bb.position = Vector3((float)src[0].GetNumber(), (float)src[1].GetNumber(), (float)src[2].GetNumber());
        bb.size = Vector2((float)src[3].GetNumber(), (float)src[4].GetNumber());
        bb.uv = Vector4((float)src[5].GetNumber(), (float)src[6].GetNumber(), (float)src[7].GetNumber(), (float)src[8].GetNumber());
        bb.color = Color((float)src[9].GetNumber(), (float)src[10].GetNumber(), (float)src[11].GetNumber(), (float)src[12].GetNumber());
        bb.rotation = (float)src[13].GetNumber();
        bb.enabled = src[14].GetBool();
    }

    Update();
}

JSONValue BillboardSet::BillboardsAttr() const
{
    JSONValue ret;
    ret.SetEmptyArray();

    if (drawableBits & DB_BILLBOARDSTEMPORARY)
        return ret;

    for (auto it = billboards.begin(); it != billboards.end(); ++it)
    {
        const Billboard& bb = *it;
        JSONValue dest;
        dest.Push(bb.position.x);
        dest.Push(bb.position.y);
        dest.Push(bb.position.z);
        dest.Push(bb.size.x);
        dest.Push(bb.size.y);
        dest.Push(bb.uv.x);
        dest.Push(bb.uv.y);
        dest.Push(bb.uv.z);
        dest.Push(bb.uv.w);
        dest.Push(bb.color.r);
        dest.Push(bb.color.g);
        dest.Push(bb.color.b);
        dest.Push(bb.color.a);
        dest.Push(bb.rotation);
        dest.Push(bb.enabled);
        ret.Push(dest);
    }

    return ret;
}
