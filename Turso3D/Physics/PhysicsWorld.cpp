// For conditions of distribution and use, see copyright notice in License.txt

#include "JoltJobSystem.h"
#include "JoltUtils.h"
#include "PhysicsWorld.h"
#include "RigidBody.h"
#include "../IO/Log.h"
#include "../Math/Ray.h"
#include "../Math/Sphere.h"
#include "../Render/DebugRenderer.h"
#include "../Render/Geometry.h"
#include "../Render/Model.h"
#include "../Scene/Node.h"
#include "../Scene/Scene.h"

#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/IssueReporting.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/PhysicsMaterialSimple.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#ifdef JPH_DEBUG_RENDERER
#include <Jolt/Renderer/DebugRendererSimple.h>
#endif

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <tracy/Tracy.hpp>

static const size_t MAX_BODIES = 65536;
static const size_t NUM_BODY_MUTEXES = 0; // Autodetect
static const size_t MAX_BODY_PAIRS = 65536;
static const size_t MAX_CONTACT_CONSTRAINTS = 16384;
static const size_t TEMP_ALLOCATOR_SIZE = 16 * 1024 * 1024;
static const size_t OPTIMIZE_BROADPHASE_THRESHOLD = 256;
static const float MAX_RAY_LENGTH_MARGIN = 1.0f;

static const Vector3 DEFAULT_GRAVITY(0.0f, -9.81f, 0.0f);
static const float DEFAULT_TIMESTEP = 1.0f / 60.0f;

static void JoltTrace(const char* format, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);

    LOGINFO(std::string("Jolt: ") + buffer);
}

#ifdef JPH_ENABLE_ASSERTS
static bool JoltAssertFailed(const char* expression, const char* message, const char* file, JPH::uint line)
{
    LOGERRORF("Jolt assert failed: %s:%u: (%s) %s", file, line, expression, message ? message : "");
    // Break into the debugger
    return true;
}
#endif

/// Static Jolt initialization on startup.
struct JoltInitializer
{
    JoltInitializer()
    {
        // Register Jolt globals
        JPH::RegisterDefaultAllocator();
        JPH::Trace = JoltTrace;
        JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = JoltAssertFailed;)
            JPH::Factory::sInstance = new JPH::Factory();

        // Register only the shape types the engine uses, instead of JPH::RegisterTypes() which references all
        // Jolt shapes, constraints, vehicles, ragdolls etc. and prevents the linker from removing them.
        // If more shape types are used in the future, they must be registered here to get collision functions.
        if (!JPH::VerifyJoltVersionID())
        {
            JPH::Trace("Jolt version or define mismatch between library and client code");
            std::abort();
        }
        JPH::CollisionDispatch::sInit();
        JPH::ConvexShape::sRegister();
        JPH::SphereShape::sRegister();
        JPH::BoxShape::sRegister();
        JPH::CapsuleShape::sRegister();
        JPH::CylinderShape::sRegister();
        JPH::MeshShape::sRegister();
        JPH::ConvexHullShape::sRegister();
        // Register decorated shapes last, as in JPH::RegisterTypes()
        JPH::RotatedTranslatedShape::sRegister();
        JPH::ScaledShape::sRegister();
        JPH::EmptyShape::sRegister();

        if (!JPH::PhysicsMaterial::sDefault)
            JPH::PhysicsMaterial::sDefault = new JPH::PhysicsMaterialSimple("Default", JPH::Color::sGrey);
    }

    ~JoltInitializer()
    {
        // Unregister Jolt globals
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
};

/// Jolt collision group filter.
class CollisionLayerFilter : public JPH::GroupFilter
{
public:
    CollisionLayerFilter()
    {
        SetEmbedded();
    }

    bool CanCollide(const JPH::CollisionGroup& group1, const JPH::CollisionGroup& group2) const override
    {
        return (group1.GetGroupID() & group2.GetSubGroupID()) != 0 && (group2.GetGroupID() & group1.GetSubGroupID()) != 0;
    }
};

static CollisionLayerFilter collisionLayerFilter;

/// Jolt collision per-body mask filter.
class CollisionMaskBodyFilter : public JPH::BodyFilter
{
public:
    CollisionMaskBodyFilter(uint32_t collisionMask_) :
        collisionMask(collisionMask_)
    {
    }

    bool ShouldCollideLocked(const JPH::Body& body) const override
    {
        return (body.GetCollisionGroup().GetGroupID() & collisionMask) != 0;
    }

    uint32_t collisionMask;
};

/// Contact between two rigid bodies.
struct ContactRecord
{
    RigidBody* body1;
    RigidBody* body2;
    Vector3 position;
    Vector3 normal;
    JPH::uint64 pairKey;
    bool isNew;
};

/// Jolt rigid body contact validator and recorder.
class PhysicsContactListener : public JPH::ContactListener
{
public:
    PhysicsContactListener(uint32_t numThreads) :
        threadRecords(numThreads)
    {
    }

    JPH::ValidateResult OnContactValidate(const JPH::Body& body1, const JPH::Body& body2, JPH::RVec3Arg, const JPH::CollideShapeResult&) override
    {
        // Reject collision between bodies connected with a non-colliding constraint. The list is not modified during simulation, so reading is threadsafe
        RigidBody* rigidBody1 = reinterpret_cast<RigidBody*>((uintptr_t)body1.GetUserData());
        if (rigidBody1 && !rigidBody1->noCollideBodies.empty())
        {
            RigidBody* rigidBody2 = reinterpret_cast<RigidBody*>((uintptr_t)body2.GetUserData());
            const std::vector<RigidBody*>& noCollideBodies = rigidBody1->noCollideBodies;
            if (std::find(noCollideBodies.begin(), noCollideBodies.end(), rigidBody2) != noCollideBodies.end())
                return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
        }

        return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
    }

    void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override
    {
        AddRecord(body1, body2, manifold, true);
    }

    void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override
    {
        AddRecord(body1, body2, manifold, false);
    }

    static JPH::uint64 PairKey(const JPH::BodyID& id1, const JPH::BodyID& id2)
    {
        JPH::uint64 a = id1.GetIndexAndSequenceNumber();
        JPH::uint64 b = id2.GetIndexAndSequenceNumber();
        return a < b ? (a << 32) | b : (b << 32) | a;
    }

    std::vector<std::vector<ContactRecord> > threadRecords;
    std::vector<JPH::uint64> prevPairs;
    std::vector<JPH::uint64> currentPairs;

private:
    void AddRecord(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, bool added)
    {
        RigidBody* rigidBody1 = reinterpret_cast<RigidBody*>((uintptr_t)body1.GetUserData());
        RigidBody* rigidBody2 = reinterpret_cast<RigidBody*>((uintptr_t)body2.GetUserData());
        if (!rigidBody1 || !rigidBody2)
            return;

        uint32_t threadIndex = Tasks::ThreadIndex();
        assert(threadIndex < threadRecords.size());

        ContactRecord record;
        record.body1 = rigidBody1;
        record.body2 = rigidBody2;
        record.pairKey = PairKey(body1.GetID(), body2.GetID());
        // Jolt reports contacts per sub-shape pair, for example per triangle of a mesh. Consider the contact new only if the body pair
        // was not touching during the previous step at all
        record.isNew = added && !std::binary_search(prevPairs.begin(), prevPairs.end(), record.pairKey);

        Vector3 position = Vector3::ZERO;
        uint32_t numPoints = manifold.mRelativeContactPointsOn1.size();
        for (uint32_t i = 0; i < numPoints; ++i)
            position += 0.5f * (ToVector3(manifold.GetWorldSpaceContactPointOn1(i)) + ToVector3(manifold.GetWorldSpaceContactPointOn2(i)));
        record.position = numPoints ? position / (float)numPoints : ToVector3(manifold.mBaseOffset);
        record.normal = ToVector3(manifold.mWorldSpaceNormal);

        threadRecords[threadIndex].push_back(record);
    }
};

/// %Cache for Jolt triangle and convex shapes constructed from models.
struct ModelShapeCache
{
    struct Key
    {
        Key(Model* model_, int lodLevel_, bool convex_) :
            model(model_),
            lodLevel(lodLevel_),
            convex(convex_)
        {
        }

        Model* model;
        int lodLevel;
        bool convex;

        bool operator < (const Key& rhs) const
        {
            return model != rhs.model ? model < rhs.model : lodLevel != rhs.lodLevel ? lodLevel < rhs.lodLevel : convex < rhs.convex;
        }
    };

    struct Entry
    {
        WeakPtr<Model> model;
        JPH::Ref<JPH::Shape> shape;
    };

    /// Cached shapes by model, lod and convex flag.
    std::map<Key, Entry> entries;
};

#ifdef JPH_DEBUG_RENDERER
/// Jolt debug renderer.
class JoltDebugRenderer : public JPH::DebugRendererSimple
{
public:
    void DrawLine(JPH::RVec3Arg from, JPH::RVec3Arg to, JPH::ColorArg color) override
    {
        if (debug)
            debug->AddLine(ToVector3(from), ToVector3(to), color.GetUInt32());
    }

    void DrawWireTriangle(JPH::RVec3Arg v0, JPH::RVec3Arg v1, JPH::RVec3Arg v2, JPH::ColorArg color) override
    {
        if (debug)
            debug->AddTriangle(ToVector3(v0), ToVector3(v1), ToVector3(v2), color.GetUInt32());
    }

    void DrawText3D(JPH::RVec3Arg, const std::string_view&, JPH::ColorArg, float) override
    {
    }

    ::DebugRenderer* debug = nullptr;
};

/// Jolt filter for debug rendering.
class JoltBodyDrawFilter : public JPH::BodyDrawFilter
{
public:
    JoltBodyDrawFilter(DebugRenderer* debug_) :
        debug(debug_)
    {
    }

    bool ShouldDraw(const JPH::Body& body) const override
    {
        return debug->IsInside(ToBoundingBox(body.GetWorldSpaceBounds()));
    }

    ::DebugRenderer* debug;
};
#endif

/// %Task for applying interpolated rigid body transforms to their scene nodes.
struct ApplyTransformsTask : public Task
{
    void Run(uint32_t threadIndex);

    PhysicsWorld* world;
    RigidBody** start;
    RigidBody** end;
};

static inline uint32_t ReadIndex(const uint8_t* indexData, size_t indexSize, size_t index)
{
    return indexSize == sizeof(uint32_t) ? reinterpret_cast<const uint32_t*>(indexData)[index] : reinterpret_cast<const uint16_t*>(indexData)[index];
}

PhysicsWorld::PhysicsWorld() :
    scene(nullptr),
    gravity(DEFAULT_GRAVITY),
    timeStep(DEFAULT_TIMESTEP),
    timeAccumulator(0.0f),
    numBodiesAddedSinceOptimize(0),
    lastUpdateSteps(0),
    modelShapes(new ModelShapeCache())
{
    static JoltInitializer joltInitializer;

    jobSystem = new JoltJobSystem();
    tempAllocator = new JPH::TempAllocatorImplWithMallocFallback(TEMP_ALLOCATOR_SIZE);

    broadPhaseLayerInterface = new JPH::BroadPhaseLayerInterfaceTable(PhysicsLayers::NUM_LAYERS, PhysicsBroadPhaseLayers::NUM_LAYERS);
    broadPhaseLayerInterface->MapObjectToBroadPhaseLayer(PhysicsLayers::NON_MOVING, PhysicsBroadPhaseLayers::NON_MOVING);
    broadPhaseLayerInterface->MapObjectToBroadPhaseLayer(PhysicsLayers::MOVING, PhysicsBroadPhaseLayers::MOVING);

    objectLayerPairFilter = new JPH::ObjectLayerPairFilterTable(PhysicsLayers::NUM_LAYERS);
    objectLayerPairFilter->EnableCollision(PhysicsLayers::MOVING, PhysicsLayers::MOVING);
    objectLayerPairFilter->EnableCollision(PhysicsLayers::MOVING, PhysicsLayers::NON_MOVING);

    objectVsBroadPhaseLayerFilter = new JPH::ObjectVsBroadPhaseLayerFilterTable(*broadPhaseLayerInterface, PhysicsBroadPhaseLayers::NUM_LAYERS, *objectLayerPairFilter, PhysicsLayers::NUM_LAYERS);

    physicsSystem = new JPH::PhysicsSystem();
    physicsSystem->Init(MAX_BODIES, NUM_BODY_MUTEXES, MAX_BODY_PAIRS, MAX_CONTACT_CONSTRAINTS, *broadPhaseLayerInterface, *objectVsBroadPhaseLayerFilter, *objectLayerPairFilter);
    physicsSystem->SetGravity(ToJolt(gravity));

    contactListener = new PhysicsContactListener(Tasks::NumThreads());
    physicsSystem->SetContactListener(contactListener);
}

PhysicsWorld::~PhysicsWorld()
{
    RemoveAllRigidBodies();

    // Release cached shapes before the physics system and Jolt global state
    modelShapes.Reset();
}

void PhysicsWorld::Register()
{
    // Register allocator with small initial capacity with the assumption that we don't create many of them
    RegisterType<PhysicsWorld, 1>();
    RegisterRefAttribute("gravity", &PhysicsWorld::Gravity, &PhysicsWorld::SetGravity, DEFAULT_GRAVITY);
    RegisterAttribute("timeStep", &PhysicsWorld::TimeStep, &PhysicsWorld::SetTimeStep, DEFAULT_TIMESTEP);
}

void PhysicsWorld::SetScene(Scene* scene_)
{
    assert(scene_);
    scene = scene_;
}

void PhysicsWorld::Update(float deltaTime)
{
    ZoneScoped;

    // Max deltatime is clamped in Scene::Update()
    timeAccumulator += deltaTime;

    bool stepped = false;
    lastUpdateSteps = 0;

    while (timeAccumulator >= timeStep)
    {
        // Contacts accumulate over all steps of this update, so clear them only before the first step
        if (!stepped)
            ClearContacts();

        StorePreviousTransforms(true);
        MoveKinematicBodies();

        if (numBodiesAddedSinceOptimize >= OPTIMIZE_BROADPHASE_THRESHOLD)
        {
            physicsSystem->OptimizeBroadPhase();
            numBodiesAddedSinceOptimize = 0;
        }

        JPH::EPhysicsUpdateError error = physicsSystem->Update(timeStep, 1, tempAllocator.Get(), jobSystem.Get());
        if (error != JPH::EPhysicsUpdateError::None)
            LOGWARNINGF("Physics update error %u", (uint32_t)error);

        ProcessContacts();

        timeAccumulator -= timeStep;
        stepped = true;
        ++lastUpdateSteps;
    }

    // Bodies may have been woken up during the step, mark them for interpolation without changing the previous transforms
    if (stepped)
        StorePreviousTransforms(false);

    size_t taskIdx = 0;
    size_t numBodies = interpolatedBodies.size();
    size_t bodiesPerTask = Max((size_t)16, numBodies / Tasks::NumThreads());

    for (size_t start = 0; start < numBodies; start += bodiesPerTask)
    {
        size_t end = Min(start + bodiesPerTask, numBodies);
        ApplyTransformsTask* task = GetFreeTask(applyTransformsTasks, taskIdx++);
        task->world = this;
        task->start = interpolatedBodies.data() + start;
        task->end = interpolatedBodies.data() + end;
    }
    
    if (taskIdx > 0)
    {
        pendingApplyTransformsTasks.store(taskIdx);
        Tasks::Queue(taskIdx, reinterpret_cast<Task**>(applyTransformsTasks.data()));
        while (pendingApplyTransformsTasks.load() > 0)
            Tasks::CompleteOne();
    }

    // Single-threaded poststep: update parented rigidbodies, remove bodies which no longer need to interpolate
    float t = Clamp(timeAccumulator / timeStep, 0.0f, 1.0f);
    JPH::BodyInterface& bodyInterface = JoltBodyInterface();
    for (size_t i = 0; i < interpolatedBodies.size();)
    {
        RigidBody* rigidBody = interpolatedBodies[i];
        // TODO: order may not necessarily be right
        if (scene->localTransforms[rigidBody->Id()].parentId)
            rigidBody->InterpolateAndApplyTransform(bodyInterface, t);

        bool active = rigidBody->body->IsActive();
        if (active)
            ++i;
        else
        {
            rigidBody->interpolated = false;
            interpolatedBodies[i] = interpolatedBodies.back();
            interpolatedBodies.pop_back();
        }
    }
}

void PhysicsWorld::SetGravity(const Vector3& gravity_)
{
    gravity = gravity_;
    physicsSystem->SetGravity(ToJolt(gravity));
}

void PhysicsWorld::SetTimeStep(float timeStep_)
{
    timeStep = Max(timeStep_, M_EPSILON);
}

void PhysicsWorld::Raycast(std::vector<PhysicsRaycastResult>& result, const Ray& ray, float maxDistance, uint32_t collisionMask) const
{
    ZoneScoped;

    result.clear();

    // Limit the ray length to the extent of the physics world to avoid overflow with infinite distance
    JPH::AABox bounds = physicsSystem->GetBroadPhaseQuery().GetBounds();
    if (!bounds.IsValid())
        return;

    JPH::Vec3 origin = ToJolt(ray.origin);
    float worldExtent = JPH::Vec3::sMax((origin - bounds.mMin).Abs(), (origin - bounds.mMax).Abs()).Length() + MAX_RAY_LENGTH_MARGIN;
    float length = Min(maxDistance, worldExtent);
    if (length <= 0.0f)
        return;

    JPH::RRayCast joltRay(ToJoltR(ray.origin), ToJolt(ray.direction) * length);
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
    CollisionMaskBodyFilter bodyFilter(collisionMask);
    physicsSystem->GetNarrowPhaseQueryNoLock().CastRay(joltRay, JPH::RayCastSettings(), collector, JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter(), bodyFilter);
    collector.Sort();

    const JPH::BodyLockInterfaceNoLock& lockInterface = physicsSystem->GetBodyLockInterfaceNoLock();

    for (auto it = collector.mHits.begin(); it != collector.mHits.end(); ++it)
    {
        JPH::BodyLockRead lock(lockInterface, it->mBodyID);
        if (!lock.Succeeded())
            continue;

        const JPH::Body& hitBody = lock.GetBody();
        JPH::RVec3 hitPoint = joltRay.GetPointOnRay(it->mFraction);

        PhysicsRaycastResult res;
        res.rigidBody = reinterpret_cast<RigidBody*>((uintptr_t)hitBody.GetUserData());
        res.position = ToVector3(hitPoint);
        res.normal = ToVector3(hitBody.GetWorldSpaceSurfaceNormal(it->mSubShapeID2, hitPoint));
        res.distance = it->mFraction * length;
        result.push_back(res);
    }
}

PhysicsRaycastResult PhysicsWorld::RaycastSingle(const Ray& ray, float maxDistance, uint32_t collisionMask) const
{
    ZoneScoped;

    PhysicsRaycastResult res;
    res.rigidBody = nullptr;
    res.position = Vector3::ZERO;
    res.normal = Vector3::ZERO;
    res.distance = M_MAX_FLOAT;

    JPH::AABox bounds = physicsSystem->GetBroadPhaseQuery().GetBounds();
    if (!bounds.IsValid())
        return res;

    JPH::Vec3 origin = ToJolt(ray.origin);
    float worldExtent = JPH::Vec3::sMax((origin - bounds.mMin).Abs(), (origin - bounds.mMax).Abs()).Length() + MAX_RAY_LENGTH_MARGIN;
    float length = Min(maxDistance, worldExtent);
    if (length <= 0.0f)
        return res;

    JPH::RRayCast joltRay(ToJoltR(ray.origin), ToJolt(ray.direction) * length);
    JPH::RayCastResult hit;
    CollisionMaskBodyFilter bodyFilter(collisionMask);
    if (!physicsSystem->GetNarrowPhaseQueryNoLock().CastRay(joltRay, hit, JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter(), bodyFilter))
        return res;

    JPH::BodyLockRead lock(physicsSystem->GetBodyLockInterfaceNoLock(), hit.mBodyID);
    if (!lock.Succeeded())
        return res;

    const JPH::Body& hitBody = lock.GetBody();
    JPH::RVec3 hitPoint = joltRay.GetPointOnRay(hit.mFraction);

    res.rigidBody = reinterpret_cast<RigidBody*>((uintptr_t)hitBody.GetUserData());
    res.position = ToVector3(hitPoint);
    res.normal = ToVector3(hitBody.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPoint));
    res.distance = hit.mFraction * length;
    return res;
}

void PhysicsWorld::SphereQuery(std::vector<RigidBody*>& result, const Sphere& sphere, uint32_t collisionMask)
{
    ZoneScoped;

    result.clear();

    if (sphere.radius <= 0.0f)
        return;

    JPH::SphereShape sphereShape(sphere.radius);
    sphereShape.SetEmbedded();

    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    physicsSystem->GetNarrowPhaseQueryNoLock().CollideShape(&sphereShape, JPH::Vec3::sOne(), JPH::RMat44::sTranslation(ToJoltR(sphere.center)),
        JPH::CollideShapeSettings(), JPH::RVec3::sZero(), collector, JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter(), CollisionMaskBodyFilter(collisionMask));

    // There may be several hits per body, so sort and remove duplicates
    std::vector<JPH::BodyID> hitBodies;
    for (auto it = collector.mHits.begin(); it != collector.mHits.end(); ++it)
        hitBodies.push_back(it->mBodyID2);
    std::sort(hitBodies.begin(), hitBodies.end());
    hitBodies.erase(std::unique(hitBodies.begin(), hitBodies.end()), hitBodies.end());

    JPH::BodyInterface& bodyInterface = JoltBodyInterface();
    for (auto it = hitBodies.begin(); it != hitBodies.end(); ++it)
    {
        RigidBody* rigidBody = reinterpret_cast<RigidBody*>((uintptr_t)bodyInterface.GetUserData(*it));
        if (rigidBody)
            result.push_back(rigidBody);
    }
}

void PhysicsWorld::RenderDebug(DebugRenderer* debug)
{
#ifdef JPH_DEBUG_RENDERER
    ZoneScoped;

    if (!debug)
        return;

    static AutoPtr<JoltDebugRenderer> joltDebugRenderer(new JoltDebugRenderer());
    joltDebugRenderer->debug = debug;
    joltDebugRenderer->SetCameraPos(ToJolt(debug->WorldPosition()));

    JPH::BodyManager::DrawSettings settings;
    settings.mDrawShape = true;
    settings.mDrawShapeWireframe = true;
    JoltBodyDrawFilter filter(debug);

    physicsSystem->DrawBodies(settings, joltDebugRenderer, &filter);
#else
    (void)debug;
#endif
}

void PhysicsWorld::AddRigidBody(RigidBody* rigidBody)
{
    if (!rigidBody || rigidBody->world == this)
        return;

    rigidBodies.push_back(rigidBody);
    rigidBody->world = this;
}

void PhysicsWorld::RemoveRigidBody(RigidBody* rigidBody)
{
    if (!rigidBody || rigidBody->world != this)
        return;

    rigidBody->ReleaseBody();
    rigidBody->world = nullptr;

    auto it = std::find(rigidBodies.begin(), rigidBodies.end(), rigidBody);
    if (it != rigidBodies.end())
    {
        *it = rigidBodies.back();
        rigidBodies.pop_back();
    }
}

void PhysicsWorld::RemoveAllRigidBodies()
{
    for (auto it = rigidBodies.begin(); it != rigidBodies.end(); ++it)
    {
        RigidBody* rigidBody = *it;
        rigidBody->ReleaseBody();
        rigidBody->world = nullptr;
    }

    rigidBodies.clear();
    kinematicMoves.clear();
    interpolatedBodies.clear();
    bodiesWithContacts.clear();
    contactListener->prevPairs.clear();
}

void PhysicsWorld::QueueKinematicMove(RigidBody* rigidBody)
{
    if (!rigidBody->kinematicMoveQueued)
    {
        rigidBody->kinematicMoveQueued = true;
        kinematicMoves.push_back(rigidBody);
    }
}

void PhysicsWorld::RemoveFromQueues(RigidBody* rigidBody)
{
    if (rigidBody->kinematicMoveQueued)
    {
        kinematicMoves.erase(std::find(kinematicMoves.begin(), kinematicMoves.end(), rigidBody));
        rigidBody->kinematicMoveQueued = false;
    }
    if (rigidBody->interpolated)
    {
        interpolatedBodies.erase(std::find(interpolatedBodies.begin(), interpolatedBodies.end(), rigidBody));
        rigidBody->interpolated = false;
    }
}

void PhysicsWorld::StorePreviousTransforms(bool storeTransforms)
{
    JPH::BodyIDVector activeBodies;
    physicsSystem->GetActiveBodies(JPH::EBodyType::RigidBody, activeBodies);

    const JPH::BodyLockInterfaceNoLock& lockInterface = physicsSystem->GetBodyLockInterfaceNoLock();

    for (auto it = activeBodies.begin(); it != activeBodies.end(); ++it)
    {
        JPH::BodyLockRead lock(lockInterface, *it);
        if (!lock.Succeeded())
            continue;

        const JPH::Body& activeBody = lock.GetBody();
        if (!activeBody.IsDynamic())
            continue;

        RigidBody* rigidBody = reinterpret_cast<RigidBody*>((uintptr_t)activeBody.GetUserData());
        if (!rigidBody)
            continue;

        if (storeTransforms)
        {
            rigidBody->prevPosition = ToVector3(activeBody.GetPosition());
            rigidBody->prevRotation = ToQuaternion(activeBody.GetRotation());
        }

        if (!rigidBody->interpolated)
        {
            rigidBody->interpolated = true;
            interpolatedBodies.push_back(rigidBody);
        }
    }
}

void PhysicsWorld::MoveKinematicBodies()
{
    JPH::BodyInterface& bodyInterface = JoltBodyInterface();

    for (size_t i = 0; i < kinematicMoves.size();)
    {
        RigidBody* rigidBody = kinematicMoves[i];
        JPH::BodyID id = rigidBody->body->GetID();
        Vector3 position = rigidBody->GetNode()->WorldPosition();
        Quaternion rotation = rigidBody->GetNode()->WorldRotation();

        bodyInterface.MoveKinematic(id, ToJoltR(position), ToJolt(rotation), timeStep);

        // MoveKinematic sets the velocity required to reach the target during the step. Once it results in zero velocity the target has been reached
        // and the body no longer needs to be moved
        if (rigidBody->body->GetLinearVelocity().IsNearZero() && rigidBody->body->GetAngularVelocity().IsNearZero())
        {
            rigidBody->kinematicMoveQueued = false;
            kinematicMoves[i] = kinematicMoves.back();
            kinematicMoves.pop_back();
        }
        else
            ++i;
    }
}

void PhysicsWorld::ClearContacts()
{
    // Jolt does not report contacts between two bodies that are both inactive (sleeping or static.) As they do not move, retain such contacts
    // from the previous update, and clear the others, which will be reported again if they still exist
    size_t numRetained = 0;

    for (auto it = bodiesWithContacts.begin(); it != bodiesWithContacts.end(); ++it)
    {
        RigidBody* rigidBody = *it;
        std::vector<PhysicsContact>& contacts = rigidBody->contacts;
        bool active = rigidBody->body->IsActive();

        for (auto cIt = contacts.begin(); cIt != contacts.end();)
        {
            if (active || cIt->otherBody->body->IsActive())
                cIt = contacts.erase(cIt);
            else
            {
                cIt->isNew = false;
                ++cIt;
            }
        }

        if (contacts.empty())
            rigidBody->contactListIndex = -1;
        else
        {
            rigidBody->contactListIndex = (int)numRetained;
            bodiesWithContacts[numRetained++] = rigidBody;
        }
    }

    bodiesWithContacts.resize(numRetained);
}

void PhysicsWorld::ProcessContacts()
{
    ZoneScoped;

    std::vector<JPH::uint64>& currentPairs = contactListener->currentPairs;
    currentPairs.clear();

    for (auto tIt = contactListener->threadRecords.begin(); tIt != contactListener->threadRecords.end(); ++tIt)
    {
        std::vector<ContactRecord>& records = *tIt;
        for (auto it = records.begin(); it != records.end(); ++it)
        {
            // The Jolt normal points from the first body towards the second, while the stored normal should point towards the receiving body
            AddContact(it->body1, it->body2, it->position, -it->normal, it->isNew);
            AddContact(it->body2, it->body1, it->position, it->normal, it->isNew);
            currentPairs.push_back(it->pairKey);
        }
        records.clear();
    }

    std::sort(currentPairs.begin(), currentPairs.end());
    currentPairs.erase(std::unique(currentPairs.begin(), currentPairs.end()), currentPairs.end());
    contactListener->prevPairs.swap(currentPairs);
}

void PhysicsWorld::AddContact(RigidBody* rigidBody, RigidBody* otherBody, const Vector3& position, const Vector3& normal, bool isNew)
{
    std::vector<PhysicsContact>& contacts = rigidBody->contacts;
    if (rigidBody->contactListIndex < 0)
    {
        rigidBody->contactListIndex = (int)bodiesWithContacts.size();
        bodiesWithContacts.push_back(rigidBody);
    }

    // Contacts to the same body from several sub-shapes or simulation steps are merged, retaining the latest position and normal
    for (auto it = contacts.begin(); it != contacts.end(); ++it)
    {
        if (it->otherBody == otherBody)
        {
            it->position = position;
            it->normal = normal;
            it->isNew |= isNew;
            return;
        }
    }

    PhysicsContact contact;
    contact.otherBody = otherBody;
    contact.position = position;
    contact.normal = normal;
    contact.isNew = isNew;
    contacts.push_back(contact);
}

void PhysicsWorld::RemoveContacts(RigidBody* rigidBody)
{
    // Contacts are stored symmetrically, so only the bodies this body has contacts to need to be checked
    for (auto it = rigidBody->contacts.begin(); it != rigidBody->contacts.end(); ++it)
    {
        std::vector<PhysicsContact>& otherContacts = it->otherBody->contacts;
        for (auto oIt = otherContacts.begin(); oIt != otherContacts.end(); ++oIt)
        {
            if (oIt->otherBody == rigidBody)
            {
                otherContacts.erase(oIt);
                break;
            }
        }
    }

    rigidBody->contacts.clear();

    if (rigidBody->contactListIndex >= 0)
    {
        RigidBody* last = bodiesWithContacts.back();
        bodiesWithContacts[rigidBody->contactListIndex] = last;
        last->contactListIndex = rigidBody->contactListIndex;
        bodiesWithContacts.pop_back();
        rigidBody->contactListIndex = -1;
    }
}

const JPH::GroupFilter* PhysicsWorld::CollisionFilter()
{
    return &collisionLayerFilter;
}

JPH::Shape* PhysicsWorld::ModelShape(Model* model, int lodLevel, bool convex)
{
    if (!model)
        return nullptr;

    ModelShapeCache::Key key(model, lodLevel, convex);
    auto it = modelShapes->entries.find(key);
    if (it != modelShapes->entries.end())
    {
        if (it->second.model.Get() == model)
            return it->second.shape;
        // Stale entry from a destroyed model at the same address
        modelShapes->entries.erase(it);
    }

    ZoneScoped;

    JPH::Shape::ShapeResult shapeResult;

    if (convex)
    {
        JPH::Array<JPH::Vec3> points;

        for (uint32_t i = 0; i < model->NumGeometries(); ++i)
        {
            const std::vector<RefPtr<Geometry> >& lodGeometries = model->LodGeometries(i);
            if (lodGeometries.empty())
                continue;

            Geometry* geom = lodGeometries[Clamp(lodLevel, 0, (int)lodGeometries.size() - 1)];
            if (!geom || !geom->cpuPositionData || !geom->cpuIndexData)
                continue;

            // Use each referenced vertex only once
            std::vector<uint32_t> indices;
            indices.reserve(geom->drawCount);
            for (uint32_t j = 0; j < geom->drawCount; ++j)
                indices.push_back(ReadIndex(geom->cpuIndexData.Get(), geom->cpuIndexSize, geom->cpuDrawStart + j));
            std::sort(indices.begin(), indices.end());
            indices.erase(std::unique(indices.begin(), indices.end()), indices.end());

            for (auto iIt = indices.begin(); iIt != indices.end(); ++iIt)
                points.push_back(ToJolt(geom->cpuPositionData[*iIt]));
        }

        if (points.empty())
        {
            LOGERROR("Model " + model->Name() + " has no CPU-side geometry data for convex shape");
            return nullptr;
        }

        JPH::ConvexHullShapeSettings settings(points);
        shapeResult = settings.Create();
    }
    else
    {
        JPH::VertexList vertices;
        JPH::IndexedTriangleList triangles;

        for (uint32_t i = 0; i < model->NumGeometries(); ++i)
        {
            const std::vector<RefPtr<Geometry> >& lodGeometries = model->LodGeometries(i);
            if (lodGeometries.empty())
                continue;

            Geometry* geom = lodGeometries[Clamp(lodLevel, 0, (int)lodGeometries.size() - 1)];
            if (!geom || !geom->cpuPositionData || !geom->cpuIndexData || geom->drawCount < 3)
                continue;

            // Copy only the vertex range referenced by this geometry
            uint32_t minIndex = M_MAX_UINT;
            uint32_t maxIndex = 0;
            for (uint32_t j = 0; j < geom->drawCount; ++j)
            {
                uint32_t index = ReadIndex(geom->cpuIndexData.Get(), geom->cpuIndexSize, geom->cpuDrawStart + j);
                if (index < minIndex)
                    minIndex = index;
                if (index > maxIndex)
                    maxIndex = index;
            }

            uint32_t vertexStart = (uint32_t)vertices.size();
            for (uint32_t j = minIndex; j <= maxIndex; ++j)
            {
                const Vector3& position = geom->cpuPositionData[j];
                vertices.push_back(JPH::Float3(position.x, position.y, position.z));
            }

            for (size_t j = 0; j + 2 < geom->drawCount; j += 3)
            {
                uint32_t i1 = ReadIndex(geom->cpuIndexData.Get(), geom->cpuIndexSize, geom->cpuDrawStart + j) - minIndex + vertexStart;
                uint32_t i2 = ReadIndex(geom->cpuIndexData.Get(), geom->cpuIndexSize, geom->cpuDrawStart + j + 1) - minIndex + vertexStart;
                uint32_t i3 = ReadIndex(geom->cpuIndexData.Get(), geom->cpuIndexSize, geom->cpuDrawStart + j + 2) - minIndex + vertexStart;
                // Store the submesh index as triangle user data for possible later use
                triangles.push_back(JPH::IndexedTriangle(i1, i2, i3, 0, (JPH::uint)i));
            }
        }

        if (triangles.empty())
        {
            LOGERROR("Model " + model->Name() + " has no CPU-side geometry data for triangle mesh shape");
            return nullptr;
        }

        JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
        shapeResult = settings.Create();
    }

    if (shapeResult.HasError())
    {
        LOGERRORF("Failed to create %s shape from model %s: %s", convex ? "convex" : "triangle mesh", model->Name().c_str(), shapeResult.GetError().c_str());
        return nullptr;
    }

    ModelShapeCache::Entry& entry = modelShapes->entries[key];
    entry.model = model;
    entry.shape = shapeResult.Get();
    return entry.shape;
}

JPH::BodyInterface& PhysicsWorld::JoltBodyInterface() const
{
    return physicsSystem->GetBodyInterfaceNoLock();
}

void ApplyTransformsTask::Run(uint32_t /*threadIndex*/)
{
    ZoneScopedN("ApplyTransforms");

    JPH::BodyInterface& bodyInterface = world->JoltBodyInterface();
    float t = Clamp(world->timeAccumulator / world->timeStep, 0.0f, 1.0f);

    for (RigidBody** ptr = start; ptr < end; ++ptr)
    {
        RigidBody* rigidBody = *ptr;
        // Process parented rigidbodies separately in a poststep
        if (world->scene->localTransforms[rigidBody->Id()].parentId)
            continue;

        rigidBody->InterpolateAndApplyTransform(bodyInterface, t);
    }

    world->pendingApplyTransformsTasks.fetch_sub(1);
}

