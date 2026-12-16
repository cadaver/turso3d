#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

out vec4 vViewPos;
out vec3 vNormal;

#else

#include "Lighting.glsl"

in vec4 vViewPos;
in vec3 vNormal;
out vec4 fragColor[2];

layout(std140) uniform PerMaterialData3
{
    vec4 matDiffColor;
    vec4 matSpecColor;
};

#endif

void vert()
{
    vec3 worldPos = GetWorldPos();
    vViewPos.xyz = WorldToViewPos(worldPos);
    vNormal = WorldToViewDir(GetWorldNormal());
    gl_Position = vec4(worldPos, 1.0) * viewProjMatrix;
    vViewPos.w = CalculateDepth(gl_Position);
}

void frag()
{
    vec3 diffuseLight;
    vec3 specularLight;
    CalculateLighting(vViewPos, vNormal, matDiffColor, matSpecColor, diffuseLight, specularLight);

    vec3 finalColor = diffuseLight + specularLight;

    fragColor[0] = vec4(mix(fogColor, finalColor, GetFogFactor(vViewPos.w)), matDiffColor.a);
    fragColor[1] = vec4(vNormal * 0.5 + 0.5, 1.0);
}
