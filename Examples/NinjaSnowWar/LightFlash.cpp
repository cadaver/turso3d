 // For conditions of distribution and use, see copyright notice in License.txt

#include "LightFlash.h"
#include "IO/Log.h"
#include "Render/Light.h"

LightFlash::LightFlash() :
    light(nullptr)
{
}

void LightFlash::Register()
{
    RegisterType<LightFlash>();
    CopyBaseAttributes<LightFlash, Actor>();
}

void LightFlash::Init()
{
    Actor::Init();
    
    // When loading, the light already exists with its saved settings
    light = node->GetComponent<Light>();
    if (!light)
    {
        light = node->CreateComponent<Light>();
        light->SetLightType(LIGHT_POINT);
        light->SetRange(5.0);
        light->SetColor(Color(2.0f, 2.0f, 2.0f));
        light->SetCastShadows(true);
    }
}

void LightFlash::Update(float deltaTime)
{
    light->SetColor(light->GetColor() * Max(1.0f - deltaTime * 10.0f, 0.0f));
    if (light->GetColor().Average() < 0.025f)
        node->RemoveSelf();
}
