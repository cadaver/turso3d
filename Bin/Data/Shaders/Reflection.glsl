#include "Uniforms.glsl"

// Planar reflection: samples the reflection texture rendered by PlanarReflection with the view's screen space coordinates

#ifdef COMPILEVS

#include "Transform.glsl"

out vec3 vNormal;
out vec4 vScreenPos;
out float vDepth;

#else

in vec3 vNormal;
in vec4 vScreenPos;
in float vDepth;
out vec4 fragColor[2];

layout(std140) uniform PerMaterialData3
{
    vec4 matDiffColor;
    vec4 matSpecColor;
};

uniform sampler2D diffuseTex0;

#endif

void vert()
{
    vNormal = WorldToViewDir(GetWorldNormal());
    gl_Position = vec4(GetWorldPos(), 1.0) * viewProjMatrix;
    vScreenPos = gl_Position;
    vDepth = CalculateDepth(gl_Position);
}

void frag()
{
    vec2 screenUV = vScreenPos.xy / vScreenPos.w * 0.5 + 0.5;
    vec4 diffColor = matDiffColor * texture(diffuseTex0, screenUV);

    fragColor[0] = vec4(mix(fogColor.rgb, diffColor.rgb, GetFogFactor(vDepth)), diffColor.a);
    fragColor[1] = vec4(vNormal * 0.5 + 0.5, 1.0);
}
