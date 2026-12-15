// Metallic-roughness PBR shader for the GLTF material model. Lighting is evaluated in linear space and the result is converted back to gamma space.
// Texture defines: BASECOLORMAP NORMALMAP METALLICROUGHNESSMAP OCCLUSIONMAP EMISSIVEMAP
// Other defines: ALPHAMASK (discard below alpha cutoff) DOUBLESIDED (flip normal on back faces) UNLIT (output base color only)

#include "Uniforms.glsl"

#ifdef COMPILEVS

#include "Transform.glsl"

out vec4 vWorldPos;
out vec3 vNormal;
#ifdef NORMALMAP
out vec3 vTangent;
out vec3 vBinormal;
#else
out vec3 vViewNormal;
#endif
out vec2 vTexCoord;
out vec2 vScreenPos;

#else

#include "Lighting.glsl"

in vec4 vWorldPos;
in vec3 vNormal;
#ifdef NORMALMAP
in vec3 vTangent;
in vec3 vBinormal;
#else
in vec3 vViewNormal;
#endif
in vec2 vTexCoord;
in vec2 vScreenPos;
out vec4 fragColor[2];

layout(std140) uniform PerMaterialData3
{
    // Base color in linear space
    vec4 matBaseColor;
    // Emissive color in linear space, alpha cutoff in W
    vec4 matEmissiveColor;
    // Metallic, roughness, normal scale, occlusion strength
    vec4 matPBRParameters;
};

uniform sampler2D baseColorTex0;
uniform sampler2D normalTex1;
uniform sampler2D metallicRoughnessTex2;
uniform sampler2D occlusionTex3;
uniform sampler2D emissiveTex4;

const float PI = 3.14159265;

vec3 ToLinear(vec3 color)
{
    return pow(color, vec3(2.2));
}

vec3 ToGamma(vec3 color)
{
    return pow(max(color, vec3(0.0)), vec3(1.0 / 2.2));
}

vec3 FresnelSchlick(float VdotH, vec3 F0)
{
    return F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);
}

float DistributionGGX(float NdotH, float alpha)
{
    float a2 = alpha * alpha;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

// Height-correlated Smith visibility term, which includes the 1 / (4 * NdotL * NdotV) denominator
float VisibilitySmithGGX(float NdotL, float NdotV, float alpha)
{
    float a2 = alpha * alpha;
    float ggxV = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
    float ggxL = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
    return 0.5 / max(ggxV + ggxL, 1e-5);
}

// Analytical approximation of the split-sum environment BRDF (Karis), used to weigh the ambient specular in the absence of IBL
vec3 EnvBRDFApprox(vec3 F0, float roughness, float NdotV)
{
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    vec2 AB = vec2(-1.04, 1.04) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}

// Evaluate one light. Light intensities follow the engine convention, where a white light on a white Lambertian surface gives NdotL, so the BRDF is multiplied by PI.
// The light color's alpha is the specular intensity, as in the non-PBR shaders
vec3 EvaluateLight(vec3 normal, vec3 viewDir, float NdotV, vec3 lightDir, vec4 lightColor, vec3 diffuseColor, vec3 F0, float alpha)
{
    float NdotL = clamp(dot(normal, lightDir), 0.0, 1.0);
    vec3 halfVec = normalize(lightDir + viewDir);
    float NdotH = clamp(dot(normal, halfVec), 0.0, 1.0);
    float VdotH = clamp(dot(viewDir, halfVec), 0.0, 1.0);

    vec3 F = FresnelSchlick(VdotH, F0);
    vec3 diffuse = (1.0 - F) * diffuseColor;
    vec3 specular = PI * F * DistributionGGX(NdotH, alpha) * VisibilitySmithGGX(NdotL, NdotV, alpha) * lightColor.a;

    return (diffuse + specular) * ToLinear(lightColor.rgb) * NdotL;
}

vec3 CalculatePBRLighting(vec4 worldPos, vec3 normal, vec2 screenPos, vec3 diffuseColor, vec3 F0, float roughness, float occlusion)
{
    vec3 viewDir = normalize(GetCameraWorldPos() - worldPos.xyz);
    float NdotV = clamp(abs(dot(normal, viewDir)), 1e-4, 1.0);
    // Clamp the GGX alpha to avoid singular highlights at zero roughness
    float alpha = max(roughness * roughness, 0.002);

    vec3 color = ToLinear(ambientColor.rgb) * (diffuseColor + EnvBRDFApprox(F0, roughness, NdotV)) * occlusion;

    if (dot(normal, dirLightDirection) > 0.0)
    {
        vec4 lightColor = dirLightColor;
        lightColor.rgb *= GetDirLightShadow(worldPos);
        color += EvaluateLight(normal, viewDir, NdotV, dirLightDirection, lightColor, diffuseColor, F0, alpha);
    }

    ivec3 clusterPos = CalculateClusterPos(screenPos, worldPos.w);
    for (int i = 0; i < 16; ++i)
    {
        uint lightIndex = texelFetch(clusterTex12, clusterPos, 0).r;
        if (lightIndex == 0U)
            break;

        vec3 lightDir;
        float atten = GetLightAttenuation(lightIndex, worldPos, normal, lightDir);
        if (atten > 0.0)
        {
            vec4 lightColor = lights[lightIndex].color;
            // Attenuate in gamma space, same as the non-PBR shaders, so that light falloff looks the same
            lightColor.rgb *= atten;
            color += EvaluateLight(normal, viewDir, NdotV, lightDir, lightColor, diffuseColor, F0, alpha);
        }

        ++clusterPos.x;
    }

    return color;
}

#endif

void vert()
{
    vWorldPos.xyz = GetWorldPos();
    vNormal = GetWorldNormal();
    #ifdef NORMALMAP
    vTangent = GetWorldTangent();
    vBinormal = cross(vTangent, vNormal) * tangent.w;
    #else
    vViewNormal = (vec4(vNormal, 0.0) * viewMatrix) * 0.5 + 0.5;
    #endif
    vTexCoord = texCoord;
    gl_Position = vec4(vWorldPos.xyz, 1.0) * viewProjMatrix;
    vWorldPos.w = CalculateDepth(gl_Position);
    vScreenPos = CalculateScreenPos(gl_Position) * gl_Position.w;
}

void frag()
{
    vec4 baseColor = matBaseColor;
    #ifdef BASECOLORMAP
    vec4 texColor = texture(baseColorTex0, vTexCoord);
    baseColor *= vec4(ToLinear(texColor.rgb), texColor.a);
    #endif

    #ifdef ALPHAMASK
    if (baseColor.a < matEmissiveColor.w)
        discard;
    baseColor.a = 1.0;
    #endif

    #ifdef UNLIT
    vec3 color = baseColor.rgb;
    #else
    vec3 normal = normalize(vNormal);
    #ifdef NORMALMAP
    vec3 tangentNormal = texture(normalTex1, vTexCoord).rgb * 2.0 - 1.0;
    tangentNormal.xy *= matPBRParameters.z;
    normal = normalize(mat3(vTangent, vBinormal, vNormal) * tangentNormal);
    #endif
    #ifdef DOUBLESIDED
    // The engine uses clockwise winding while OpenGL front faces are counterclockwise, so gl_FrontFacing is true for the engine's back faces
    if (gl_FrontFacing)
        normal = -normal;
    #endif

    float metallic = matPBRParameters.x;
    float roughness = matPBRParameters.y;
    #ifdef METALLICROUGHNESSMAP
    vec4 metallicRoughness = texture(metallicRoughnessTex2, vTexCoord);
    roughness *= metallicRoughness.g;
    metallic *= metallicRoughness.b;
    #endif
    roughness = clamp(roughness, 0.0, 1.0);
    metallic = clamp(metallic, 0.0, 1.0);

    float occlusion = 1.0;
    #ifdef OCCLUSIONMAP
    occlusion = 1.0 + matPBRParameters.w * (texture(occlusionTex3, vTexCoord).r - 1.0);
    #endif

    vec3 diffuseColor = baseColor.rgb * (1.0 - metallic);
    vec3 F0 = mix(vec3(0.04), baseColor.rgb, metallic);
    vec3 color = CalculatePBRLighting(vWorldPos, normal, vScreenPos * gl_FragCoord.w, diffuseColor, F0, roughness, occlusion);
    #endif

    vec3 emissive = matEmissiveColor.rgb;
    #ifdef EMISSIVEMAP
    emissive *= ToLinear(texture(emissiveTex4, vTexCoord).rgb);
    #endif
    color += emissive;

    fragColor[0] = vec4(mix(fogColor, ToGamma(color), GetFogFactor(vWorldPos.w)), baseColor.a);
    #ifndef NORMALMAP
    fragColor[1] = vec4(vViewNormal, 1.0);
    #else
    fragColor[1] = vec4((vec4(normal, 0.0) * viewMatrix) * 0.5 + 0.5, 1.0);
    #endif
}
