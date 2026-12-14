// For conditions of distribution and use, see copyright notice in License.txt

#include "Potion.h"
#include "SnowCrate.h"
#include "Physics/RigidBody.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/StaticModel.h"
#include "Resource/Cache.h"

static const int SNOWCRATE_HEALTH = 5;
static const int SNOWCRATE_POINTS = 250;

SnowCrate::SnowCrate()
{
    side = SIDE_NEUTRAL;
    health = maxHealth = SNOWCRATE_HEALTH;
}

void SnowCrate::Register()
{
    RegisterType<SnowCrate>();
    CopyBaseAttributes<SnowCrate, Actor>();
}

void SnowCrate::Init()
{
    Actor::Init();

    // When loading, the other components already exist with their saved settings. Set defaults only for missing components
    rigidBody = node->GetComponent<RigidBody>();
    if (!rigidBody)
    {
        rigidBody = node->CreateComponent<RigidBody>();
        rigidBody->SetMass(200.0f);
        rigidBody->SetFriction(0.5f);
        rigidBody->SetRestitution(0.0f);
        rigidBody->SetBoxShape(Vector3(0.8f, 0.8f, 0.8f));
        // The crate counts as world geometry, so that ninjas can stand on it and the camera collides with it
        rigidBody->SetCollisionLayer(COLLISION_WORLD);
    }

    if (!node->GetComponent<Drawable>())
    {
        StaticModel* staticModel = node->CreateComponent<StaticModel>();
        staticModel->SetModel(Cache::Load<Model>("SnowCrate.mdl"));
        staticModel->SetMaterial(Cache::Load<Material>("SnowCrate.json"));
        staticModel->SetCastShadows(true);
    }
}

void SnowCrate::Update(float /*deltaTime*/)
{
    if (health <= 0)
    {
        SpawnSnowExplosion(true);
        SpawnActor<Potion>(node->WorldPosition());
        AwardPoints(SNOWCRATE_POINTS);
        Remove();
    }
}
