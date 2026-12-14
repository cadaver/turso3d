// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Component.h"
#include "../Base/RefPtr.h"

// Logic component update mode bits.
/// No automatic updates.
static const uint32_t UPDATE_MANUAL = 0;
/// Update() is called in the main thread during Scene::Update().
static const uint32_t UPDATE_MAIN = 1;
/// PostUpdate() is called in worker threads during Scene::PostUpdate().
static const uint32_t UPDATE_WORKER_POST = 2;
static const uint32_t UPDATE_MAIN_AND_WORKER_POST = 3;

/// Base class for game logic components that can be updated during Scene::Update() or Scene::PostUpdate().
class Logic : public Component, public WeakRefCounted
{
    OBJECT(TYPEID_LOGIC, Logic);

public:
    Logic();
    ~Logic() override;

    static void Register();

    /// Set update mode as a combination of UPDATE_MAIN and UPDATE_WORKER_POST. Should be called from the main thread, outside threaded PostUpdate.
    void SetUpdateMode(uint32_t mode);
    uint32_t UpdateMode() const { return updateMode; }

    void SetScene(Scene* scene, uint32_t id, uint32_t oldId = 0) override;
    /// Initialization after being created or when being loaded. When loading, note that attributes are not set yet, but drawable and physical components in the same node have already been fully loaded.
    virtual void Init();
    /// Main thread update in node id (parent->child) sequential order.
    virtual void Update(float deltaTime); 
    /// Worker thread update in arbitrary order. Should only touch own node with no creations/deletions. Physics will update concurrently.
    virtual void PostUpdate(uint32_t threadIndex, float deltaTime);

protected:
    uint32_t updateMode;
};
