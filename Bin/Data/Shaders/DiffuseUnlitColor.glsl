#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

in vec4 color;

out vec3 vNormal;
out vec2 vTexCoord;
out vec4 vColor;
out float vDepth;

#else

in vec3 vNormal;
in vec2 vTexCoord;
in vec4 vColor;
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
    vTexCoord = texCoord;
    vColor = color;
    gl_Position = vec4(GetWorldPos(), 1.0) * viewProjMatrix;
    vDepth = CalculateDepth(gl_Position);
}

void frag()
{
    vec4 diffColor = matDiffColor * vColor * texture(diffuseTex0, vTexCoord);

    fragColor[0] = vec4(mix(fogColor.rgb, diffColor.rgb, GetFogFactor(vDepth)), diffColor.a);
    fragColor[1] = vec4(vNormal * 0.5 + 0.5, 1.0);
}
