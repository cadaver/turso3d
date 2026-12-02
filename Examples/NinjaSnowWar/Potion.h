// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Actor.h"

/// Potion actor for healing the player.
class Potion : public Actor
{
    OBJECT(TYPEID_POTION, Potion);

public:
    Potion();

    static void Register();

    void Init() override;
    void Update(float deltaTime) override;
};
