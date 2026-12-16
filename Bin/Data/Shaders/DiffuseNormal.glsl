#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

out vec4 vViewPos;
out vec3 vNormal;
out vec3 vTangent;
out vec3 vBinormal;
out vec2 vTexCoord;

#else

#include "Lighting.glsl"

in vec4 vViewPos;
in vec3 vNormal;
in vec3 vTangent;
in vec3 vBinormal;
in vec2 vTexCoord;
out vec4 fragColor[2];

layout(std140) uniform PerMaterialData3
{
    vec4 matDiffColor;
    vec4 matSpecColor;
};

uniform sampler2D diffuseTex0;
uniform sampler2D normalTex1;

vec3 DecodeNormal(vec4 normalInput)
{
    vec3 normal;
    normal.xy = normalInput.ag * 2.0 - 1.0;
    normal.z = sqrt(max(1.0 - dot(normal.xy, normal.xy), 0.0));
    return normal;
}

#endif

void vert()
{
    vec3 worldPos = GetWorldPos();
    vViewPos.xyz = WorldToViewPos(worldPos);
    vNormal = WorldToViewDir(GetWorldNormal());
    vTangent = WorldToViewDir(GetWorldTangent());
    vBinormal = cross(vTangent, vNormal) * tangent.w;
    vTexCoord = texCoord;
    gl_Position = vec4(worldPos, 1.0) * viewProjMatrix;
    vViewPos.w = CalculateDepth(gl_Position);
}

void frag()
{
    mat3 tbn = mat3(vTangent, vBinormal, vNormal);
    vec3 normal = normalize(tbn * DecodeNormal(texture(normalTex1, vTexCoord)));

    vec3 diffuseLight;
    vec3 specularLight;
    CalculateLighting(vViewPos, normal, matDiffColor, matSpecColor, diffuseLight, specularLight);

    vec4 texColor = texture(diffuseTex0, vTexCoord);
    vec3 finalColor = texColor.rgb * diffuseLight + specularLight;

    fragColor[0] = vec4(mix(fogColor, finalColor, GetFogFactor(vViewPos.w)), matDiffColor.a * texColor.a);
    fragColor[1] = vec4(normal * 0.5 + 0.5, 1.0);
}
