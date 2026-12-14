// For conditions of distribution and use, see copyright notice in License.txt

#include "Ninja.h"
#include "Potion.h"
#include "Physics/RigidBody.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/StaticModel.h"
#include "Resource/Cache.h"

static const int POTION_HEAL_AMOUNT = 5;

Potion::Potion()
{
    // Potions can not be destroyed by snowballs
    side = SIDE_UNDAMAGEABLE;
}

void Potion::Register()
{
    RegisterType<Potion>();
    CopyBaseAttributes<Potion, Actor>();
}

void Potion::Init()
{
    Actor::Init();

    // When loading, the other components already exist with their saved settings. Set defaults only for missing components
    rigidBody = node->GetComponent<RigidBody>();
    if (!rigidBody)
    {
        rigidBody = node->CreateComponent<RigidBody>();
        rigidBody->SetMass(10.0f);
        rigidBody->SetFriction(0.5f);
        rigidBody->SetRestitution(0.0f);
        rigidBody->SetBoxShape(Vector3(0.2f, 0.4f, 0.2f));
    }

    if (!node->GetComponent<Drawable>())
    {
        StaticModel* staticModel = node->CreateComponent<StaticModel>();
        staticModel->SetModel(Cache::Load<Model>("Potion.mdl"));
        staticModel->SetMaterial(Cache::Load<Material>("Potion.json"));
        staticModel->SetCastShadows(true);
    }
}

void Potion::Update(float /*deltaTime*/)
{
    // Heal the player-side ninja on touch
    const std::vector<PhysicsContact>& contacts = rigidBody->Contacts();
    for (auto& contact : contacts)
    {
        Actor* otherActor = contact.otherBody->GetNode()->GetComponent<Actor>();
        if (otherActor && otherActor->TypeId() == TYPEID_NINJA && otherActor->Side() == SIDE_PLAYER && otherActor->Heal(POTION_HEAL_AMOUNT))
        {
            otherActor->PlaySound("Powerup.wav", 1.25f);
            Remove();
            return;
        }
    }
}
