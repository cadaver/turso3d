#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

in vec4 color;

out vec4 vWorldPos;
out vec3 vViewNormal;
out vec2 vTexCoord;
out vec4 vColor;
out vec2 vScreenPos;

#else

in vec4 vWorldPos;
in vec3 vViewNormal;
in vec2 vTexCoord;
in vec4 vColor;
in vec2 vScreenPos;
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
    vWorldPos.xyz = GetWorldPos();
    vViewNormal = (vec4(GetWorldNormal(), 0.0) * viewMatrix) * 0.5 + 0.5;
    vTexCoord = texCoord;
    vColor = color;
    gl_Position = vec4(vWorldPos.xyz, 1.0) * viewProjMatrix;
    vWorldPos.w = CalculateDepth(gl_Position);
    vScreenPos = CalculateScreenPos(gl_Position) * gl_Position.w;
}

void frag()
{
    vec4 diffColor = matDiffColor * vColor * texture(diffuseTex0, vTexCoord);

    fragColor[0] = vec4(mix(fogColor.rgb, diffColor.rgb, GetFogFactor(vWorldPos.w)), diffColor.a);
    fragColor[1] = vec4(vViewNormal, 1.0);
}
