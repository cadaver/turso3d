// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Actor.h"

class Light;

/// %Light flash actor, used for ninjas vanishing after death.
class LightFlash : public Actor
{
    OBJECT(TYPEID_LIGHTFLASH, LightFlash);

public:
    LightFlash();

    static void Register();

    void Init() override;
    void Update(float deltaTime) override;

protected:
    Light* light;
};
