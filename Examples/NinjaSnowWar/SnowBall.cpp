// For conditions of distribution and use, see copyright notice in License.txt

#include "SnowBall.h"
#include "Physics/RigidBody.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/StaticModel.h"
#include "Resource/Cache.h"

static const float SNOWBALL_DURATION = 3.0f;
static const int SNOWBALL_DAMAGE = 1;
static const float SNOWBALL_DAMPINGFORCE = 1000.0f;
static const float SNOWBALL_MIN_HIT_VELOCITY = 1.0f;
static const float SNOWBALL_GROUND_HIT_DURATION = 1.0f;

SnowBall::SnowBall() :
    duration(SNOWBALL_DURATION)
{
}

void SnowBall::Register()
{
    RegisterType<SnowBall>();
    CopyBaseAttributes<SnowBall, Actor>();
    RegisterAttribute("duration", &SnowBall::DurationAttr, &SnowBall::SetDurationAttr);
}

void SnowBall::Init()
{
    Actor::Init();

    // When loading, the other components already exist with their saved settings. Set defaults only for missing components
    rigidBody = node->GetComponent<RigidBody>();
    if (!rigidBody)
    {
        rigidBody = node->CreateComponent<RigidBody>();
        rigidBody->SetMass(10.0f);
        rigidBody->SetFriction(0.75f);
        rigidBody->SetRestitution(0.0f);
        rigidBody->SetBoxShape(Vector3(0.15f, 0.15f, 0.15f));
    }

    if (!node->GetComponent<Drawable>())
    {
        StaticModel* staticModel = node->CreateComponent<StaticModel>();
        staticModel->SetModel(Cache::Load<Model>("SnowBall.mdl"));
        staticModel->SetMaterial(Cache::Load<Material>("Snow.json"));
        staticModel->SetCastShadows(true);
    }
}

void SnowBall::Update(float deltaTime)
{
    DetectGround(deltaTime);

    Vector3 vel = rigidBody->LinearVelocity();
    // Apply damping when rolling on the ground, or near disappearing
    if (onGround || duration < 1.0f)
        rigidBody->AddForce(Vector3(-SNOWBALL_DAMPINGFORCE * vel.x, 0.0f, -SNOWBALL_DAMPINGFORCE * vel.z) * deltaTime);

    const std::vector<PhysicsContact>& contacts = rigidBody->Contacts();
    for (auto& contact : contacts)
    {
        // If hit the world, disappear after a short while
        if (contact.otherBody->CollisionLayer() & COLLISION_WORLD)
            duration = Min(duration, SNOWBALL_GROUND_HIT_DURATION);

        // Apply hit damage if velocity is sufficient
        if (vel.Length() >= SNOWBALL_MIN_HIT_VELOCITY)
        {
            Node* otherNode = contact.otherBody->GetNode();
            Actor* otherActor = otherNode->GetComponent<Actor>();
            if (otherActor && otherActor->TakeDamage(side, SNOWBALL_DAMAGE))
            {
                PlaySound("PlayerFistHit.wav", 1.5f);
                SpawnSnowExplosion(false);
                Remove();
                return;
            }
        }
    }

    duration -= deltaTime;
    if (duration <= 0.0f)
    {
        SpawnSnowExplosion(false);
        Remove();
    }
}
