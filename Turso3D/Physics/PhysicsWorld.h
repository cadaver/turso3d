// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Math/Math.h"
#include "../Math/Vector3.h"
#include "../Scene/Serializable.h"

#include <atomic>

class DebugRenderer;
class JoltJobSystem;
class Model;
class PhysicsContactListener;
class RigidBody;
class Scene;
struct ApplyTransformsTask;
struct ModelShapeCache;
struct Ray;
struct Sphere;

namespace JPH
{
    class BodyInterface;
    class BroadPhaseLayerInterfaceTable;
    class GroupFilter;
    class ObjectLayerPairFilterTable;
    class ObjectVsBroadPhaseLayerFilterTable;
    class PhysicsSystem;
    class Shape;
    class TempAllocator;
}

/// Result for raycast into the PhysicsWorld.
struct PhysicsRaycastResult
{
    RigidBody* rigidBody;
    Vector3 position;
    Vector3 normal;
    float distance;
};

/// %Scene's physics simulation world using Jolt library.
class PhysicsWorld : public Serializable
{
    OBJECT(TYPEID_PHYSICSWORLD, PhysicsWorld);

    friend class RigidBody;
    friend struct ApplyTransformsTask;

public:
    PhysicsWorld();
    ~PhysicsWorld();

    static void Register();

    void SetScene(Scene* scene);
    /// Called during scene post-update from a worker thread. Jolt simulation step will queue further threaded work, which is waited for completion before this function returns.
    void Update(float deltaTime);
    void SetGravity(const Vector3& gravity);
    /// Set fixed simulation step in seconds. Body transforms are interpolated between steps.
    void SetTimeStep(float timeStep);

    /// Raycast and return all hits sorted by distance. The collision mask is tested against the bodies' collision layers.
    void Raycast(std::vector<PhysicsRaycastResult>& result, const Ray& ray, float maxDistance = M_MAX_FLOAT, uint32_t collisionMask = M_MAX_UINT) const;
    /// Raycast and return the closest hit. Rigid body is null if no hit.
    PhysicsRaycastResult RaycastSingle(const Ray& ray, float maxDistance = M_MAX_FLOAT, uint32_t collisionMask = M_MAX_UINT) const;
    /// Return rigid bodies whose shapes intersect a sphere. The collision mask is tested against the bodies' collision layers.
    void SphereQuery(std::vector<RigidBody*>& result, const Sphere& sphere, uint32_t collisionMask = M_MAX_UINT);

    /// Add debug geometry of the rigid body shapes.
    void RenderDebug(DebugRenderer* debug);

    const Vector3& Gravity() const { return gravity; }
    float TimeStep() const { return timeStep; }
    /// Return number of fixed simulation steps taken on the last update.
    int LastUpdateSteps() const { return lastUpdateSteps; }
    size_t NumRigidBodies() const { return rigidBodies.size(); }

private:
    void AddRigidBody(RigidBody* body);
    void RemoveRigidBody(RigidBody* body);
    void RemoveAllRigidBodies();
    void QueueKinematicMove(RigidBody* body);
    void RemoveFromQueues(RigidBody* body);
    void StorePreviousTransforms(bool storeTransforms);
    void MoveKinematicBodies();
    void ClearContacts();
    void ProcessContacts();
    void AddContact(RigidBody* rigidBody, RigidBody* otherBody, const Vector3& position, const Vector3& normal, bool isNew);
    void RemoveContacts(RigidBody* rigidBody);
    static const JPH::GroupFilter* CollisionFilter();
    JPH::Shape* ModelShape(Model* model, int lodLevel, bool convex);
    JPH::BodyInterface& JoltBodyInterface() const;

    Scene* scene;
    Vector3 gravity;
    float timeStep;
    float timeAccumulator;
    unsigned numBodiesAddedSinceOptimize;
    int lastUpdateSteps;
    AutoPtr<JPH::PhysicsSystem> physicsSystem;
    AutoPtr<JPH::TempAllocator> tempAllocator;
    AutoPtr<JPH::BroadPhaseLayerInterfaceTable> broadPhaseLayerInterface;
    AutoPtr<JPH::ObjectLayerPairFilterTable> objectLayerPairFilter;
    AutoPtr<JPH::ObjectVsBroadPhaseLayerFilterTable> objectVsBroadPhaseLayerFilter;
    AutoPtr<JoltJobSystem> jobSystem;
    AutoPtr<PhysicsContactListener> contactListener;
    AutoPtr<ModelShapeCache> modelShapes;
    std::vector<RigidBody*> rigidBodies;
    std::vector<RigidBody*> kinematicMoves;
    std::vector<RigidBody*> interpolatedBodies;
    std::vector<RigidBody*> bodiesWithContacts;
    std::vector<AutoPtr<ApplyTransformsTask> > applyTransformsTasks;
    std::atomic<size_t> pendingApplyTransformsTasks;
};
