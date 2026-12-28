// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/Color.h"
#include "../Scene/Serializable.h"

static const Color DEFAULT_AMBIENT_COLOR(0.1f, 0.1f, 0.1f);
static const Color DEFAULT_FOG_COLOR(Color::BLACK);
static const float DEFAULT_FOG_START = 500.0f;
static const float DEFAULT_FOG_END = 1000.0f;
static const Vector4 DEFAULT_SSAO_PARAMETERS(Vector4(0.15f, 1.0f, 0.2f, 0.15f));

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
    void SetSSAO(bool enable);
    /// Set SSAO parameters: sample radius (x), depth difference falloff (y), strength (z) and max screen-space radius (w).
    void SetSSAOParameters(const Vector4& parameters);

    const Color& AmbientColor() const { return ambientColor; }
    const Color& FogColor() const { return fogColor; }
    float FogStart() const { return fogStart; }
    float FogEnd() const { return fogEnd; }
    bool SSAO() const { return ssao; }
    const Vector4& SSAOParameters() const { return ssaoParameters; }

private:
    Color ambientColor;
    Color fogColor;
    float fogStart;
    float fogEnd;
    bool ssao;
    Vector4 ssaoParameters;
};
