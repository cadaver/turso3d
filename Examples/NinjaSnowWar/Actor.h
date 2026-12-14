// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Scene/Logic.h"
#include "Scene/Node.h"

class RigidBody;

/// Callback for awarding points to the given damage side, and optionally counting a kill. Set by the main application.
typedef void (*PointsCallback)(int points, int damageSide, bool kill);

// Damage sides. Actors do not take damage from their own side.
static const int SIDE_UNDAMAGEABLE = 0;
static const int SIDE_NEUTRAL = 1;
static const int SIDE_PLAYER = 2;
static const int SIDE_ENEMY = 3;

static const uint32_t TYPEID_NINJA = TYPEID_APP_LOGIC;
static const uint32_t TYPEID_SNOWBALL = TYPEID_APP_LOGIC + 1;
static const uint32_t TYPEID_SNOWCRATE = TYPEID_APP_LOGIC + 2;
static const uint32_t TYPEID_POTION = TYPEID_APP_LOGIC + 3;
static const uint32_t TYPEID_LIGHTFLASH = TYPEID_APP_LOGIC + 4;
static const uint32_t TYPEID_ACTOR = TYPEID_APP_LOGIC + 5;

// Collision layers
static const uint32_t COLLISION_ACTORS = 0x1;
static const uint32_t COLLISION_WORLD = 0x2;

/// Base class for NinjaSnowWar logic components or gameplay actors.
class Actor : public Logic
{
    OBJECT(TYPEID_ACTOR, Actor);

public:
    Actor();
    ~Actor();

    static void Register();

    void Init() override;
    /// Remove the actor's scene node.
    void Remove(bool immediate = false);
    void SetSide(int newSide) { side = newSide; }
    /// Set health only. Used for serialization.
    void SetHealth(int newHealth) { health = newHealth; }
    /// Set max health and fill current health to it.
    void SetMaxHealth(int newMaxHealth) { health = maxHealth = newMaxHealth; }
    /// Return true if damage taken. Death is handled by the actor on its next update.
    bool TakeDamage(int damageSide, int damage);
    /// Return true if could do healing.
    bool Heal(int healAmount);
    /// Play a one-shot sound at the actor's position.
    void PlaySound(const std::string& soundName, float gain = 1.0f, float pitch = 1.0f);
    /// Create a new root-level scene node with a logic component of the given type.
    Logic* SpawnActor(uint32_t typeId, const Vector3& position, const Quaternion& rotation = Quaternion::IDENTITY);
    /// Update ground contact state from the rigid body's contacts. Call once per update.
    void DetectGround(float deltaTime);
    /// Force the in-air state, for example when jumping, so that a lingering ground contact does not reset it.
    void SetNotGrounded();
    /// Spawn a snow particle burst at the actor's position.
    void SpawnSnowExplosion(bool big);
    /// Award points to the side that last damaged this actor, through the points callback.
    void AwardPoints(int points, bool kill = false);

    RigidBody* GetRigidBody() const { return rigidBody; }
    /// Return whether is on ground, or has been in the air only for a short time. Gives leeway for jumping.
    bool IsSoftGrounded() const{ return inAirTime < 0.25f; }
    int Health() const { return health; }
    int MaxHealth() const { return maxHealth; }
    int Side() const { return side; }

    template <class T> T* SpawnActor(const Vector3& position, const Quaternion& rotation = Quaternion::IDENTITY)
    {
        return static_cast<T*>(SpawnActor(T::TypeIdStatic(), position, rotation));
    }

    static void SetPointsCallback(PointsCallback callback);
    /// Return all existing actors of a type.
    static const std::vector<Actor*>& ActorsByType(uint32_t typeId);
    /// Return all existing actors.
    static std::vector<Actor*> AllActors();
    /// Clear actors by type after scene load. The proper actors will be reregistered by their Init() functions.
    static void ClearActorsByType();

    template <class T> static const std::vector<Actor*>& ActorsByType()
    {
        return ActorsByType(T::TypeIdStatic());
    }

protected:
    void SetMaxHealthAttr(int newMaxHealth) { maxHealth = newMaxHealth; }

    Node* node;
    RigidBody* rigidBody;
    uint32_t actorType;

    int side;
    int lastDamageSide;
    int health;
    int maxHealth;
    bool onGround;
    float onGroundTime;
    float inAirTime;
};
