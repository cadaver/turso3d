// For conditions of distribution and use, see copyright notice in License.txt
 
#include "LightFlash.h"
#include "Ninja.h"
#include "SnowBall.h"
#include "Math/Random.h"
#include "Physics/RigidBody.h"
#include "Render/AnimatedModel.h"
#include "Render/Animation.h"
#include "Render/AnimationState.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/ParticleEmitter.h"
#include "Resource/Cache.h"

#include <tracy/Tracy.hpp>

static const float NINJA_MOVEFORCE = 130000.0f;
static const float NINJA_INAIRMOVEFORCE = 15000.0f;
static const float NINJA_DAMPINGFORCE = 25000.0f;
static const float NINJA_JUMPFORCE = 30000.0f;
static const float NINJA_DEATH_DISAPPEAR_TIME = 3.0f;
static const float NINJA_THROW_DELAY = 0.1f;
static const Vector3 NINJA_THROW_VELOCITY(0.0f, 4.25f, 20.0f);
static const Vector3 NINJA_THROW_OFFSET(0.0f, 0.2f, 1.0f);
static const int NINJA_POINTS = 250;

// Enemy AI difficulty parameters. The original was updated at a fixed 60 Hz physics rate, so per-step probabilities
// and turn amounts are scaled by AI_STEPS_PER_SECOND * deltaTime
static const float AI_STEPS_PER_SECOND = 60.0f;
static const float AI_INITIAL_AGGRESSION = 0.0020f;
static const float AI_INITIAL_PREDICTION = 30.0f;
static const float AI_INITIAL_AIM_SPEED = 10.0f;
static const float AI_DELTA_AGGRESSION = 0.000025f;
static const float AI_DELTA_PREDICTION = -0.15f;
static const float AI_DELTA_AIM_SPEED = 0.30f;
static const float AI_MAX_AGGRESSION = 0.01f;
static const float AI_MAX_PREDICTION = 20.0f;
static const float AI_MAX_AIM_SPEED = 40.0f;
static const float AI_NEW_TARGET_INTERVAL = 0.5f;
static const float AI_FIRE_DISTANCE = 25.0f;

static float aiAggression = AI_INITIAL_AGGRESSION;
static float aiPrediction = AI_INITIAL_PREDICTION;
static float aiAimSpeed = AI_INITIAL_AIM_SPEED;

Ninja::Ninja() :
    characterModel(nullptr),
    aimX(0.0f),
    aimY(0.0f),
    deathTimer(0.0f),
    throwTimer(0.1f),
    smokeAdded(false),
    newTargetTimer(0.0f),
    dirChangeTimer(0.0f),
    pendingTargetId(0)
{
    // Set previous controls to prevent immediate jump/attack on spawn
    controls.prevCtrl = CTRL_FIRE | CTRL_JUMP;
}

void Ninja::Register()
{
    RegisterType<Ninja>();
    CopyBaseAttributes<Ninja, Actor>();
    RegisterAttribute("aimX", &Ninja::AimX, &Ninja::SetAimX);
    RegisterAttribute("aimY", &Ninja::AimY, &Ninja::SetAimY);
    RegisterAttribute("target", &Ninja::TargetAttr, &Ninja::SetTargetAttr);
    RegisterAttribute("deathTimer", &Ninja::DeathTimerAttr, &Ninja::SetDeathTimerAttr);
}

void Ninja::ResetAI()
{
    aiAggression = AI_INITIAL_AGGRESSION;
    aiPrediction = AI_INITIAL_PREDICTION;
    aiAimSpeed = AI_INITIAL_AIM_SPEED;
}

void Ninja::MakeAIHarder()
{
    aiAggression = Min(aiAggression + AI_DELTA_AGGRESSION, AI_MAX_AGGRESSION);
    aiPrediction = Max(aiPrediction + AI_DELTA_PREDICTION, AI_MAX_PREDICTION);
    aiAimSpeed = Min(aiAimSpeed + AI_DELTA_AIM_SPEED, AI_MAX_AIM_SPEED);
}

void Ninja::SaveAIData(JSONValue& dest)
{
    dest["aiAggression"] = aiAggression;
    dest["aiPrediction"] = aiPrediction;
    dest["aiAimSpeed"] = aiAimSpeed;
}

void Ninja::LoadAIData(const JSONValue& src)
{
    aiAggression = (float)src["aiAggression"].GetNumber();
    aiPrediction = (float)src["aiPrediction"].GetNumber();
    aiAimSpeed = (float)src["aiAimSpeed"].GetNumber();
}

void Ninja::Init()
{
    Actor::Init();

    // If scene is being loaded, the components already exist
    rigidBody = node->GetComponent<RigidBody>();
    bool isLoading = rigidBody != nullptr;

    if (!isLoading)
    {
        rigidBody = node->CreateComponent<RigidBody>();
        rigidBody->SetMass(80.0f);
        rigidBody->SetFriction(0.5f);
        rigidBody->SetRestitution(0.0f);
        rigidBody->SetAxisMask(AXIS_TRANSLATION_ALL);
        rigidBody->SetCapsuleShape(Vector3(0.7f, 1.8f, 0.7f));
    }

    characterNode = node->FindOrCreateChild("Character");
    if (!isLoading)
    {
        characterNode->SetPosition(Vector3(0.0f, -0.9f, 0.0f));
        deathDir = Random() >= 0.5f ? 1.0f : -1.0f;
    }
    else
    {
        // If already dying, reacquire correct deathDir from the position shift already performed on the characterNode
        deathDir = characterNode->Position().z < 0.0f ? 1.0f : -1.0f;
    }

    characterModel = characterNode->CreateComponent<AnimatedModel>();
    characterModel->SetModel(Cache::Load<Model>("Ninja.mdl"));
    characterModel->SetMaterial(Cache::Load<Material>("Ninja.json"));
    characterModel->SetCastShadows(true);

    idleState = characterModel->AddAnimationState(Cache::Load<Animation>("Ninja_Idle3.ani"));
    idleState->SetLooped(true);
    walkState = characterModel->AddAnimationState(Cache::Load<Animation>("Ninja_Walk.ani"));
    walkState->SetLooped(true);
    walkState->SetSpeed(1.6f);
    sideWalkState = characterModel->AddAnimationState(Cache::Load<Animation>("Ninja_Stealth.ani"));
    sideWalkState->SetLooped(true);
    sideWalkState->SetSpeed(2.2f);
    jumpState = characterModel->AddAnimationState(Cache::Load<Animation>("Ninja_JumpNoHeight.ani"));
    dieState = characterModel->AddAnimationState(Cache::Load<Animation>(deathDir < 0.0f ? "Ninja_Death1.ani" : "Ninja_Death2.ani"));
    dieState->SetSpeed(0.5f);
    attackState = characterModel->AddAnimationState(Cache::Load<Animation>("Ninja_Attack1.ani"));

    // Set idle to full weight and do initial animation update now to not render in base pose on the first frame
    // (otherwise animation updates only in threaded post-update after rendering)
    idleState->SetWeight(1.0f);
    characterModel->Update(0.0f);

    // Set initial aim
    aimX = node->Rotation().YawAngle();
    aimY = 0.0f;

    // If we're loading, determine

    SetUpdateMode(UPDATE_MAIN | UPDATE_WORKER_POST);
}

void Ninja::Update(float deltaTime)
{
    ZoneScoped;

    // Check health
    if (health <= 0)
    {
        Die(deltaTime);
        return;
    }

    DetectGround(deltaTime);

    if (controls.ctrl & CTRL_SEPPUKU)
        health = 0;
    if (side == SIDE_ENEMY)
        EnemyAIControl(deltaTime);

    Turn(deltaTime);
    Move(deltaTime);
    Attack(deltaTime);

    controls.prevCtrl = controls.ctrl;
}

void Ninja::Turn(float /*deltaTime*/)
{
    if (controls.moveX)
    {
        rigidBody->Activate();
        aimX += controls.moveX * 0.10f;
        if (aimX < 0.0f) aimX += 360.0f;
        if (aimX >= 360.0f) aimX -= 360.0f;
    }
    // Vertical aiming
    if (controls.moveY)
    {
        rigidBody->Activate();
        aimY += controls.moveY * 0.10f;
        aimY = Clamp(aimY, -85.0f, 85.0f);
    }

    // Force orientation to horizontal aim
    Quaternion q(aimX, Vector3::UP);
    node->SetRotation(q);
    rigidBody->ApplyNodeRotation();
}

void Ninja::Move(float deltaTime)
{
    // Movement ground/air
    Quaternion q(aimX, Vector3::UP);
    Vector3 vel = rigidBody->LinearVelocity();

    if (IsSoftGrounded())
    {
        jumpState->SetTargetWeight(0.0f, 0.2f);
        bool sideMove = false;

        // Movement in four directions
        if (controls.ctrl & (CTRL_FORWARD | CTRL_BACK | CTRL_LEFT | CTRL_RIGHT))
        {
            idleState->SetTargetWeight(0.0f, 0.2f);
            float animDir = 1.0f;

            Vector3 force(Vector3::ZERO);
            if (controls.ctrl & CTRL_FORWARD)
                force += q * Vector3::FORWARD;
            if (controls.ctrl & CTRL_BACK)
            {
                animDir = -1.0f;
                force += q * Vector3::BACK;
            }
            if (controls.ctrl & CTRL_LEFT)
            {
                sideMove = true;
                force += q * Vector3::LEFT;
            }
            if (controls.ctrl & CTRL_RIGHT)
            {
                sideMove = true;
                force += q * Vector3::RIGHT;
            }
            // Normalize so that diagonal strafing isn't faster
            force.Normalize();
            force *= NINJA_MOVEFORCE;
            rigidBody->AddForce(force * deltaTime);

            // Walk or sidestep animation
            if (sideMove)
            {
                walkState->SetTargetWeight(0.0f, 0.2f);
                sideWalkState->SetTargetWeight(1.0f, 0.2f);
            }
            else
            {
                walkState->SetTargetWeight(1.0f, 0.2f);
                walkState->SetSpeed(animDir * 1.6f);
                sideWalkState->SetTargetWeight(0.0f, 0.2f);
            }
        }
        else
        {
            // Idle animation
            idleState->SetTargetWeight(1.0f, 0.25f);
            walkState->SetTargetWeight(0.0f, 0.25f);
            sideWalkState->SetTargetWeight(0.0f, 0.25f);
        }

        // Braking force
        rigidBody->AddForce(Vector3(-vel.x * NINJA_DAMPINGFORCE, 0.0f, -vel.z * NINJA_DAMPINGFORCE) * deltaTime);

        // Jump
        if ((controls.ctrl & CTRL_JUMP) && !(controls.prevCtrl & CTRL_JUMP))
        {
            idleState->SetTargetWeight(0.0f, 0.2f);
            walkState->SetTargetWeight(0.0f, 0.2f);
            sideWalkState->SetTargetWeight(0.0f, 0.2f);
            jumpState->SetTargetWeight(1.0f, 0.2f);
            jumpState->SetTime(0.0f);

            rigidBody->AddForce(Vector3::UP * NINJA_JUMPFORCE);
            SetNotGrounded();
        }
    }
    else
    {
        // Inair control
        idleState->SetTargetWeight(0.0f, 0.2f);
        walkState->SetTargetWeight(0.0f, 0.2f);
        sideWalkState->SetTargetWeight(0.0f, 0.2f);
        jumpState->SetTargetWeight(1.0f, 0.2f);

        Vector3 force(Vector3::ZERO);
        if (controls.ctrl & CTRL_FORWARD)
            force += q * Vector3::FORWARD;
        if (controls.ctrl & CTRL_BACK)
            force += q * Vector3::BACK;
        if (controls.ctrl & CTRL_LEFT)
            force += q * Vector3::LEFT;
        if (controls.ctrl & CTRL_RIGHT)
            force += q * Vector3::RIGHT;
        // Normalize so that diagonal strafing isn't faster
        force.Normalize();
        force *= NINJA_INAIRMOVEFORCE;
        rigidBody->AddForce(force * deltaTime);
    }
}

void Ninja::Attack(float deltaTime)
{
    Vector3 vel = rigidBody->LinearVelocity();

    if (throwTimer >= 0.0f)
        throwTimer -= deltaTime;

    // Start fading the attack animation after it has progressed past a certain point
    if (attackState->Time() > 0.1f)
        attackState->SetTargetWeight(0.0f, 0.5f);

    if ((controls.ctrl & CTRL_FIRE) && !(controls.prevCtrl & CTRL_FIRE) && throwTimer <= 0.0f)
    {
        Quaternion q(aimX, Vector3::UP);
        q = q * Quaternion(aimY, Vector3::RIGHT);
        Vector3 projectileVel = q * NINJA_THROW_VELOCITY;

        attackState->SetTime(0.0f);
        attackState->SetWeight(1.0f);

        SnowBall* projectile = SpawnActor<SnowBall>(node->Position() + vel * deltaTime + q * NINJA_THROW_OFFSET, q);
        projectile->SetSide(side);
        
        RigidBody* projectileBody = projectile->GetRigidBody();
        projectileBody->SetLinearVelocity(projectileVel);

        PlaySound("NutThrow.wav", 0.8f);
        throwTimer = NINJA_THROW_DELAY;
    }
}

void Ninja::Die(float deltaTime)
{
    if (deathTimer == 0.0f)
    { 
        PlaySound("SmallExplosion.wav");
        // Enable only static collisions after death
        rigidBody->SetCollisionMask(COLLISION_WORLD);
        AwardPoints(NINJA_POINTS, true);
    }

    // Braking force
    Vector3 vel = rigidBody->LinearVelocity();
    rigidBody->AddForce(Vector3(-vel.x * NINJA_DAMPINGFORCE, 0.0f, -vel.z * NINJA_DAMPINGFORCE) * deltaTime);

    deathTimer += deltaTime;

    // Cancel attack animation, since it has higher blending order than death
    dieState->SetTargetWeight(1.0f, 0.2f);
    attackState->SetTargetWeight(0.0, 0.2f);

    // Move the model node to center the dead ninja mostly within the physics cylinder (counteract the animation)
    if (deathDir < 0.0f)
    {
        // Backward death
        if (deathTimer >= 0.3f && deathTimer < 0.8f)
            characterNode->Translate(Vector3(0.0f, 0.0f, 4.25f * deltaTime));
    }
    else
    {
        if (deathTimer >= 0.4f && deathTimer < 0.8f)
            characterNode->Translate(Vector3(0.0f, 0.0f, -4.25f * deltaTime));
    }

    // Create smokecloud just before vanishing
    if (!smokeAdded && deathTimer >= NINJA_DEATH_DISAPPEAR_TIME - 1.0f)
    {
        ParticleEmitter* emitter = SpawnActor<ParticleEmitter>(node->Position() + 0.4f * Vector3::DOWN);
        
        std::vector<ColorKey> colorRamp{
            ColorKey(0.0f, Color(0.2f, 0.2f, 0.2f, 0.0f)),
            ColorKey(0.1f, Color(0.2f, 0.2f, 0.2f, 1.0f)),
            ColorKey(1.0f, Color(0.6f, 0.6f, 0.6f, 0.0f)),
        };
        
        emitter->SetMaterial(Cache::Load<Material>("Smoke.json"));
        emitter->SetEmissionTime(1.0f);
        emitter->SetMaxParticles(15);
        emitter->SetSortDistance(true);
        emitter->SetAutoRemove(true);
        emitter->SetEmissionRate(13.3f);
        emitter->SetLifetime(4.0f, 4.0f);
        emitter->SetSize(Vector2(0.4f, 0.4f), Vector2(0.6f, 0.6f));
        emitter->SetRotationSpeed(-60.0f, 60.0f);
        emitter->SetSizeModifyMode(SIZEMOD_MULTIPLY);
        emitter->SetSizeModifier(1.3f);
        emitter->SetDirection(Vector3(-0.15f, 1.0f, -0.15f), Vector3(0.15f, 1.0f, 0.15f));
        emitter->SetConstantForce(Vector3(0.0f, -0.2f, 0.0f));
        emitter->SetColorKeys(colorRamp);

        smokeAdded = true;
    }

    if (deathTimer >= NINJA_DEATH_DISAPPEAR_TIME)
    {
        PlaySound("BigExplosion.wav", 1.75f);
        SpawnActor<LightFlash>(node->Position() + 0.5f * Vector3::DOWN);
        Remove();
    }
}

void Ninja::PostUpdate(uint32_t /*threadIndex*/, float deltaTime)
{
    characterModel->Update(deltaTime); // Run animations
}

void Ninja::PostLoad(const ObjectResolver& resolver)
{
    auto it = resolver.find(pendingTargetId);
    if (it != resolver.end())
        target = static_cast<Node*>(it->second)->GetComponent<Ninja>();
    pendingTargetId = 0;
}

void Ninja::SetControls(const Controls& newControls)
{
    controls.ctrl = newControls.ctrl;
    controls.moveX = newControls.moveX;
    controls.moveY = newControls.moveY;
}

void Ninja::EnemyAIControl(float deltaTime)
{
    // Get new target if none. Do not constantly scan for new targets to conserve CPU time
    if (!target)
    {
        newTargetTimer += deltaTime;
        if (newTargetTimer > AI_NEW_TARGET_INTERVAL)
            FindNewTarget();
    }

    float aiSteps = AI_STEPS_PER_SECOND * deltaTime;
    controls.moveX = 0.0f;
    controls.moveY = 0.0f;

    if (target)
    {
        // Check that current target is still alive. Otherwise choose new
        if (target->Health() <= 0)
        {
            target.Reset();
            controls.ctrl = 0;
            return;
        }

        controls.ctrl &= ~(CTRL_FIRE | CTRL_JUMP);

        Node* targetNode = target->GetNode();

        // Aim from own head to the target's lower middle
        Vector3 ownPos = node->WorldPosition() + Vector3(0.0f, 0.9f, 0.0f);
        Vector3 targetPos = targetNode->WorldPosition() + Vector3(0.0f, -0.5f, 0.0f);
        float distance = (targetPos - ownPos).Length();

        // Use prediction according to target distance & estimated snowball speed
        Quaternion aim = Quaternion(aimX, Vector3::UP) * Quaternion(aimY, Vector3::RIGHT);
        Vector3 currentAim = aim * Vector3::FORWARD;
        float predictDistance = Min(distance, 50.0f);
        Vector3 predictedPos = targetPos + target->GetRigidBody()->LinearVelocity() * predictDistance / aiPrediction;
        Vector3 targetAim = predictedPos - ownPos;

        // Add distance/height compensation
        float compensation = Max(targetAim.Length() - 15.0f, 0.0f);
        targetAim += Vector3(0.0f, 0.4f, 0.0f) * compensation;
        targetAim.Normalize();

        // X-aiming
        Vector3 currentYaw = Vector3(currentAim.x, 0.0f, currentAim.z).Normalized();
        Vector3 targetYaw = Vector3(targetAim.x, 0.0f, targetAim.z).Normalized();
        float deltaX = Clamp(Quaternion(currentYaw, targetYaw).YawAngle(), -aiAimSpeed, aiAimSpeed);

        // Y-aiming
        Vector3 currentPitch = Vector3(0.0f, currentAim.y, 1.0f).Normalized();
        Vector3 targetPitch = Vector3(0.0f, targetAim.y, 1.0f).Normalized();
        float deltaY = Clamp(Quaternion(currentPitch, targetPitch).PitchAngle(), -aiAimSpeed, aiAimSpeed);

        // Turn() multiplies the control values by 0.1, same as the original AI did per physics step
        controls.moveX = deltaX * aiSteps;
        controls.moveY = deltaY * aiSteps;

        // Fire if close enough and relatively correct aim
        if (distance < AI_FIRE_DISTANCE && currentAim.DotProduct(targetAim) > 0.75f)
        {
            if (Random() < aiAggression * aiSteps)
                controls.ctrl |= CTRL_FIRE;
        }

        // Movement
        dirChangeTimer -= deltaTime;
        if (dirChangeTimer <= 0.0f)
        {
            dirChangeTimer = 0.5f + Random(1.0f);
            controls.ctrl &= ~(CTRL_FORWARD | CTRL_BACK | CTRL_LEFT | CTRL_RIGHT);

            if (distance > 30.0f)
            {
                // Far distance: go forward
                controls.ctrl |= CTRL_FORWARD;
            }
            else if (distance > 6.0f)
            {
                // Medium distance: random strafing, predominantly forward
                if (Random() < 0.8f)
                    controls.ctrl |= CTRL_FORWARD;
                float h = Random();
                if (h < 0.3f)
                    controls.ctrl |= CTRL_LEFT;
                if (h > 0.7f)
                    controls.ctrl |= CTRL_RIGHT;
            }
            else
            {
                // Close distance: random strafing backwards
                if (Random() < 0.8f)
                    controls.ctrl |= CTRL_BACK;
                float h = Random();
                if (h < 0.4f)
                    controls.ctrl |= CTRL_LEFT;
                if (h > 0.6f)
                    controls.ctrl |= CTRL_RIGHT;
            }
        }

        // Random jump, if going forward
        if ((controls.ctrl & CTRL_FORWARD) && Random() < aiAggression / 5.0f * aiSteps)
            controls.ctrl |= CTRL_JUMP;
    }
    else
    {
        // If no target, walk idly
        controls.ctrl = CTRL_FORWARD;
        dirChangeTimer -= deltaTime;
        if (dirChangeTimer <= 0.0f)
        {
            dirChangeTimer = 1.0f + Random(2.0f);
            controls.moveX = Random(600.0f) - 300.0f;
        }
    }
}

void Ninja::FindNewTarget()
{
    newTargetTimer = 0.0f;

    std::vector<Ninja*> ninjas = scene->FindComponents<Ninja>();
    float closestDistance = M_MAX_FLOAT;
    for (Ninja* ninja : ninjas)
    {
        if (ninja->Side() != side && ninja->Health() > 0)
        {
            float distance = (node->WorldPosition() - ninja->GetNode()->WorldPosition()).LengthSquared();
            if (distance < closestDistance)
            {
                target = ninja;
                closestDistance = distance;
            }
        }
    }
}

void Ninja::SetTargetAttr(uint32_t newTargetId)
{
    target.Reset();
    pendingTargetId = newTargetId;
}

uint32_t Ninja::TargetAttr() const
{
    return target ? target->GetNode()->Id() : 0;
}

void Ninja::SetDeathTimerAttr(float newDeathTimer)
{ 
    deathTimer = newDeathTimer;
    smokeAdded = deathTimer >= NINJA_DEATH_DISAPPEAR_TIME - 1.0f;
}