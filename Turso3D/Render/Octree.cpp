// For conditions of distribution and use, see copyright notice in License.txt

#include "DebugRenderer.h"
#include "Octree.h"
#include "../Base/Tasks.h"
#include "../Math/Frustum.h"
#include "../Math/Ray.h"

#include <tracy/Tracy.hpp>
#include <algorithm>

static inline bool CompareRaycastResults(const RaycastResult& lhs, const RaycastResult& rhs)
{
    return lhs.distance < rhs.distance;
}

static inline bool CompareDrawableDistances(const std::pair<Drawable*, float>& lhs, const std::pair<Drawable*, float>& rhs)
{
    return lhs.second < rhs.second;
}

/// %Task for updating the octree in a worker thread simultaneously with occlusion rendering.
struct UpdateOctreeTask : Task
{
    void Run(uint32_t /*threadIndex*/) override;

    Octree* octree;
    std::atomic<uint32_t> inProgress;
};

Octree::Octree() :
    scene(nullptr)
{
    reinsertQueues.resize(Tasks::NumThreads());
    contentDirtyQueues.resize(Tasks::NumThreads());

    updateOctreeTask = new UpdateOctreeTask();
    updateOctreeTask->octree = this;
}

void Octree::SetScene(Scene* scene_)
{
    assert(scene_);

    scene = scene_;
    SetSize(BoundingBox(-1000.0f * Vector3::ONE, 1000.0f * Vector3::ONE), 8);
}

Octree::~Octree()
{
    for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        RemoveOctant(root.children[i]);
}

void Octree::Register()
{
    // Register allocator with small initial capacity with the assumption that we don't create many of them
    RegisterType<Octree, 1>();
    RegisterRefAttribute("worldBounds", &Octree::WorldBoundsAttr, &Octree::SetWorldBoundsAttr);
    RegisterAttribute("numLevels", &Octree::NumLevelsAttr, &Octree::SetNumLevelsAttr);
}

void Octree::SetSize(const BoundingBox& worldBounds_, uint8_t levels)
{
    worldBounds = worldBounds_;
    levels = Clamp(levels, OCTREE_MIN_LEVELS, OCTREE_MAX_LEVELS);

    std::vector<Drawable*> allDrawables;
    CollectDrawables(allDrawables, &root);
    for (auto it = allDrawables.begin(); it != allDrawables.end(); ++it)
        (*it)->ResetOctant();

    for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        RemoveOctant(root.children[i]);

    Vector3 halfSize = worldBounds.HalfSize();
    root.insertBounds = BoundingBox(worldBounds.min - halfSize, worldBounds.max + halfSize);
    root.level = levels;

    for (auto it = allDrawables.begin(); it != allDrawables.end(); ++it)
        Insert(*it);
}

void Octree::Update(bool useTask)
{
    if (useTask)
    {
        updateOctreeTask->inProgress.store(1);
        Tasks::Queue(updateOctreeTask);
        return;
    }

    ZoneScoped;

    for (auto it = reinsertQueues.begin(); it != reinsertQueues.end(); ++it)
    {
        for (auto dIt = it->begin(); dIt != it->end(); ++dIt)
            Insert(*dIt);
        
        it->clear();
    }

    UpdateContentBounds();
}

void Octree::QueueUpdate(uint32_t threadIndex, Drawable* drawable)
{
    Octant* octant = drawable->GetOctant();
    const BoundingBox& drawableBounds = scene->worldBounds[drawable->Id()];

    // If drawable still fits the current content bounds, no-op
    if (octant && octant->contentBounds.IsInside(drawableBounds) == INSIDE)
        return;

    // Otherwise either reinsert or mark octant for content bounds regeneration
    if (!octant || octant->insertBounds.IsInside(drawableBounds) != INSIDE)
        QueueReinsert(threadIndex, drawable);
    else
        MarkContentDirty(threadIndex, octant);
}

void Octree::MarkContentDirty(uint32_t threadIndex, Octant* octant)
{
    assert(threadIndex < contentDirtyQueues.size());

    // Queue only once
    if (!octant->contentDirty.exchange(1))
        contentDirtyQueues[threadIndex].push_back(octant);
}

void Octree::RefreshContentBounds(Octant* octant)
{
    BoundingBox bounds;

    for (auto it = octant->drawables.begin(); it != octant->drawables.end(); ++it)
        bounds.Merge(scene->worldBounds[*it]);

    if (octant->numChildren)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        {
            Octant* child = octant->children[i];
            if (child)
            {
                if (child->contentDirty.load(std::memory_order_relaxed))
                    RefreshContentBounds(child);
                bounds.Merge(child->contentBounds);
            }
        }
    }

    octant->contentBounds = bounds;
    octant->contentDirty.store(0, std::memory_order_relaxed);
}

void Octree::Insert(Drawable* drawable)
{
    assert(drawable);

    uint32_t id = drawable->Id();
    const BoundingBox& bounds = scene->worldBounds[id];
    Octant* oldOctant = drawable->GetOctant();

    Octant* newOctant = &root;
    Vector3 size = bounds.Size();
    Vector3 center = bounds.Center();

    for (;;)
    {
        // If drawable does not fit fully inside root octant, must remain in it
        bool insertHere = (newOctant == &root) ? (newOctant->insertBounds.IsInside(bounds) != INSIDE || newOctant->FitDrawable(bounds, size)) : newOctant->FitDrawable(bounds, size);

        if (insertHere)
        {
            // Bounds have changed (or drawable is new), so the content bounds of the new octant need recalculation
            MarkContentDirty(Tasks::ThreadIndex(), newOctant);

            if (newOctant != oldOctant)
            {
                drawable->SetOctant(newOctant);

                if (oldOctant)
                {
                    MarkContentDirty(Tasks::ThreadIndex(), oldOctant);

                    while (oldOctant != &root && oldOctant->IsEmpty() && !oldOctant->numChildren)
                    {
                        Octant* parent = oldOctant->parent;
                        RemoveOctant(oldOctant);
                        oldOctant = parent;
                    }
                }
            }
            break;
        }
        else
            newOctant = GetOrCreateChildOctant(newOctant, newOctant->ChildIndex(center));
    }

    if (!oldOctant && drawable->IsOccluder())
        AddOccluder(drawable);
}

void Octree::Remove(Drawable* drawable)
{
    assert(drawable);

    Octant* oldOctant = drawable->GetOctant();

    if (oldOctant)
    {
        drawable->SetOctant(nullptr);
        MarkContentDirty(Tasks::ThreadIndex(), oldOctant);
        if (oldOctant->IsEmpty() && !oldOctant->numChildren)
            RemoveOctant(oldOctant);
    }

    RemoveOccluder(drawable);
}

void Octree::AddOccluder(Drawable* drawable)
{
    occluders.insert(drawable);
}

void Octree::RemoveOccluder(Drawable* drawable)
{
    occluders.erase(drawable);
}

void Octree::RenderDebug(DebugRenderer* debug, bool showInvisible, bool showOctants) const
{
    RenderDebug(debug, &root, showInvisible, showOctants);
}

void Octree::Raycast(std::vector<RaycastResult>& result, const Ray& ray, float maxDistance, bool hasGeometry, uint16_t viewMask) const
{
    ZoneScoped;

    result.clear();
    CollectDrawables(result, const_cast<Octant*>(&root), ray, maxDistance, hasGeometry, viewMask);
    std::sort(result.begin(), result.end(), CompareRaycastResults);
}

RaycastResult Octree::RaycastSingle(const Ray& ray, float maxDistance, bool hasGeometry, uint16_t viewMask) const
{
    ZoneScoped;

    static std::vector<std::pair<Drawable*, float> > initialRayResult;
    static std::vector<RaycastResult> finalRayResult;

    // Get the potential hits first
    initialRayResult.clear();
    CollectDrawables(initialRayResult, const_cast<Octant*>(&root), ray, maxDistance, hasGeometry, viewMask);
    std::sort(initialRayResult.begin(), initialRayResult.end(), CompareDrawableDistances);

    // Then perform actual per-drawable ray tests and early-out when possible
    finalRayResult.clear();
    float closestHit = M_MAX_FLOAT;
    for (auto it = initialRayResult.begin(); it != initialRayResult.end(); ++it)
    {
        if (it->second < Min(closestHit, maxDistance))
        {
            size_t oldSize = finalRayResult.size();
            it->first->Raycast(finalRayResult, ray, maxDistance);
            if (finalRayResult.size() > oldSize)
                closestHit = Min(closestHit, finalRayResult.back().distance);
        }
        else
            break;
    }

    if (finalRayResult.size())
    {
        std::sort(finalRayResult.begin(), finalRayResult.end(), CompareRaycastResults);
        return finalRayResult.front();
    }
    else
    {
        RaycastResult emptyRes;
        emptyRes.position = emptyRes.normal = Vector3::ZERO;
        emptyRes.distance = M_MAX_FLOAT;
        emptyRes.drawable = nullptr;
        emptyRes.subObject = 0;
        return emptyRes;
    }
}

void Octree::RenderDebug(DebugRenderer* debug, const Octant* octant, bool showInvisible, bool showOctants) const
{
    if (!debug->IsInside(octant->insertBounds))
        return;

    if (showOctants)
    {
        Vector3 halfSize = octant->insertBounds.Size() * 0.25f;
        // "Undo" the loose expansion for debug rendering
        BoundingBox tightBounds(octant->insertBounds.min + halfSize, octant->insertBounds.max - halfSize);
        debug->AddBoundingBox(tightBounds, Color(0.5f, 0.5f, 0.5f, 0.5f), false);
    }

    for (auto it = octant->drawables.begin(); it != octant->drawables.end(); ++it)
    {
        // Only do frustum test now if also meant to show invisible (occlusion culled) drawables
        if (showInvisible && !debug->IsInside(scene->worldBounds[*it]))
            continue;
        Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
        if (showInvisible || drawable->IsVisible())
            drawable->RenderDebug(debug);
    }

    if (octant->numChildren)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        {
            if (octant->children[i])
                RenderDebug(debug, octant->children[i], showInvisible, showOctants);
        }
    }
}

void Octree::UpdateContentBounds()
{
    bool anyDirty = false;

    // Flag the ancestors of dirty octants so that the refresh can descend to them. Stop at an already flagged ancestor, as its chain is or will be flagged too
    for (auto it = contentDirtyQueues.begin(); it != contentDirtyQueues.end(); ++it)
    {
        for (auto oIt = it->begin(); oIt != it->end(); ++oIt)
        {
            anyDirty = true;
            for (Octant* parent = (*oIt)->parent; parent && !parent->contentDirty.load(std::memory_order_relaxed); parent = parent->parent)
                parent->contentDirty.store(1, std::memory_order_relaxed);
        }

        it->clear();
    }

    if (anyDirty)
    {
        ZoneScoped;
        RefreshContentBounds(&root);
    }
}

Octant* Octree::GetOrCreateChildOctant(Octant* parent, uint8_t childIndex)
{
    assert(parent);

    if (parent->children[childIndex])
        return parent->children[childIndex];

    Octant* child = parent->children[childIndex] = octantAllocator.Allocate();
    ++parent->numChildren;

    child->childIndex = childIndex;
    child->level = parent->level - 1;
    child->parent = parent;

    Vector3 halfSize = parent->insertBounds.Size() * 0.25f;
    // "Undo" the loose expansion at first to decide the child octant size
    BoundingBox newWorldBounds(parent->insertBounds.min + halfSize, parent->insertBounds.max - halfSize);
    Vector3 oldCenter = newWorldBounds.Center();
   
    if (childIndex & 1)
        newWorldBounds.min.x = oldCenter.x;
    else
        newWorldBounds.max.x = oldCenter.x;

    if (childIndex & 2)
        newWorldBounds.min.y = oldCenter.y;
    else
        newWorldBounds.max.y = oldCenter.y;

    if (childIndex & 4)
        newWorldBounds.min.z = oldCenter.z;
    else
        newWorldBounds.max.z = oldCenter.z;

    halfSize = newWorldBounds.HalfSize();
    child->insertBounds = BoundingBox(newWorldBounds.min - halfSize, newWorldBounds.max + halfSize);

    return child;
}

void Octree::RemoveOctant(Octant* octant)
{
    assert (octant != &root);

    if (!octant)
        return;

    if (octant->numChildren)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
            RemoveOctant(octant->children[i]);
    }

    // If queued for content bounds update, remove from the queue. Then the parent's content bounds need recalculation
    if (octant->contentDirty.load())
    {
        for (auto it = contentDirtyQueues.begin(); it != contentDirtyQueues.end(); ++it)
            it->erase(std::remove(it->begin(), it->end(), octant), it->end());
    }

    Octant* parent = octant->parent;
    parent->children[octant->childIndex] = nullptr;
    --parent->numChildren;
    MarkContentDirty(Tasks::ThreadIndex(), parent);

    octantAllocator.Free(octant);
}

void Octree::CollectDrawables(std::vector<Drawable*>& dest, Octant* octant, uint16_t viewMask) const
{
    for (auto it = octant->drawables.begin(); it != octant->drawables.end(); ++it)
    {
        Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
        if (drawable->ViewLayer() & viewMask)
            dest.push_back(drawable);
    }

    if (octant->numChildren)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        {
            if (octant->children[i])
                CollectDrawables(dest, octant->children[i], viewMask);
        }
    }
}

void Octree::CollectDrawables(std::vector<RaycastResult>& result, Octant* octant, const Ray& ray, float maxDistance, bool hasGeometry, uint16_t viewMask) const
{
    float octantDist = ray.HitDistance(octant->contentBounds);
    if (octantDist >= maxDistance)
        return;

    std::vector<uint32_t>& drawables = octant->drawables;

    for (auto it = drawables.begin(); it != drawables.end(); ++it)
    {
        Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
        if ((drawable->ViewLayer() & viewMask) && (!hasGeometry || drawable->Batches().Size()))
            drawable->Raycast(result, ray, maxDistance);
    }

    if (octant->numChildren)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        {
            if (octant->children[i])
                CollectDrawables(result, octant->children[i], ray, maxDistance, hasGeometry, viewMask);
        }
    }
}

void Octree::CollectDrawables(std::vector<std::pair<Drawable*, float> >& result, Octant* octant, const Ray& ray, float maxDistance, bool hasGeometry, uint16_t viewMask) const
{
    float octantDist = ray.HitDistance(octant->contentBounds);
    if (octantDist >= maxDistance)
        return;

    std::vector<uint32_t>& drawables = octant->drawables;

    for (auto it = drawables.begin(); it != drawables.end(); ++it)
    {
        Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
        if ((drawable->ViewLayer() & viewMask) && (!hasGeometry || drawable->Batches().Size()))
        {
            float distance = ray.HitDistance(scene->worldBounds[*it]);
            if (distance < maxDistance)
                result.push_back(std::make_pair(drawable, distance));
        }
    }

    if (octant->numChildren)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
        {
            if (octant->children[i])
                CollectDrawables(result, octant->children[i], ray, maxDistance, hasGeometry, viewMask);
        }
    }
}


void Octree::SetWorldBoundsAttr(const BoundingBox& value)
{
    worldBounds = value;
}

const BoundingBox& Octree::WorldBoundsAttr() const
{
    return worldBounds;
}

void Octree::SetNumLevelsAttr(int numLevels)
{
    // Setting the number of level (last attribute) triggers octree resize when deserializing
    SetSize(worldBounds, (uint8_t)numLevels);
}

int Octree::NumLevelsAttr() const
{
    return root.level;
}

void UpdateOctreeTask::Run(uint32_t /*threadIndex*/)
{
    octree->Update(false);
    inProgress.store(0);
}