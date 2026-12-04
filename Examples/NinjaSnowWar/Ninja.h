// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Actor.h"

static const uint8_t CTRL_FORWARD = 0x1;
static const uint8_t CTRL_BACK = 0x2;
static const uint8_t CTRL_LEFT = 0x4;
static const uint8_t CTRL_RIGHT = 0x8;
static const uint8_t CTRL_JUMP = 0x10;
static const uint8_t CTRL_FIRE = 0x20;
static const uint8_t CTRL_SEPPUKU = 0x40;

static const int PLAYER_NINJA_HEALTH = 20;
static const int ENEMY_NINJA_HEALTH = 2;

class AnimatedModel;
class AnimationState;

/// Ninja control state for the player or AI.
struct Controls
{
    Controls() :
        moveX(0.0f),
        moveY(0.0f),
        ctrl(0),
        prevCtrl(0)
    {
    }

    /// Aim yaw change in mouse movement units, 0.1 degrees each.
    float moveX;
    /// Aim pitch change in mouse movement units, 0.1 degrees each.
    float moveY;
    /// Combination of CTRL_* bits.
    uint8_t ctrl;
    /// Control bits on the previous update, for detecting presses.
    uint8_t prevCtrl;
};

/// Player and enemy ninja actor.
class Ninja : public Actor
{
    OBJECT(TYPEID_NINJA, Ninja);

public:
    Ninja();

    static void Register();
    /// Reset enemy AI difficulty to initial values on new game.
    static void ResetAI();
    /// Increase enemy AI difficulty, called on each enemy kill.
    static void MakeAIHarder();
    /// Serialize AI parameters.
    static void SaveAIData(JSONValue& dest);
    /// Deserialize AI parameters.
    static void LoadAIData(const JSONValue& src);

    void Init() override;
    void Update(float deltaTime) override;
    /// Update animations in a worker thread.
    void PostUpdate(uint32_t threadIndex, float deltaTime) override;
    /// Resolve target after scene load.
    void PostLoad(const ObjectResolver& resolver) override;

    /// Set controls for the player ninja. Enemies use AI control.
    void SetControls(const Controls& newControls);
    /// Set aim, used for serialization.
    void SetAimX(float newAimX) { aimX = newAimX; }
    void SetAimY(float newAimY) { aimY = newAimY; }
    /// Return aim yaw in degrees.
    float AimX() const { return aimX; }
    /// Return aim pitch in degrees.
    float AimY() const { return aimY; }
 
protected:
    void Turn(float deltaTime);
    void Move(float deltaTime);
    void Attack(float deltaTime);
    void Die(float deltaTime);
    void EnemyAIControl(float deltaTime);
    void FindNewTarget();

    /// Target serialization.
    void SetTargetAttr(uint32_t newTargetId) { pendingTargetId = newTargetId; }
    uint32_t TargetAttr() const;
    /// Death timer serialization.
    void SetDeathTimerAttr(float newDeathTimer);
    float DeathTimerAttr() const { return deathTimer; }
    
    Node* characterNode;
    AnimatedModel* characterModel;
    AnimationState* idleState;
    AnimationState* walkState;
    AnimationState* sideWalkState;
    AnimationState* jumpState;
    AnimationState* attackState;
    AnimationState* dieState;
    Controls controls;
    float aimX;
    float aimY;
    float deathDir;
    float deathTimer;
    float throwTimer;
    bool smokeAdded;

    // AI state
    WeakPtr<Ninja> target;
    float newTargetTimer;
    float dirChangeTimer;
    uint32_t pendingTargetId;
};
