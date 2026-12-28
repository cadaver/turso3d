// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "DebugRenderer.h"
#include "Drawable.h"
#include "Geometry.h"
#include "Material.h"
#include "Octree.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"
#include "../Scene/Node.h"

#include <algorithm>

SourceBatch::SourceBatch() :
    geometry(nullptr)
{
}

SourceBatch::~SourceBatch()
{
}

Drawable::Drawable() :
    octant(nullptr),
    maxDistance(0.0f),
    viewLayer(DEFAULT_VIEWLAYER),
    drawableBits(0)
{
}

Drawable::~Drawable()
{
    if (scene)
        scene->GetOctree()->Remove(this);
}

void Drawable::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), nullptr);
    RegisterAttribute("maxDistance", &Drawable::MaxDistance, &Drawable::SetMaxDistance, 0.0f);
    RegisterAttribute("viewLayer", &Drawable::ViewLayer, &Drawable::SetViewLayer, DEFAULT_VIEWLAYER);
    RegisterAttribute("castShadows", &Drawable::CastShadows, &Drawable::SetCastShadows, false);
}

void Drawable::SetOccluder(bool enable)
{
    SetDrawableBit(DB_OCCLUDER, enable);

    // If already inserted to the octree, update the occluder registration immediately. Otherwise happens on insertion
    if (scene && octant)
    {
        if (enable)
            scene->GetOctree()->AddOccluder(this);
        else
            scene->GetOctree()->RemoveOccluder(this);
    }
}

bool Drawable::IsVisible() const
{
    // Track both current and previous frame for simplicity (before or after view update)
    uint32_t lastVisibleFrame = scene->lastVisible[id];
    return lastVisibleFrame == Gfx::CurrentFrame() || lastVisibleFrame == Gfx::PreviousFrame();
}

bool Drawable::IsVisibleThisFrame() const
{
    return scene->lastVisible[id] == Gfx::CurrentFrame();
}

void Drawable::SetScene(Scene* scene_, uint32_t id_, uint32_t oldId)
{
    // Detach momentarily from octree if id being changed
    if (scene && oldId)
        scene->GetOctree()->Remove(this);

    Component::SetScene(scene_, id_, oldId);
}

void Drawable::PrepareShadowRender(uint32_t /*threadIndex*/, BatchResult& /*result*/, Camera* /*camera*/, Camera* /*shadowCamera*/)
{
}

uint32_t Drawable::AddOccluderBatches(std::vector<OccluderBatch>& /*dest*/) const
{
    return 0;
}

const BoundingBox& Drawable::LocalBounds() const
{
    static const BoundingBox emptyBounds;
    return emptyBounds;
}

void Drawable::Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance_) const
{
    float hitDistance = ray.HitDistance(scene->worldBounds[id]);
    if (hitDistance < maxDistance_)
    {
        RaycastResult res;
        res.position = ray.origin + hitDistance * ray.direction;
        res.normal = -ray.direction;
        res.distance = hitDistance;
        res.drawable = const_cast<Drawable*>(this);
        res.subObject = 0;
        dest.push_back(res);
    }
}

void Drawable::RenderDebug(DebugRenderer* debug) const
{
    debug->AddBoundingBox(scene->worldBounds[id], Color::GREEN);
}

void Drawable::SetOctant(Octant* newOctant)
{
    if (newOctant == octant)
        return;

    if (octant)
    {
        auto it = std::find(octant->drawables.begin(), octant->drawables.end(), id);
        assert(it != octant->drawables.end()); 
        octant->drawables.erase(it);
    }

    octant = newOctant;

    if (octant)
        octant->drawables.push_back(id);
}

void Drawable::ResetOctant()
{
    octant = nullptr;
}
