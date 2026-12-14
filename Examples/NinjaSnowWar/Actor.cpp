// For conditions of distribution and use, see copyright notice in License.txt

#include "Actor.h"
#include "Audio/Audio.h"
#include "Audio/AudioFile.h"
#include "Physics/RigidBody.h"
#include "Render/Material.h"
#include "Render/ParticleEmitter.h"
#include "Resource/Cache.h"

#include <algorithm>

static std::map<uint32_t, std::vector<Actor*> > actorsByType;
static PointsCallback pointsCallback = nullptr;

static const char* sideNames[] =
{
    "undamageable",
    "neutral",
    "player",
    "enemy",
    nullptr
};

Actor::Actor() :
    rigidBody(nullptr),
    actorType(0),
    side(SIDE_NEUTRAL),
    lastDamageSide(SIDE_NEUTRAL),
    health(1),
    maxHealth(1),
    onGround(false),
    onGroundTime(0.0f),
    inAirTime(0.0f)
{
}

Actor::~Actor()
{
    std::vector<Actor*>& actors = actorsByType[actorType];
    auto it = std::find(actors.begin(), actors.end(), this);
    if (it != actors.end())
    {
        *it = actors.back();
        actors.pop_back();
    }
}

void Actor::Register()
{
    // Abstract type without allocator, only used for copying the common attributes to the actual actor types
    RegisterType(Actor::TypeIdStatic(), Actor::TypeNameStatic(), nullptr);
    CopyBaseAttributes<Actor, Logic>();
    RegisterAttribute("side", &Actor::Side, &Actor::SetSide, 0, sideNames);
    RegisterAttribute("health", &Actor::Health, &Actor::SetHealth, -1);
    // In gameplay SetMaxHealth() sets also the current health. Use separate function for serialization
    RegisterAttribute("maxHealth", &Actor::MaxHealth, &Actor::SetMaxHealthAttr, -1);
}

void Actor::Init()
{
    node = GetNode();
    SetUpdateMode(UPDATE_MAIN);

    // Make copy of the typeid so that it survives to the destructor
    actorType = TypeId();
    actorsByType[actorType].push_back(this);
}

void Actor::Remove(bool immediate)
{
    node->RemoveSelf(immediate);
}

bool Actor::TakeDamage(int damageSide, int damage)
{
    // No friendly fire
    if (!health || side == SIDE_UNDAMAGEABLE || side == damageSide)
        return false;

    // Death/destruction should be handled on next Update()
    lastDamageSide = damageSide;
    health = Max(health - damage, 0);
    return true;
}

bool Actor::Heal(int healAmount) 
{ 
    if (health >= maxHealth)
        return false;

    health = Min(health + healAmount, maxHealth); 
    return true;
}

void Actor::DetectGround(float deltaTime)
{
    if (!rigidBody)
        return;

    onGround = false;
    const std::vector<PhysicsContact>& contacts = rigidBody->Contacts();
    for (auto& contact : contacts)
    {
        if (contact.normal.y > 0.75f)
            onGround = true;
    }

    if (onGround)
    {
        onGroundTime += deltaTime;
        // Reset inair timer only after prolonged ground contact, or if we were falling for long
        // (prevent spurious ground contact after jump resetting the timer to full)
        if (onGroundTime > 0.1f || inAirTime > 0.5f)
            inAirTime = 0.0f;
    }
    else
    {
        inAirTime += deltaTime;
        if (inAirTime > 0.1f)
            onGroundTime = 0.0f;
    }
}

void Actor::SetNotGrounded()
{
    onGroundTime = 0.0f;
    inAirTime = 0.25f;
}

void Actor::PlaySound(const std::string& name, float gain, float pitch)
{
    Audio::PlayAudio(Cache::Load<AudioFile>(name), node->Position(), gain, pitch);
}

Logic* Actor::SpawnActor(uint32_t typeId, const Vector3& position, const Quaternion& rotation)
{
    Node* actorNode = scene->CreateNode();
    actorNode->SetTransform(position, rotation);
    return static_cast<Logic*>(actorNode->CreateComponent(typeId));
}

void Actor::SpawnSnowExplosion(bool big)
{
    // Snow particle burst, converted from Urho3D's SnowExplosion.xml / SnowExplosionBig.xml
    ParticleEmitter* emitter = SpawnActor<ParticleEmitter>(node->WorldPosition());

    std::vector<ColorKey> colorRamp{
        ColorKey(0.0f, Color(0.35f, 0.35f, 0.5f, 1.0f)),
        ColorKey(1.0f, Color(0.0f, 0.0f, 0.0f, 1.0f)),
    };

    emitter->SetMaterial(Cache::Load<Material>("Particle.json"));
    emitter->SetMaxParticles(10);
    emitter->SetEmissionRate(50.0f);
    emitter->SetLifetime(0.5f, 0.5f);
    emitter->SetAutoRemove(true);
    emitter->SetColorKeys(colorRamp);

    if (!big)
    {
        emitter->SetEmissionTime(0.1f);
        emitter->SetDirection(Vector3(-1.0f, 0.0f, -1.0f), Vector3(1.0f, 1.0f, 1.0f));
        emitter->SetVelocity(0.5f, 1.0f);
        emitter->SetSize(Vector2(0.25f, 0.25f), Vector2(0.25f, 0.25f));
        emitter->SetConstantForce(Vector3(0.0f, -2.0f, 0.0f));
    }
    else
    {
        emitter->SetEmissionTime(0.2f);
        emitter->SetShape(EMITTER_BOX);
        emitter->SetShapeSize(Vector3(0.3f, 0.3f, 0.3f));
        emitter->SetDirection(Vector3(-1.0f, 0.5f, -1.0f), Vector3(1.0f, 1.0f, 1.0f));
        emitter->SetVelocity(2.0f, 3.0f);
        emitter->SetSize(Vector2(0.6f, 0.6f), Vector2(0.6f, 0.6f));
        emitter->SetConstantForce(Vector3(0.0f, -4.0f, 0.0f));
    }
}

void Actor::AwardPoints(int points, bool kill)
{
    if (pointsCallback)
        pointsCallback(points, lastDamageSide, kill);
}

void Actor::SetPointsCallback(PointsCallback callback)
{
    pointsCallback = callback;
}

void Actor::ClearActorsByType()
{
    actorsByType.clear();
}

const std::vector<Actor*>& Actor::ActorsByType(uint32_t typeId)
{
    return actorsByType[typeId];
}

std::vector<Actor*> Actor::AllActors()
{
    std::vector<Actor*> ret;

    for (auto it = actorsByType.begin(); it != actorsByType.end(); ++it)
        ret.insert(ret.end(), it->second.begin(), it->second.end());

    return ret;
}
