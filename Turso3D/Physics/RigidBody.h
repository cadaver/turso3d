// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/RefPtr.h"
#include "../Math/Quaternion.h"
#include "../Scene/Component.h"

class Model;
class PhysicsWorld;
class RigidBody;

namespace JPH
{
    class Body;
    class BodyInterface;
    class Constraint;
    
}

// Rigid body's allowed motion axes (degrees of freedom)
static const uint8_t AXIS_TRANSLATION_X = 0x1;
static const uint8_t AXIS_TRANSLATION_Y = 0x2;
static const uint8_t AXIS_TRANSLATION_Z = 0x4;
static const uint8_t AXIS_TRANSLATION_ALL = 0x7;
static const uint8_t AXIS_ROTATION_X = 0x8;
static const uint8_t AXIS_ROTATION_Y = 0x10;
static const uint8_t AXIS_ROTATION_Z = 0x20;
static const uint8_t AXIS_ROTATION_ALL = 0x38;
static const uint8_t AXIS_ALL = 0x3f;

static const uint32_t DEFAULT_COLLISION_LAYER = 1;
static const uint32_t DEFAULT_COLLISION_MASK = M_MAX_UINT;

enum CollisionShapeType
{
    SHAPE_NONE = 0,
    SHAPE_BOX,
    SHAPE_SPHERE,
    SHAPE_CAPSULE,
    SHAPE_CYLINDER,
    SHAPE_CONVEX,
    SHAPE_TRIANGLEMESH
};

enum ConstraintType
{
    CONSTRAINT_POINT = 0,
    CONSTRAINT_HINGE,
    CONSTRAINT_SLIDER,
    CONSTRAINT_CONE,
    CONSTRAINT_SWINGTWIST
};

enum ConstraintMotorMode
{
    MOTOR_OFF = 0,
    MOTOR_VELOCITY,
    MOTOR_POSITION
};

/// Constraint between a rigid body and another body, or the static world. Immutable after creation, except for the motor.
struct PhysicsConstraint
{
    ConstraintType type;
    RigidBody* otherBody; // Null if constrained to the world
    Vector3 position1; // Anchor position in own body space
    Vector3 axis1; // Hinge / twist / slide axis in own body space
    Vector3 normal1; // Perpendicular reference axis in own body space
    Vector3 position2; // Anchor position in other body space, or world space
    Vector3 axis2;
    Vector3 normal2;
    float minLimit; // Hinge: min angle in [-180, 0]. Slider: min distance <= 0. Cone: min twist angle in [-180, 0]
    float maxLimit; // Hinge: max angle in [0, 180]. Slider: max distance >= 0. Cone: max twist angle in [0, 180]
    float coneAngle; // Cone: swing half angle in [0, 180]
    float friction; // Max friction torque (hinge, cone) or force (slider) when the motor is off
    ConstraintMotorMode motorMode; // Hinge and slider only
    float motorTarget; // Velocity (degrees/s or m/s) or position (degrees or m)
    float motorMaxForce; // Max motor torque (hinge) or force (slider)
    bool collide; // Whether the constrained bodies collide with each other

    JPH::Constraint* joltConstraint; // Null if not created yet, for example when the other body has no shape
    uint32_t pendingOtherId; // Other body's node ID in the scene file while scene load is in progress
};

/// Record of a contact between a rigid body and another.
struct PhysicsContact
{
    RigidBody* otherBody;
    /// Contact position in world space.
    Vector3 position;
    /// Contact normal in world space.
    Vector3 normal;
    /// Whether the contact began during the last physics update.
    bool isNew;
};

/// Physics simulation rigid body component.
class RigidBody : public Component
{
    OBJECT(TYPEID_RIGIDBODY, RigidBody);

    friend class PhysicsWorld;
    friend class PhysicsContactListener;
    friend struct ApplyTransformsTask;

public:
    RigidBody();
    ~RigidBody();

    static void Register();

    /// Set mass. Zero mass makes a non-kinematic body static.
    void SetMass(float mass);
    void SetFriction(float friction);
    void SetRestitution(float restitution);
    /// Set kinematic mode, where the body follows the scene node's transform and pushes dynamic bodies.
    void SetKinematic(bool enable);
    /// Set bitmask of enabled translation and rotation axes. Default is all enabled. Useful for characters with game-controlled rotation or locking the physics to a 2D plane.
    void SetAxisMask(uint8_t mask);
    // Primitive shapes can be offset from the scene node with a position and rotation, which are in the node's local space. Identity offset is fastest.
    // Shape sizes are scaled by the node's world scale.
    /// Set a box shape. Size is the full extents.
    void SetBoxShape(const Vector3& size, const Vector3& position = Vector3::ZERO, const Quaternion& rotation = Quaternion::IDENTITY);
    /// Set a Y-axis aligned capsule shape. Size X is the diameter and Y the total height including the caps.
    void SetCapsuleShape(const Vector3& size, const Vector3& position = Vector3::ZERO, const Quaternion& rotation = Quaternion::IDENTITY);
    /// Set a Y-axis aligned cylinder shape. Size X is the diameter and Y the height.
    void SetCylinderShape(const Vector3& size, const Vector3& position = Vector3::ZERO, const Quaternion& rotation = Quaternion::IDENTITY);
    void SetSphereShape(float diameter, const Vector3& position = Vector3::ZERO);
    /// Set a convex hull shape from a model's CPU-side geometry. The default LOD level selects the lowest detail.
    void SetConvexShape(Model* model, const Vector3& modelScale = Vector3::ONE, int lodLevel = M_MAX_INT);
    /// Set a triangle mesh shape from a model's CPU-side geometry. The default LOD level selects the lowest detail. Should only be used for static or kinematic bodies.
    void SetTriangleShape(Model* model, const Vector3& modelScale = Vector3::ONE, int lodLevel = M_MAX_INT);
    void RemoveShape();
    /// Set collision layer bits. Two bodies collide if each one's layer intersects the other's mask.
    void SetCollisionLayer(uint32_t layer);
    /// Set collision mask bits. Two bodies collide if each one's layer intersects the other's mask.
    void SetCollisionMask(uint32_t mask);

    // Constraint creation functions return the constraint index in this body.
    /// Position is in this node's local space. Null otherBody constrains to the static world.
    size_t CreatePointConstraint(RigidBody* otherBody, const Vector3& position, bool collide = false);
    /// Position and axis are in this node's local space. Null otherBody constrains to the static world. Zero otherAxis calculates it from own axis.
    size_t CreateHingeConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis = Vector3::ZERO, float minAngle = -180.0f, float maxAngle = 180.0f,
        float maxFriction = 0.0f, bool collide = false);
    /// Position and slide axis are in this node's local space. Null otherBody constrains to the static world. Zero otherAxis calculates it from own axis.
    size_t CreateSliderConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis = Vector3::ZERO, float minDistance = -M_MAX_FLOAT,
        float maxDistance = M_MAX_FLOAT, float maxFriction = 0.0f, bool collide = false);
    /// Position and twist axis are in this node's local space. Cone angle is the swing half angle in degrees. Null otherBody constrains to the static world.
    size_t CreateConeConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis = Vector3::ZERO, float coneAngle = 45.0f, bool collide = false);
    /// Like a cone constraint, but with twist limits around the axis. Angles are in degrees.
    size_t CreateSwingTwistConstraint(RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis = Vector3::ZERO, float coneAngle = 45.0f, float minTwistAngle = -30.0f,
        float maxTwistAngle = 30.0f, float maxFriction = 0.0f, bool collide = false);
    /// Drive a hinge or slider constraint with a motor. Target is velocity (degrees/s or m/s) or position (degrees or m).
    void SetConstraintMotor(size_t index, ConstraintMotorMode mode, float target = 0.0f, float maxForce = M_MAX_FLOAT);
    void RemoveConstraint(size_t index);
    void RemoveAllConstraints();

    void SetLinearVelocity(const Vector3& linearVelocity);
    /// Set angular velocity in radians per second.
    void SetAngularVelocity(const Vector3& angularVelocity);
    /// Add a force at the center of mass, applied over the next simulation step.
    void AddForce(const Vector3& force);
    /// Add a force at a world space offset from the body position, which also produces torque.
    void AddForce(const Vector3& force, const Vector3& offset);
    void AddTorque(const Vector3& torque);
    void AddImpulse(const Vector3& impulse);
    /// Wake up the body if it is sleeping.
    void Activate();
    /// Force current scene node transform to the physics simulation.
    void ApplyNodeTransform();
    /// Force current scene node rotation only to the physics simulation.
    void ApplyNodeRotation();

    Vector3 LinearVelocity() const;
    /// Return angular velocity in radians per second.
    Vector3 AngularVelocity() const;
    float Mass() const { return mass; }
    float Friction() const { return friction; }
    float Restitution() const { return restitution; }
    bool IsKinematic() const { return kinematic; }
    uint8_t AxisMask() const { return axisMask; }
    bool IsStatic() const { return !kinematic && mass <= 0.0f; }
    /// Return whether the body is awake in the simulation.
    bool IsActive() const;
    CollisionShapeType ShapeType() const { return shapeType; }
    const Vector3& ShapeSize() const { return shapeSize; }
    const Vector3& ShapePosition() const { return shapePosition; }
    const Quaternion& ShapeRotation() const { return shapeRotation; }
    bool HasShapeOffset() const { return shapePosition != Vector3::ZERO || shapeRotation != Quaternion::IDENTITY; }
    Model* ShapeModel() const;
    uint32_t CollisionLayer() const { return collisionLayer; }
    uint32_t CollisionMask() const { return collisionMask; }
    /// Return contacts that existed during the last physics update.
    const std::vector<PhysicsContact>& Contacts() const { return contacts; }
    size_t NumConstraints() const { return constraints.size(); }
    const PhysicsConstraint& Constraint(size_t index) const { return constraints[index]; }
    const std::vector<PhysicsConstraint>& Constraints() const { return constraints; }
    PhysicsWorld* GetPhysicsWorld() const { return world; }

    void SetScene(Scene* scene, uint32_t id, uint32_t oldId = 0) override;
    /// Resolve constraints to other rigid bodies in the scene after scene load.
    void PostLoad(const ObjectResolver& resolver) override;

private:
    void SetShape(CollisionShapeType type, const Vector3& size, Model* model = nullptr, int lodLevel = M_MAX_INT, const Vector3& position = Vector3::ZERO, const Quaternion& rotation = Quaternion::IDENTITY);
    void CreateBody(const Vector3& linearVelocity = Vector3::ZERO, const Vector3& angularVelocity = Vector3::ZERO);
    void ReleaseBody();
    void RecreateBody();
    void ApplyCollisionFilter();
    void InterpolateAndApplyTransform(JPH::BodyInterface& bodyInterface, float t);
    void ApplyTransform(const Vector3& newPosition, const Quaternion& newRotation); // Apply transform from simulation to scene node
    void SetShapeAttr(const JSONValue& value);
    JSONValue ShapeAttr() const;
    void SetConstraintsAttr(const JSONValue& value);
    JSONValue ConstraintsAttr() const;
    size_t AddConstraint(ConstraintType type, RigidBody* otherBody, const Vector3& position, const Vector3& axis, const Vector3& otherAxis, float minLimit, float maxLimit, float coneAngle, float maxFriction, bool collide);
    void RegisterConstraint(const PhysicsConstraint& constraint);
    void UnregisterConstraint(const PhysicsConstraint& constraint);
    void CreateJoltConstraints();
    void CreateJoltConstraint(PhysicsConstraint& constraint);
    void ReleaseJoltConstraint(PhysicsConstraint& constraint);
    void ReleaseJoltConstraintsTo(RigidBody* otherBody);
    void RemoveConstraintsTo(RigidBody* otherBody);
    void ApplyMotor(PhysicsConstraint& constraint);

    PhysicsWorld* world;
    JPH::Body* body;
    std::vector<PhysicsContact> contacts;
    std::vector<PhysicsConstraint> constraints;
    std::vector<RigidBody*> constraintOwners; // Bodies that have constraints to this body, one entry per constraint
    std::vector<RigidBody*> noCollideBodies; // Bodies connected with non-colliding constraints, either direction, one entry per constraint
    RefPtr<Model> shapeModel;
    int shapeModelLod;
    Vector3 shapeSize;
    Vector3 shapePosition;
    Quaternion shapeRotation;
    Vector3 shapeWorldScale;
    Vector3 prevPosition;
    Quaternion prevRotation;
    float mass;
    float friction;
    float restitution;
    uint32_t collisionLayer;
    uint32_t collisionMask;
    int contactListIndex;
    CollisionShapeType shapeType;
    bool kinematic;
    bool kinematicMoveQueued;
    bool interpolated;
    uint8_t axisMask;
};
