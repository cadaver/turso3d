// For conditions of distribution and use, see copyright notice in License.txt

#include "JoltUtils.h"
#include "PhysicsWorld.h"
#include "RigidBody.h"
#include "../IO/Log.h"
#include "../Math/Matrix3x4.h"
#include "../Render/Model.h"
#include "../Resource/ResourceRef.h"
#include "../Resource/Cache.h"
#include "../Scene/Node.h"
#include "../Scene/Scene.h"

#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Constraints/ConeConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#include <algorithm>

static const float MIN_SHAPE_SIZE = 0.001f;
static const float DEFAULT_FRICTION = 0.2f;
static const float DEFAULT_RESTITUTION = 0.0f;
static const uint32_t CONSTRAINT_ATTR_SIZE = 28;

static void EraseOne(std::vector<RigidBody*>& vec, RigidBody* value)
{
    auto it = std::find(vec.begin(), vec.end(), value);
    if (it != vec.end())
    {
        *it = vec.back();
        vec.pop_back();
    }
}

static Vector3 Perpendicular(const Vector3& v)
{
    // Cross with the world axis least aligned with the vector
    Vector3 a = v.Abs();
    const Vector3& other = (a.x <= a.y && a.x <= a.z) ? Vector3::RIGHT : (a.y <= a.z ? Vector3::UP : Vector3::FORWARD);
    return v.CrossProduct(other).Normalized();
}

static void ActivateConstrainedBodies(JPH::BodyInterface& bodyInterface, JPH::Body* body1, JPH::Body* body2)
{
    if (body1 && !body1->IsStatic())
        bodyInterface.ActivateBody(body1->GetID());
    if (body2 && !body2->IsStatic())
        bodyInterface.ActivateBody(body2->GetID());
}

RigidBody::RigidBody() :
    world(nullptr),
    body(nullptr),
    shapeModelLod(0),
    shapeSize(Vector3::ZERO),
    shapePosition(Vector3::ZERO),
    shapeRotation(Quaternion::IDENTITY),
    shapeWorldScale(Vector3::ONE),
    prevPosition(Vector3::ZERO),
    prevRotation(Quaternion::IDENTITY),
    mass(0.0f),
    friction(DEFAULT_FRICTION),
    restitution(DEFAULT_RESTITUTION),
    collisionLayer(DEFAULT_COLLISION_LAYER),
    collisionMask(DEFAULT_COLLISION_MASK),
    contactListIndex(-1),
    shapeType(SHAPE_NONE),
    kinematic(false),
    kinematicMoveQueued(false),
    interpolated(false),
    axisMask(AXIS_ALL)
{
}

RigidBody::~RigidBody()
{
    // Remove constraints in both directions so that the scene can be destroyed in any order
    RemoveAllConstraints();
    while (!constraintOwners.empty())
        constraintOwners.back()->RemoveConstraintsTo(this);

    if (world)
        world->RemoveRigidBody(this);
}

void RigidBody::Register()
{
    RegisterType<RigidBody>();
    RegisterAttribute("kinematic", &RigidBody::IsKinematic, &RigidBody::SetKinematic, false);
    RegisterAttribute("axisMask", &RigidBody::AxisMask, &RigidBody::SetAxisMask, AXIS_ALL);
    RegisterAttribute("mass", &RigidBody::Mass, &RigidBody::SetMass, 0.0f);
    RegisterAttribute("friction", &RigidBody::Friction, &RigidBody::SetFriction, DEFAULT_FRICTION)->SetRange(0.0f, 1.0f);
    RegisterAttribute("restitution", &RigidBody::Restitution, &RigidBody::SetRestitution, DEFAULT_RESTITUTION)->SetRange(0.0f, 1.0f);
    // Reading this attribute sets all shape parameters at once and triggers the Jolt body creation, which is the heavy operation
    RegisterMixedRefAttribute("shape", &RigidBody::ShapeAttr, &RigidBody::SetShapeAttr);
    // These attributes are registered last because they are applied to the existing Jolt body without recreating it
    RegisterAttribute("collisionLayer", &RigidBody::CollisionLayer, &RigidBody::SetCollisionLayer, DEFAULT_COLLISION_LAYER);
    RegisterAttribute("collisionMask", &RigidBody::CollisionMask, &RigidBody::SetCollisionMask, DEFAULT_COLLISION_MASK);
    RegisterMixedRefAttribute("linearVelocity", &RigidBody::LinearVelocity, &RigidBody::SetLinearVelocity, Vector3::ZERO);
    RegisterMixedRefAttribute("angularVelocity", &RigidBody::AngularVelocity, &RigidBody::SetAngularVelocity, Vector3::ZERO);
    // Constraints are registered last so that the body already exists. Constraints to other bodies are finished in PostLoad()
    RegisterMixedRefAttribute("constraints", &RigidBody::ConstraintsAttr, &RigidBody::SetConstraintsAttr);
}

void RigidBody::SetMass(float newMass)
{
    newMass = Max(newMass, 0.0f);
    if (newMass != mass)
    {
        mass = newMass;
        RecreateBody();
    }
}

void RigidBody::SetFriction(float friction_)
{
    friction = friction_;
    if (body)
        body->SetFriction(friction_);
    
}

void RigidBody::SetRestitution(float restitution_)
{
    restitution = restitution_;
    if (body)
        body->SetRestitution(restitution_);
}

void RigidBody::SetKinematic(bool enable)
{
    if (enable != kinematic)
    {
        kinematic = enable;
        RecreateBody();
    }
}

void RigidBody::SetAxisMask(uint8_t mask)
{
    if (mask != axisMask)
    {
        axisMask = mask;
        RecreateBody();
    }
}

void RigidBody::SetBoxShape(const Vector3& size, const Vector3& position, const Quaternion& rotation)
{
    SetShape(SHAPE_BOX, size, nullptr, M_MAX_INT, position, rotation);
}

void RigidBody::SetCapsuleShape(const Vector3& size, const Vector3& position, const Quaternion& rotation)
{
    SetShape(SHAPE_CAPSULE, size, nullptr, M_MAX_INT, position, rotation);
}

void RigidBody::SetCylinderShape(const Vector3& size, const Vector3& position, const Quaternion& rotation)
{
    SetShape(SHAPE_CYLINDER, size, nullptr, M_MAX_INT, position, rotation);
}

void RigidBody::SetSphereShape(float diameter, const Vector3& position)
{
    SetShape(SHAPE_SPHERE, Vector3(diameter, diameter, diameter), nullptr, M_MAX_INT, position);
}

void RigidBody::SetConvexShape(Model* model, const Vector3& modelScale, int lodLevel)
{
    if (model)
        SetShape(SHAPE_CONVEX, modelScale, model, lodLevel);
    else
        RemoveShape();
}

void RigidBody::SetTriangleShape(Model* model, const Vector3& modelScale, int lodLevel)
{
    if (model)
        SetShape(SHAPE_TRIANGLEMESH, modelScale, model, lodLevel);
    else
        RemoveShape();
}

void RigidBody::RemoveShape()
{
    SetShape(SHAPE_NONE, Vector3::ZERO, nullptr);
}

void RigidBody::SetCollisionLayer(uint32_t layer)
{
    if (layer != collisionLayer)
    {
        collisionLayer = layer;
        ApplyCollisionFilter();
    }
}

void RigidBody::SetCollisionMask(uint32_t mask)
{
    if (mask != collisionMask)
    {
        collisionMask = mask;
        ApplyCollisionFilter();
    }
}

size_t RigidBody::CreatePointConstraint(RigidBody* otherBody, const Vector3& position, bool collide)
{
    return AddConstraint(CONSTRAINT_POINT, otherBody, position, Vector3::ZERO, Vector3::ZERO, 0.0f, 0.0f, 0.0f, 0.0f, collide);
}

size_t RigidBody::CreateHingeConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis, float minAngle, float maxAngle, float maxFriction, bool collide)
{
    return AddConstraint(CONSTRAINT_HINGE, otherBody, position, axis, otherAxis, Clamp(minAngle, -180.0f, 0.0f), Clamp(maxAngle, 0.0f, 180.0f), 0.0f, maxFriction, collide);
}

size_t RigidBody::CreateSliderConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis, float minDistance, float maxDistance, float maxFriction, bool collide)
{
    return AddConstraint(CONSTRAINT_SLIDER, otherBody, position, axis, otherAxis, Min(minDistance, 0.0f), Max(maxDistance, 0.0f), 0.0f, maxFriction, collide);
}

size_t RigidBody::CreateConeConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis, float coneAngle, bool collide)
{
    return AddConstraint(CONSTRAINT_CONE, otherBody, position, axis, otherAxis, 0.0f, 0.0f, Clamp(coneAngle, 0.0f, 180.0f), 0.0f, collide);
}

size_t RigidBody::CreateSwingTwistConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis, float coneAngle, float minTwistAngle, float maxTwistAngle,
    float maxFriction, bool collide)
{
    return AddConstraint(CONSTRAINT_SWINGTWIST, otherBody, position, axis, otherAxis, Clamp(minTwistAngle, -180.0f, 0.0f), Clamp(maxTwistAngle, 0.0f, 180.0f),
        Clamp(coneAngle, 0.0f, 180.0f), maxFriction, collide);
}

void RigidBody::SetConstraintMotor(size_t index, ConstraintMotorMode mode, float target, float maxForce)
{
    if (index >= constraints.size())
        return;

    PhysicsConstraint& constraint = constraints[index];
    if (constraint.type != CONSTRAINT_HINGE && constraint.type != CONSTRAINT_SLIDER)
    {
        LOGWARNING("Motor is only supported for hinge and slider constraints");
        return;
    }

    constraint.motorMode = mode;
    constraint.motorTarget = target;
    constraint.motorMaxForce = Max(maxForce, 0.0f);
    ApplyMotor(constraint);
}

void RigidBody::RemoveConstraint(size_t index)
{
    if (index >= constraints.size())
        return;

    ReleaseJoltConstraint(constraints[index]);
    UnregisterConstraint(constraints[index]);
    constraints.erase(constraints.begin() + index);
}

void RigidBody::RemoveAllConstraints()
{
    while (!constraints.empty())
        RemoveConstraint(constraints.size() - 1);
}

void RigidBody::SetLinearVelocity(const Vector3& linearVelocity)
{
    if (body && !body->IsStatic())
        world->JoltBodyInterface().SetLinearVelocity(body->GetID(), ToJolt(linearVelocity));
}

void RigidBody::SetAngularVelocity(const Vector3& angularVelocity)
{
    if (body && !body->IsStatic())
        world->JoltBodyInterface().SetAngularVelocity(body->GetID(), ToJolt(angularVelocity));
}

void RigidBody::AddForce(const Vector3& force)
{
    if (body && body->IsDynamic())
        world->JoltBodyInterface().AddForce(body->GetID(), ToJolt(force), JPH::EActivation::Activate);
}

void RigidBody::AddForce(const Vector3& force, const Vector3& offset)
{
    if (body && body->IsDynamic())
        world->JoltBodyInterface().AddForce(body->GetID(), ToJolt(force), body->GetPosition() + ToJolt(offset), JPH::EActivation::Activate);
}

void RigidBody::AddTorque(const Vector3& torque)
{
    if (body && body->IsDynamic())
        world->JoltBodyInterface().AddTorque(body->GetID(), ToJolt(torque), JPH::EActivation::Activate);
}

void RigidBody::AddImpulse(const Vector3& impulse)
{
    if (body && body->IsDynamic())
        world->JoltBodyInterface().AddImpulse(body->GetID(), ToJolt(impulse));
}

void RigidBody::Activate()
{
    if (body && !body->IsStatic())
        world->JoltBodyInterface().ActivateBody(body->GetID());
}

void RigidBody::ApplyNodeTransform()
{
    if (!body)
        return;

    Node* node = GetNode();
    const Matrix3x4& worldTransform = node->WorldTransform();
    Vector3 bodyPosition, bodyScale;
    Quaternion bodyRotation;
    worldTransform.Decompose(bodyPosition, bodyRotation, bodyScale);
    bodyRotation.Normalize(); // May be inexact if parent nodes have non-uniform scale

    // Scale change requires recreating the shape
    if (!bodyScale.Equals(shapeWorldScale, 0.0001f))
    {
        RecreateBody();
        return;
    }

    // Kinematic bodies are moved during the simulation steps to give them correct velocities
    if (body->IsKinematic())
    {
        world->QueueKinematicMove(this);
        return;
    }

    world->JoltBodyInterface().SetPositionAndRotation(body->GetID(), ToJoltR(bodyPosition), ToJolt(bodyRotation),
        body->IsStatic() ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);

    // The body was teleported, so do not interpolate from the old position
    prevPosition = bodyPosition;
    prevRotation = bodyRotation;
}

void RigidBody::ApplyNodeRotation()
{
    if (!body)
        return;

    Node* node = GetNode();
    Quaternion bodyRotation = node->WorldRotation();

    // Kinematic bodies are moved during the simulation steps to give them correct velocities
    if (body->IsKinematic())
    {
        world->QueueKinematicMove(this);
        return;
    }

    world->JoltBodyInterface().SetRotation(body->GetID(), ToJolt(bodyRotation),
        body->IsStatic() ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);

    prevRotation = bodyRotation;
}

Vector3 RigidBody::LinearVelocity() const
{
    return body ? ToVector3(body->GetLinearVelocity()) : Vector3::ZERO;
}

Vector3 RigidBody::AngularVelocity() const
{
    return body ? ToVector3(body->GetAngularVelocity()) : Vector3::ZERO;
}

bool RigidBody::IsActive() const
{
    return body ? body->IsActive() : false;
}

Model* RigidBody::ShapeModel() const
{
    return shapeModel.Get();
}

void RigidBody::SetShape(CollisionShapeType type, const Vector3& size, Model* model, int lodLevel, const Vector3& position, const Quaternion& rotation)
{
    shapeType = type;
    shapeSize = size;
    shapeModel = model;
    shapeModelLod = Clamp(lodLevel, 0, model ? (int)model->NumLodLevels() - 1 : 0);

    // Offset is only supported for primitive shapes. Sphere rotation is meaningless, so leave it out to avoid an unnecessary decorator shape
    bool isPrimitive = type == SHAPE_BOX || type == SHAPE_SPHERE || type == SHAPE_CAPSULE || type == SHAPE_CYLINDER;
    shapePosition = isPrimitive ? position : Vector3::ZERO;
    shapeRotation = (isPrimitive && type != SHAPE_SPHERE) ? rotation.Normalized() : Quaternion::IDENTITY;
    // Snap near-identity rotation to exact identity so that the fast path is used
    if (shapeRotation.Equals(Quaternion::IDENTITY) || shapeRotation.Equals(-Quaternion::IDENTITY))
        shapeRotation = Quaternion::IDENTITY;
    RecreateBody();
}

void RigidBody::CreateBody(const Vector3& linearVelocity, const Vector3& angularVelocity)
{
    if (body || !world || shapeType == SHAPE_NONE)
        return;

    Node* node = GetNode();
    const Matrix3x4& worldTransform = node->WorldTransform();
    Vector3 bodyPosition, bodyScale;
    Quaternion bodyRotation;
    worldTransform.Decompose(bodyPosition, bodyRotation, bodyScale);
    bodyRotation.Normalize(); // May be inexact if parent nodes have non-uniform scale
    Vector3 absScale = bodyScale.Abs();

    // With a rotation offset, express the node's scale along the shape's own axes. This is exact for uniform scale
    // and for axis-aligned rotations, and an approximation for non-uniform scale with arbitrary rotation
    if (shapeRotation != Quaternion::IDENTITY)
    {
        Matrix3 rot = shapeRotation.RotationMatrix();
        absScale = Vector3(
            (bodyScale * Vector3(rot.m00, rot.m10, rot.m20)).Length(),
            (bodyScale * Vector3(rot.m01, rot.m11, rot.m21)).Length(),
            (bodyScale * Vector3(rot.m02, rot.m12, rot.m22)).Length()
        );
    }

    JPH::Shape::ShapeResult shapeResult;

    switch (shapeType)
    {
    case SHAPE_BOX:
        {
            Vector3 halfExtents = 0.5f * shapeSize * absScale;
            halfExtents = Vector3(Max(halfExtents.x, MIN_SHAPE_SIZE), Max(halfExtents.y, MIN_SHAPE_SIZE), Max(halfExtents.z, MIN_SHAPE_SIZE));
            float convexRadius = Min(JPH::cDefaultConvexRadius, Min(halfExtents.x, Min(halfExtents.y, halfExtents.z)));
            shapeResult = JPH::BoxShapeSettings(ToJolt(halfExtents), convexRadius).Create();
        }
        break;

    case SHAPE_SPHERE:
        {
            float radius = Max(0.5f * shapeSize.x * Max(absScale.x, Max(absScale.y, absScale.z)), MIN_SHAPE_SIZE);
            shapeResult = JPH::SphereShapeSettings(radius).Create();
        }
        break;

    case SHAPE_CAPSULE:
        {
            float radius = Max(0.5f * shapeSize.x * Max(absScale.x, absScale.z), MIN_SHAPE_SIZE);
            float halfHeight = 0.5f * shapeSize.y * absScale.y - radius;
            // If the capsule has no cylindrical part, it is a sphere
            if (halfHeight >= MIN_SHAPE_SIZE)
                shapeResult = JPH::CapsuleShapeSettings(halfHeight, radius).Create();
            else
                shapeResult = JPH::SphereShapeSettings(radius).Create();
        }
        break;

    case SHAPE_CYLINDER:
        {
            float radius = Max(0.5f * shapeSize.x * Max(absScale.x, absScale.z), MIN_SHAPE_SIZE);
            float halfHeight = Max(0.5f * shapeSize.y * absScale.y, MIN_SHAPE_SIZE);
            float convexRadius = Min(JPH::cDefaultConvexRadius, Min(radius, halfHeight));
            shapeResult = JPH::CylinderShapeSettings(halfHeight, radius, convexRadius).Create();
        }
        break;

    case SHAPE_CONVEX:
    case SHAPE_TRIANGLEMESH:
        {
            JPH::Shape* modelShape = world->ModelShape(shapeModel, shapeModelLod, shapeType == SHAPE_CONVEX);
            if (!modelShape)
                return;

            // Model shapes are cached in unscaled form, so apply scaling with a decorator shape when needed
            Vector3 totalScale = shapeSize * bodyScale;
            if (totalScale.Equals(Vector3::ONE))
                shapeResult.Set(modelShape);
            else
                shapeResult.Set(new JPH::ScaledShape(modelShape, ToJolt(totalScale)));
        }
        break;

    default:
        return;
    }

    // Wrap the shape into a decorator shape if it is offset from the node. Body position stays at the node position,
    // so the transform sync between node and body works the same as without offset
    if (!shapeResult.HasError() && HasShapeOffset())
        shapeResult = JPH::RotatedTranslatedShapeSettings(ToJolt(shapePosition * bodyScale), ToJolt(shapeRotation), shapeResult.Get()).Create();

    if (shapeResult.HasError())
    {
        LOGERROR("Failed to create collision shape for rigid body: " + std::string(shapeResult.GetError().c_str()));
        return;
    }

    JPH::EMotionType motionType = kinematic ? JPH::EMotionType::Kinematic : (mass > 0.0f ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static);
    JPH::ObjectLayer objectLayer = motionType == JPH::EMotionType::Static ? PhysicsLayers::NON_MOVING : PhysicsLayers::MOVING;

    if (motionType == JPH::EMotionType::Dynamic && shapeType == SHAPE_TRIANGLEMESH)
        LOGWARNING("Triangle mesh shapes should only be used for static or kinematic rigid bodies");

    JPH::BodyCreationSettings settings(shapeResult.Get(), ToJoltR(bodyPosition), ToJolt(bodyRotation), motionType, objectLayer);
    settings.mUserData = (JPH::uint64)(uintptr_t)this;
    settings.mCollisionGroup = JPH::CollisionGroup(PhysicsWorld::CollisionFilter(), collisionLayer, collisionMask);
    settings.mFriction = friction;
    settings.mRestitution = restitution;
    settings.mAllowedDOFs = (JPH::EAllowedDOFs)axisMask;
    if (motionType == JPH::EMotionType::Dynamic)
    {
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = mass;
        settings.mLinearVelocity = ToJolt(linearVelocity);
        settings.mAngularVelocity = ToJolt(angularVelocity);
    }

    JPH::BodyInterface& bodyInterface = world->JoltBodyInterface();
    body = bodyInterface.CreateBody(settings);
    if (!body)
    {
        LOGERROR("Failed to create rigid body, maximum amount of bodies reached");
        return;
    }

    bodyInterface.AddBody(body->GetID(), motionType == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    ++world->numBodiesAddedSinceOptimize;

    shapeWorldScale = bodyScale;
    prevPosition = bodyPosition;
    prevRotation = bodyRotation;

    // Create constraints that were waiting for this body
    CreateJoltConstraints();
    for (auto it = constraintOwners.begin(); it != constraintOwners.end(); ++it)
        (*it)->CreateJoltConstraints();
}

void RigidBody::ReleaseBody()
{
    if (!body)
        return;

    // Constraints must be removed before the Jolt bodies they refer to. They are recreated along with the body
    for (auto it = constraints.begin(); it != constraints.end(); ++it)
        ReleaseJoltConstraint(*it);
    for (auto it = constraintOwners.begin(); it != constraintOwners.end(); ++it)
        (*it)->ReleaseJoltConstraintsTo(this);

    world->RemoveFromQueues(this);
    world->RemoveContacts(this);

    JPH::BodyInterface& bodyInterface = world->JoltBodyInterface();
    JPH::BodyID bodyId = body->GetID();
    bodyInterface.RemoveBody(bodyId);
    bodyInterface.DestroyBody(bodyId);
    body = nullptr;
}

void RigidBody::RecreateBody()
{
    Vector3 linearVelocity = LinearVelocity();
    Vector3 angularVelocity = AngularVelocity();

    ReleaseBody();
    CreateBody(linearVelocity, angularVelocity);
}

void RigidBody::ApplyCollisionFilter()
{
    if (!body)
        return;

    body->SetCollisionGroup(JPH::CollisionGroup(PhysicsWorld::CollisionFilter(), collisionLayer, collisionMask));
    // Wake up so that the new filtering takes effect, for example to fall through a body that is no longer collided with
    if (!body->IsStatic())
        world->JoltBodyInterface().ActivateBody(body->GetID());
}

void RigidBody::InterpolateAndApplyTransform(JPH::BodyInterface& bodyInterface, float t)
{
    JPH::BodyID bodyId = body->GetID();
    JPH::RVec3 joltPosition;
    JPH::Quat joltRotation;
    bodyInterface.GetPositionAndRotation(bodyId, joltPosition, joltRotation);
    Vector3 position = ToVector3(joltPosition);
    Quaternion rotation = ToQuaternion(joltRotation);

    bool active = body->IsActive();
    // If the body went to sleep, snap to the final position and stop interpolating it
    if (!active)
    {
        prevPosition = position;
        prevRotation = rotation;
    }

    ApplyTransform(prevPosition.Lerp(position, t), prevRotation.Slerp(rotation, t));
}

void RigidBody::ApplyTransform(const Vector3& newPosition, const Quaternion& newRotation)
{
    Node* node = GetNode();
    Node* parentNode = node->Parent();

    if (parentNode)
    {
        Matrix3x4 parentWorldTransformInverse = parentNode->WorldTransform().Inverse();
        node->SetTransform(parentWorldTransformInverse * newPosition, parentWorldTransformInverse.Rotation() * newRotation);
    }
    else
        node->SetTransform(newPosition, newRotation);
}

void RigidBody::SetShapeAttr(const JSONValue& value)
{
    if (value.Size() < 6)
        return;

    // Shape offset is optional for compatibility with data saved before it was added
    Vector3 position = Vector3::ZERO;
    Quaternion rotation = Quaternion::IDENTITY;
    if (value.Size() >= 13)
    {
        position = Vector3((float)value[6].GetNumber(), (float)value[7].GetNumber(), (float)value[8].GetNumber());
        rotation = Quaternion((float)value[9].GetNumber(), (float)value[10].GetNumber(), (float)value[11].GetNumber(), (float)value[12].GetNumber());
    }

    SetShape((CollisionShapeType)value[0].GetNumber(), Vector3((float)value[1].GetNumber(), (float)value[2].GetNumber(), (float)value[3].GetNumber()),
        Cache::Load<Model>(ResourceRef(value[4].GetString()).name), (int)value[5].GetNumber(), position, rotation);
}

JSONValue RigidBody::ShapeAttr() const
{
    JSONValue shape;
    shape.Push((int)shapeType);
    shape.Push(shapeSize.x);
    shape.Push(shapeSize.y);
    shape.Push(shapeSize.z);
    shape.Push(ResourceRef(Model::TypeIdStatic(), ResourceName(shapeModel)).ToString());
    shape.Push(shapeModelLod);
    // Write offset only when non-identity to keep scene files compact
    if (HasShapeOffset())
    {
        shape.Push(shapePosition.x);
        shape.Push(shapePosition.y);
        shape.Push(shapePosition.z);
        shape.Push(shapeRotation.w);
        shape.Push(shapeRotation.x);
        shape.Push(shapeRotation.y);
        shape.Push(shapeRotation.z);
    }

    return shape;
}

void RigidBody::SetConstraintsAttr(const JSONValue& value)
{
    RemoveAllConstraints();

    const JSONArray& constraintArray = value.GetArray();
    for (auto it = constraintArray.begin(); it != constraintArray.end(); ++it)
    {
        const JSONValue& v = *it;
        if (v.Size() < CONSTRAINT_ATTR_SIZE)
            continue;

        uint32_t idx = 0;
        auto readFloat = [&]() { return (float)v[idx++].GetNumber(); };
        auto readVector3 = [&]() { Vector3 ret; ret.x = readFloat(); ret.y = readFloat(); ret.z = readFloat(); return ret; };

        PhysicsConstraint constraint;
        constraint.type = (ConstraintType)(int)v[idx++].GetNumber();
        constraint.otherBody = nullptr;
        // Node ID 0 means constrained to the world. Other IDs are resolved after scene load
        constraint.pendingOtherId = (uint32_t)v[idx++].GetNumber();
        constraint.position1 = readVector3();
        constraint.axis1 = readVector3();
        constraint.normal1 = readVector3();
        constraint.position2 = readVector3();
        constraint.axis2 = readVector3();
        constraint.normal2 = readVector3();
        constraint.minLimit = readFloat();
        constraint.maxLimit = readFloat();
        constraint.coneAngle = readFloat();
        constraint.friction = readFloat();
        constraint.motorMode = (ConstraintMotorMode)(int)v[idx++].GetNumber();
        constraint.motorTarget = readFloat();
        constraint.motorMaxForce = readFloat();
        constraint.collide = v[idx++].GetBool();
        constraint.joltConstraint = nullptr;

        constraints.push_back(constraint);
    }

    // Constraints to the world can be created immediately
    CreateJoltConstraints();
}

JSONValue RigidBody::ConstraintsAttr() const
{
    JSONValue ret;

    for (auto it = constraints.begin(); it != constraints.end(); ++it)
    {
        const PhysicsConstraint& constraint = *it;

        JSONValue v;
        auto writeVector3 = [&](const Vector3& vec) { v.Push(vec.x); v.Push(vec.y); v.Push(vec.z); };

        v.Push((int)constraint.type);
        v.Push(constraint.otherBody ? constraint.otherBody->Id() : constraint.pendingOtherId);
        writeVector3(constraint.position1);
        writeVector3(constraint.axis1);
        writeVector3(constraint.normal1);
        writeVector3(constraint.position2);
        writeVector3(constraint.axis2);
        writeVector3(constraint.normal2);
        v.Push(constraint.minLimit);
        v.Push(constraint.maxLimit);
        v.Push(constraint.coneAngle);
        v.Push(constraint.friction);
        v.Push((int)constraint.motorMode);
        v.Push(constraint.motorTarget);
        v.Push(constraint.motorMaxForce);
        v.Push(constraint.collide);
        ret.Push(v);
    }

    return ret;
}

size_t RigidBody::AddConstraint(ConstraintType type, RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis, float minLimit, float maxLimit,
    float coneAngle, float maxFriction, bool collide)
{
    if (otherBody == this)
    {
        LOGERROR("Can not create constraint to self");
        return M_MAX_UINT;
    }

    if (otherBody && otherBody->scene != scene)
    {
        LOGERROR("Can not add constraint to body in another scene");
        return M_MAX_UINT;
    }

    Matrix3x4 worldTransform = GetNode()->WorldTransform();
    Vector3 bodyPosition, bodyScale;
    Quaternion bodyRotation;
    worldTransform.Decompose(bodyPosition, bodyRotation, bodyScale);

    Vector3 localAxis = axis.Length() > M_EPSILON ? axis.Normalized() : Vector3::UP;
    Vector3 localNormal = Perpendicular(localAxis);
    Vector3 worldPosition = worldTransform * position;
    Vector3 worldAxis = bodyRotation * localAxis;
    Vector3 worldNormal = bodyRotation * localNormal;

    PhysicsConstraint constraint;
    constraint.type = type;
    constraint.otherBody = otherBody;
    constraint.position1 = position * bodyScale;
    constraint.axis1 = localAxis;
    constraint.normal1 = localNormal;

    Vector3 localOtherAxis = otherAxis.Length() > M_EPSILON ? otherAxis.Normalized() : Vector3::ZERO;

    if (otherBody)
    {
        Vector3 otherPosition, otherScale;
        Quaternion otherRotation;
        otherBody->GetNode()->WorldTransform().Decompose(otherPosition, otherRotation, otherScale);
        Quaternion otherInverse = otherRotation.Inverse();

        constraint.position2 = otherInverse * (worldPosition - otherPosition);

        // If otherAxis specified for the other body's frame, use it. Else calculate from the own body's axis given and assume the current pose is the rest pose
        if (localOtherAxis != Vector3::ZERO)
        {
            constraint.axis2 = localOtherAxis;
            constraint.normal2 = Perpendicular(localOtherAxis);
            
            Vector3 otherWorldNormal = otherRotation * constraint.normal2;
            // Flip sign if got the angle wrong
            if (otherWorldNormal.Angle(worldNormal) > 90.0f)
                constraint.normal2 = -constraint.normal2;
        }
        else
        {
            constraint.axis2 = otherInverse * worldAxis;
            constraint.normal2 = otherInverse * worldNormal;
        }
    }
    else
    {
        constraint.position2 = worldPosition;
        constraint.axis2 = worldAxis;
        constraint.normal2 = worldNormal;
    }

    constraint.minLimit = minLimit;
    constraint.maxLimit = maxLimit;
    constraint.coneAngle = coneAngle;
    constraint.friction = Max(maxFriction, 0.0f);
    constraint.motorMode = MOTOR_OFF;
    constraint.motorTarget = 0.0f;
    constraint.motorMaxForce = M_MAX_FLOAT;
    constraint.collide = collide;
    constraint.joltConstraint = nullptr;
    constraint.pendingOtherId = 0;

    constraints.push_back(constraint);
    RegisterConstraint(constraints.back());
    CreateJoltConstraint(constraints.back());

    return constraints.size() - 1;
}

void RigidBody::RegisterConstraint(const PhysicsConstraint& constraint)
{
    RigidBody* otherBody = constraint.otherBody;
    if (!otherBody)
        return;

    otherBody->constraintOwners.push_back(this);
    if (!constraint.collide)
    {
        noCollideBodies.push_back(otherBody);
        otherBody->noCollideBodies.push_back(this);
    }
}

void RigidBody::UnregisterConstraint(const PhysicsConstraint& constraint)
{
    RigidBody* otherBody = constraint.otherBody;
    if (!otherBody)
        return;

    EraseOne(otherBody->constraintOwners, this);
    if (!constraint.collide)
    {
        EraseOne(noCollideBodies, otherBody);
        EraseOne(otherBody->noCollideBodies, this);
    }
}

void RigidBody::CreateJoltConstraints()
{
    for (auto it = constraints.begin(); it != constraints.end(); ++it)
        CreateJoltConstraint(*it);
}

void RigidBody::CreateJoltConstraint(PhysicsConstraint& constraint)
{
    if (constraint.joltConstraint || constraint.pendingOtherId || !body || !world)
        return;

    RigidBody* otherBody = constraint.otherBody;
    if (otherBody && !otherBody->body)
        return;

    JPH::Body& joltBody1 = *body;
    JPH::Body& joltBody2 = otherBody ? *otherBody->body : JPH::Body::sFixedToWorld;

    // Frames are stored relative to the body positions, but Jolt expects them relative to the centers of mass, which differ for example with shape offset
    JPH::Vec3 position1 = ToJolt(constraint.position1) - joltBody1.GetShape()->GetCenterOfMass();
    JPH::Vec3 position2 = ToJolt(constraint.position2) - (otherBody ? joltBody2.GetShape()->GetCenterOfMass() : JPH::Vec3::sZero());

    JPH::Constraint* joltConstraint = nullptr;

    switch (constraint.type)
    {
        case CONSTRAINT_POINT:
        {
            JPH::PointConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
            settings.mPoint1 = JPH::RVec3(position1);
            settings.mPoint2 = JPH::RVec3(position2);
            joltConstraint = settings.Create(joltBody1, joltBody2);
        }
        break;

    case CONSTRAINT_HINGE:
        {
            JPH::HingeConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
            settings.mPoint1 = JPH::RVec3(position1);
            settings.mHingeAxis1 = ToJolt(constraint.axis1);
            settings.mNormalAxis1 = ToJolt(constraint.normal1);
            settings.mPoint2 = JPH::RVec3(position2);
            settings.mHingeAxis2 = ToJolt(constraint.axis2);
            settings.mNormalAxis2 = ToJolt(constraint.normal2);
            settings.mLimitsMin = constraint.minLimit * M_DEGTORAD;
            settings.mLimitsMax = constraint.maxLimit * M_DEGTORAD;
            settings.mMaxFrictionTorque = constraint.friction;
            joltConstraint = settings.Create(joltBody1, joltBody2);
        }
        break;

    case CONSTRAINT_SLIDER:
        {
            JPH::SliderConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
            settings.mPoint1 = JPH::RVec3(position1);
            settings.mSliderAxis1 = ToJolt(constraint.axis1);
            settings.mNormalAxis1 = ToJolt(constraint.normal1);
            settings.mPoint2 = JPH::RVec3(position2);
            settings.mSliderAxis2 = ToJolt(constraint.axis2);
            settings.mNormalAxis2 = ToJolt(constraint.normal2);
            settings.mLimitsMin = constraint.minLimit;
            settings.mLimitsMax = constraint.maxLimit;
            settings.mMaxFrictionForce = constraint.friction;
            joltConstraint = settings.Create(joltBody1, joltBody2);
        }
        break;


    case CONSTRAINT_CONE:
        {
            JPH::ConeConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
            settings.mPoint1 = JPH::RVec3(position1);
            settings.mTwistAxis1 = ToJolt(constraint.axis1);
            settings.mPoint2 = JPH::RVec3(position2);
            settings.mTwistAxis2 = ToJolt(constraint.axis2);
            settings.mHalfConeAngle = constraint.coneAngle * M_DEGTORAD;
            joltConstraint = settings.Create(joltBody1, joltBody2);
        }
        break;

    case CONSTRAINT_SWINGTWIST:
        {
            JPH::SwingTwistConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
            settings.mPosition1 = JPH::RVec3(position1);
            settings.mTwistAxis1 = ToJolt(constraint.axis1);
            settings.mPlaneAxis1 = ToJolt(constraint.normal1);
            settings.mPosition2 = JPH::RVec3(position2);
            settings.mTwistAxis2 = ToJolt(constraint.axis2);
            settings.mPlaneAxis2 = ToJolt(constraint.normal2);
            settings.mNormalHalfConeAngle = constraint.coneAngle * M_DEGTORAD;
            settings.mPlaneHalfConeAngle = constraint.coneAngle * M_DEGTORAD;
            settings.mTwistMinAngle = constraint.minLimit * M_DEGTORAD;
            settings.mTwistMaxAngle = constraint.maxLimit * M_DEGTORAD;
            settings.mMaxFrictionTorque = constraint.friction;
            joltConstraint = settings.Create(joltBody1, joltBody2);
        }
        break;

    default:
        return;
    }

    if (!joltConstraint)
        return;

    joltConstraint->AddRef();
    world->physicsSystem->AddConstraint(joltConstraint);
    constraint.joltConstraint = joltConstraint;

    // Also wakes up the bodies so that the constraint takes effect
    ApplyMotor(constraint);
}

void RigidBody::ReleaseJoltConstraint(PhysicsConstraint& constraint)
{
    if (!constraint.joltConstraint)
        return;

    world->physicsSystem->RemoveConstraint(constraint.joltConstraint);
    constraint.joltConstraint->Release();
    constraint.joltConstraint = nullptr;

    // Wake up the bodies so that they react to the constraint being gone
    ActivateConstrainedBodies(world->JoltBodyInterface(), body, constraint.otherBody ? constraint.otherBody->body : nullptr);
}

void RigidBody::ReleaseJoltConstraintsTo(RigidBody* otherBody)
{
    for (auto it = constraints.begin(); it != constraints.end(); ++it)
    {
        if (it->otherBody == otherBody)
            ReleaseJoltConstraint(*it);
    }
}

void RigidBody::RemoveConstraintsTo(RigidBody* otherBody)
{
    for (size_t i = (size_t)constraints.size(); i-- > 0;)
    {
        if (constraints[i].otherBody == otherBody)
            RemoveConstraint(i);
    }
}

void RigidBody::ApplyMotor(PhysicsConstraint& constraint)
{
    if (!constraint.joltConstraint)
        return;

    JPH::EMotorState motorState = constraint.motorMode == MOTOR_VELOCITY ? JPH::EMotorState::Velocity :
        (constraint.motorMode == MOTOR_POSITION ? JPH::EMotorState::Position : JPH::EMotorState::Off);

    if (constraint.type == CONSTRAINT_HINGE)
    {
        JPH::HingeConstraint* hinge = static_cast<JPH::HingeConstraint*>(constraint.joltConstraint);
        hinge->GetMotorSettings().SetTorqueLimit(constraint.motorMaxForce);
        hinge->SetMotorState(motorState);
        if (constraint.motorMode == MOTOR_VELOCITY)
            hinge->SetTargetAngularVelocity(constraint.motorTarget * M_DEGTORAD);
        else if (constraint.motorMode == MOTOR_POSITION)
            hinge->SetTargetAngle(constraint.motorTarget * M_DEGTORAD);
    }
    else if (constraint.type == CONSTRAINT_SLIDER)
    {
        JPH::SliderConstraint* slider = static_cast<JPH::SliderConstraint*>(constraint.joltConstraint);
        slider->GetMotorSettings().SetForceLimit(constraint.motorMaxForce);
        slider->SetMotorState(motorState);
        if (constraint.motorMode == MOTOR_VELOCITY)
            slider->SetTargetVelocity(constraint.motorTarget);
        else if (constraint.motorMode == MOTOR_POSITION)
            slider->SetTargetPosition(constraint.motorTarget);
    }

    ActivateConstrainedBodies(world->JoltBodyInterface(), body, constraint.otherBody ? constraint.otherBody->body : nullptr);
}

void RigidBody::SetScene(Scene* scene_, uint32_t id_, uint32_t oldId)
{
    Component::SetScene(scene_, id_, oldId);
    scene->GetPhysicsWorld()->AddRigidBody(this);
}

void RigidBody::PostLoad(const ObjectResolver& resolver)
{
    bool resolved = false;

    for (size_t i = 0; i < constraints.size();)
    {
        PhysicsConstraint& constraint = constraints[i];
        if (!constraint.pendingOtherId)
        {
            ++i;
            continue;
        }

        RigidBody* otherBody = nullptr;
        auto it = resolver.find(constraint.pendingOtherId);
        if (it != resolver.end() && it->second && it->second->TypeId() == Node::TypeIdStatic())
            otherBody = static_cast<Node*>(it->second)->GetComponent<RigidBody>();

        if (!otherBody || otherBody == this)
        {
            LOGWARNING("Could not resolve other rigid body for constraint, removing");
            constraints.erase(constraints.begin() + i);
            continue;
        }

        constraint.otherBody = otherBody;
        constraint.pendingOtherId = 0;
        RegisterConstraint(constraint);
        resolved = true;
        ++i;
    }

    if (resolved)
        CreateJoltConstraints();
}
