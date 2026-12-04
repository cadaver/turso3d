// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Actor.h"

/// Projectile actor, used by both player and enemies.
class SnowBall : public Actor
{
    OBJECT(TYPEID_SNOWBALL, SnowBall);

public:
    SnowBall();

    static void Register();

    void Init() override;
    void Update(float deltaTime) override;

protected:
    /// Set duration for serialization.
    void SetDurationAttr(float newDuration) { duration = newDuration; }
    float DurationAttr() const { return duration; }

    float duration;
};
