// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/Color.h"
#include "../Scene/Serializable.h"

static const Color DEFAULT_AMBIENT_COLOR(0.1f, 0.1f, 0.1f);
static const Color DEFAULT_FOG_COLOR(Color::BLACK);
static const float DEFAULT_FOG_START = 500.0f;
static const float DEFAULT_FOG_END = 1000.0f;

/// Global light & fog settings for the scene.
class LightEnvironment : public Serializable
{
    OBJECT(TYPEID_LIGHTENVIRONMENT, LightEnvironment);

public:
    LightEnvironment();
    ~LightEnvironment();

    static void Register();

    void SetAmbientColor(const Color& color);
    void SetFogColor(const Color& color);
    void SetFogStart(float distance);
    void SetFogEnd(float distance);

    const Color& AmbientColor() const { return ambientColor; }
    const Color& FogColor() const { return fogColor; }
    float FogStart() const { return fogStart; }
    float FogEnd() const { return fogEnd; }

private:
    Color ambientColor;
    Color fogColor;
    float fogStart;
    float fogEnd;
};
