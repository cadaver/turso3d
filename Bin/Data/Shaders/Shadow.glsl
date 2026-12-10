#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

#ifdef ALPHAMASK
out vec2 vTexCoord;
#endif

#else

#ifdef ALPHAMASK
in vec2 vTexCoord;

// Same layout as in PBR.glsl
layout(std140) uniform PerMaterialData3
{
    vec4 matBaseColor;
    vec4 matEmissiveColor;
    vec4 matPBRParameters;
};

uniform sampler2D baseColorTex0;
#endif

out vec4 fragColor;

#endif

void vert()
{
    vec3 worldPos = GetWorldPos();
    gl_Position = vec4(worldPos, 1.0) * viewProjMatrix;
    #ifdef ALPHAMASK
    vTexCoord = texCoord;
    #endif
}

void frag()
{
    #ifdef ALPHAMASK
    float alpha = matBaseColor.a;
    #ifdef BASECOLORMAP
    alpha *= texture(baseColorTex0, vTexCoord).a;
    #endif
    if (alpha < matEmissiveColor.w)
        discard;
    #endif

    fragColor = vec4(1.0, 1.0, 1.0, 1.0);
}
