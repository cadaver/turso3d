// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Actor.h"

/// Health powerup holder actor.
class SnowCrate : public Actor
{
    OBJECT(TYPEID_SNOWCRATE, SnowCrate);

public:
    SnowCrate();

    static void Register();

    void Init() override;
    void Update(float deltaTime) override;
};
