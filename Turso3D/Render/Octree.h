 // For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/BoundingBox.h"
#include "../Render/Drawable.h"
#include "../Scene/Scene.h"
#include "../Scene/Serializable.h"

#include <atomic>
#include <set>

class DebugRenderer;
class Drawable;
class Octree;
class Scene;
struct UpdateOctreeTask;

static const uint8_t OCTREE_MIN_LEVELS = 1;
static const uint8_t OCTREE_MAX_LEVELS = 16;
static const uint32_t NUM_OCTANTS = 8;

/// Result for raycast into the Octree.
struct RaycastResult
{
    Vector3 position;
    Vector3 normal;
    float distance;
    Drawable* drawable;
    /// Drawable-specific detail, for example geometry index for StaticModel or bone index for AnimatedModel.
    uint32_t subObject;
};

/// Loosely-sized octant within the octree.
struct Octant
{
    Octant() :
        contentDirty(0),
        numChildren(0),
        parent(nullptr)
    {
        for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
            children[i] = nullptr;
    }

    /// Return whether a drawable of this size should be inserted here rather than into a child octant.
    bool FitDrawable(const BoundingBox& bounds, const Vector3& size) const
    {
        Vector3 halfSize = insertBounds.Size() * 0.25f;

        // If max split level, size always OK, otherwise check that box is at least half of actual size of octant
        if (level <= 1 || size.x >= halfSize.x || size.y >= halfSize.y || size.z >= halfSize.z)
            return true;
        // Also check if the box can not fit inside a child octant's culling box, in that case size OK (must insert here)
        else
        {
            Vector3 quarterSize = 0.5f * halfSize;

            if (bounds.min.x <= insertBounds.min.x + quarterSize.x || bounds.max.x >= insertBounds.max.x - quarterSize.x ||
                bounds.min.y <= insertBounds.min.y + quarterSize.y || bounds.max.y >= insertBounds.max.y - quarterSize.y ||
                bounds.min.z <= insertBounds.min.z + quarterSize.z || bounds.max.z >= insertBounds.max.z - quarterSize.z)
                return true;
        }

        // Bounding box too small, should create a child octant
        return false;
    }

    /// Return index of the child octant containing a position.
    uint8_t ChildIndex(const Vector3& position) const
    {
        Vector3 center = insertBounds.Center();
        return (position.x < center.x ? 0 : 1) + (position.y < center.y ? 0 : 2) + (position.z < center.z ? 0 : 4);
    }

    bool IsEmpty() const { return drawables.empty(); }

    /// Bounding box for drawable insertion tests (loose bounds.)
    BoundingBox insertBounds;
    /// Union of the drawables' bounds in this octant and its children. Tighter than insertBounds, which are loose. Undefined when empty.
    BoundingBox contentBounds;
    /// Scene drawable ids.
    std::vector<uint32_t> drawables;
    std::atomic<uint8_t> contentDirty;
    uint8_t childIndex;
    uint8_t level;
    uint8_t numChildren;
    Octant* parent;
    Octant* children[NUM_OCTANTS];
};

/// A loose octree implementation, stores the scene's Drawable components for rendering queries.
class Octree : public Serializable
{
    OBJECT(TYPEID_OCTREE, Octree);

public:
    Octree();
    ~Octree() override;

    static void Register();
    
    /// Resize the octree. Drawables will be reinserted.
    void SetSize(const BoundingBox& worldBounds, uint8_t numLevels);
    void SetScene(Scene* scene);
    /// Process reinsertions and content bounds updates. Called automatically by View before collecting drawables. Optionally queue as a worker thread task.
    void Update(bool useTask = false);

    /// Raycast into the octree and return all results, sorted by distance. If hasGeometry is true, only drawables with batches are tested. The view mask is tested against the drawables' view layers.
    void Raycast(std::vector<RaycastResult>& result, const Ray& ray, float maxDistance = M_MAX_FLOAT, bool hasGeometry = false, uint16_t viewMask = 0xffff) const;
    /// Raycast into the octree and return the closest result. Distance is M_MAX_FLOAT and drawable null if no hit.
    RaycastResult RaycastSingle(const Ray& ray, float maxDistance = M_MAX_FLOAT, bool hasGeometry = false, uint16_t viewMask = 0xffff) const;

    /// Collect drawables inside a volume, such as a Frustum, BoundingBox or Sphere, starting from an octant.
    template <class T> void CollectDrawables(std::vector<Drawable*>& dest, Octant* octant, const T& volume, uint16_t viewMask = 0xffff) const
    {
        Intersection res = volume.IsInside(octant->contentBounds);
        if (res == OUTSIDE)
            return;

        // If this octant is completely inside the volume, can include all contained octants and their nodes without further tests
        if (res == INSIDE)
        {
            CollectDrawables(dest, octant, viewMask);
            return;
        }

        for (auto it = octant->drawables.begin(); it != octant->drawables.end(); ++it)
        {
            if (volume.IsInsideFast(scene->worldBounds[*it]))
            {
                Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
                if (drawable->ViewLayer() & viewMask)
                    dest.push_back(drawable);
            }
        }

        if (octant->numChildren)
        {
            for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
            {
                if (octant->children[i])
                    CollectDrawables(dest, octant->children[i], volume, viewMask);
            }
        }
    }

    /// Collect shadow-casting drawables inside a volume. The size test functor receives a bounding box and returns false for casters too small to render.
    template <class T, class S> void CollectShadowCasters(std::vector<Drawable*>& dest, Octant* octant, const T& volume, const S& sizeTest, uint16_t viewMask = 0xffff, bool checkVolume = true) const
    {
        const BoundingBox& bounds = octant->contentBounds;
        if (!bounds.IsDefined())
            return;

        if (checkVolume)
        {
            Intersection res = volume.IsInside(bounds);
            if (res == OUTSIDE)
                return;
            // If this octant is completely inside the volume, can skip volume tests for contained octants and drawables
            else if (res == INSIDE)
                checkVolume = false;
        }

        // If the octant's whole content is too small, all drawables within are as well
        if (octant != &root && !sizeTest(bounds))
            return;

        for (auto it = octant->drawables.begin(); it != octant->drawables.end(); ++it)
        {
            const BoundingBox& drawableBounds = scene->worldBounds[*it];
            if ((!checkVolume || volume.IsInsideFast(drawableBounds)) && sizeTest(drawableBounds))
            {
                Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
                if ((drawable->ViewLayer() & viewMask) && drawable->CastShadows() && drawable->Batches().Size())
                    dest.push_back(drawable);
            }
        }

        if (octant->numChildren)
        {
            for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
            {
                if (octant->children[i])
                    CollectShadowCasters(dest, octant->children[i], volume, sizeTest, viewMask, checkVolume);
            }
        }
    }

    /// Collect shadow-casting drawables inside a volume.
    template <class T> void CollectShadowCasters(std::vector<Drawable*>& dest, Octant* octant, const T& volume, uint16_t viewMask = 0xffff, bool checkVolume = true) const
    {
        const BoundingBox& bounds = octant->contentBounds;
        if (!bounds.IsDefined())
            return;

        if (checkVolume)
        {
            Intersection res = volume.IsInside(bounds);
            if (res == OUTSIDE)
                return;
            // If this octant is completely inside the volume, can skip volume tests for contained octants and drawables
            else if (res == INSIDE)
                checkVolume = false;
        }

        for (auto it = octant->drawables.begin(); it != octant->drawables.end(); ++it)
        {
            const BoundingBox& drawableBounds = scene->worldBounds[*it];
            if (!checkVolume || volume.IsInsideFast(drawableBounds))
            {
                Drawable* drawable = static_cast<Drawable*>(scene->drawables[*it].Get());
                if ((drawable->ViewLayer() & viewMask) && drawable->CastShadows() && drawable->Batches().Size())
                    dest.push_back(drawable);
            }
        }

        if (octant->numChildren)
        {
            for (uint32_t i = 0; i < NUM_OCTANTS; ++i)
            {
                if (octant->children[i])
                    CollectShadowCasters(dest, octant->children[i], volume, viewMask, checkVolume);
            }
        }
    }

    /// Add debug geometry of drawables in the debug renderer's view, and optionally the octants. By default only drawables that passed visibility culling are shown; showInvisible also includes occlusion-culled ones.
    void RenderDebug(DebugRenderer* debug, bool showInvisible = false, bool showOctants = false) const;
    const std::set<Drawable*>& Occluders() const { return occluders; }
    Octant* Root() { return &root; }

    /// Insert a drawable, or move it to the octant it now fits. Called by Drawable.
    void Insert(Drawable* drawable);
    /// Remove a drawable. Called by Drawable.
    void Remove(Drawable* drawable);
    /// Register a drawable as an occluder. Called by Drawable.
    void AddOccluder(Drawable* drawable);
    void RemoveOccluder(Drawable* drawable);
    /// Request reinsertion of drawable when no longer fits its current octant.
    void QueueReinsert(uint32_t threadIndex, Drawable* drawable) { assert(threadIndex < reinsertQueues.size()); reinsertQueues[threadIndex].push_back(drawable); }
    /// Notify that a drawable's world bounds changed: queue for reinsertion if no longer fits its octant, otherwise mark the octant's content bounds dirty.
    void QueueUpdate(uint32_t threadIndex, Drawable* drawable);

private:
    void RenderDebug(DebugRenderer* debug, const Octant* octant, bool showInvisible, bool showOctants) const;
    void UpdateContentBounds();
    Octant* GetOrCreateChildOctant(Octant* parent, uint8_t childIndex);
    void RemoveOctant(Octant* octant);
    void MarkContentDirty(uint32_t threadIndex, Octant* octant);
    void RefreshContentBounds(Octant* octant);
    void CollectDrawables(std::vector<Drawable*>& dest, Octant* octant, uint16_t viewMask = 0xffff) const;
    void CollectDrawables(std::vector<RaycastResult>& result, Octant* octant, const Ray& ray, float maxDistance, bool hasGeometry, uint16_t viewMask) const;
    void CollectDrawables(std::vector<std::pair<Drawable*, float> >& result, Octant* octant, const Ray& ray, float maxDistance, bool hasGeometry, uint16_t viewMask) const;
    void SetWorldBoundsAttr(const BoundingBox& value);
    const BoundingBox& WorldBoundsAttr() const;
    void SetNumLevelsAttr(int numLevels);
    int NumLevelsAttr() const;

    Scene* scene;
    Octant root;
    Allocator<Octant> octantAllocator;
    std::vector<std::vector<Drawable*> > reinsertQueues;
    std::vector<std::vector<Octant*> > contentDirtyQueues;
    std::set<Drawable*> occluders;
    BoundingBox worldBounds;
    AutoPtr<UpdateOctreeTask> updateOctreeTask;
};
