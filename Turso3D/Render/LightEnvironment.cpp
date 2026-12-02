// For conditions of distribution and use, see copyright notice in License.txt

#include "LightEnvironment.h"

LightEnvironment::LightEnvironment() :
    ambientColor(DEFAULT_AMBIENT_COLOR),
    fogColor(DEFAULT_FOG_COLOR),
    fogStart(DEFAULT_FOG_START),
    fogEnd(DEFAULT_FOG_END)
{
}

LightEnvironment::~LightEnvironment()
{
}

void LightEnvironment::Register()
{
    // Register allocator with small initial capacity with the assumption that we don't create many of them
    RegisterType<LightEnvironment, 1>();
    RegisterRefAttribute("ambientColor", &LightEnvironment::AmbientColor, &LightEnvironment::SetAmbientColor, DEFAULT_AMBIENT_COLOR);
    RegisterRefAttribute("fogColor", &LightEnvironment::FogColor, &LightEnvironment::SetFogColor, DEFAULT_AMBIENT_COLOR);
    RegisterAttribute("fogStart", &LightEnvironment::FogStart, &LightEnvironment::SetFogStart, DEFAULT_FOG_START);
    RegisterAttribute("fogEnd", &LightEnvironment::FogEnd, &LightEnvironment::SetFogEnd, DEFAULT_FOG_END);
}

void LightEnvironment::SetAmbientColor(const Color& color)
{
    ambientColor = color;
}

void LightEnvironment::SetFogColor(const Color& color)
{
    fogColor = color;
}

void LightEnvironment::SetFogStart(float distance)
{
    fogStart = distance;
}

void LightEnvironment::SetFogEnd(float distance)
{
    fogEnd = distance;
}
